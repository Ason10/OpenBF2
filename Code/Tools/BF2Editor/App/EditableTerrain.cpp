// Code/Tools/BF2Editor/App/EditableTerrain.cpp - see EditableTerrain.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/EditableTerrain.h"

#include "App/EditorLevel.h"
#include "App/PropertyPickers.h"
#include "App/RoadNetwork.h"
#include "App/TerrainLayerRecords.h"
#include "Framework/DdsImage.h"
#include "Framework/EditorConsole.h"
#include "Framework/EditorLog.h"
#include "Framework/TerrainLowDetail.h"
#include "Framework/TerrainRawCompile.h"
#include "Framework/TerrainRawLayers.h"
#include "Framework/TextureEncode.h"
#include "Framework/TgaImage.h"
#include "Framework/VisibleMesh.h"

#include "Core/ClassManager.h"
#include "Core/SettingsRepostitory.h"
#include "Core/SmartItf.h"
#include "Geom/ITerrainEditable.h"
#include "Physics/Heightmap.h"
#include "Physics/HeightmapCluster.h"
#include "IO/File/File.h"
#include "IO/File/FileManager.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <list>
#include <map>
#include <sstream>

namespace bf2editor
{

namespace
{

using dice::hfe::geom::ITerrainEditable;

std::string trimmed(const std::string& text)
{
    const size_t begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos)
        return std::string();
    return text.substr(begin, text.find_last_not_of(" \t\r\n") - begin + 1);
}

std::string lowered(std::string text)
{
    for (size_t i = 0; i < text.size(); ++i)
        text[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(text[i])));
    return text;
}

// A file as the engine's file manager reads it (the level's archives or its loose folder).
bool readEngineFile(const std::string& path, std::string& data)
{
    using namespace dice::hfe;
    if (!io::fileManager)
        return false;
    io::File file;
    if (!file.open(path, io::IFileSystem::FILEMODE_READ, static_cast<io::IFileSystem::FileAccess>(0), 0))
        return false;
    const int size = file.getSize();
    if (size < 0)
        return false;
    data.resize(static_cast<size_t>(size));
    return size == 0 || file.read(&data[0], static_cast<unsigned>(size)) == static_cast<unsigned>(size);
}

void makeFolders(const std::string& path)
{
    for (size_t i = 0; i < path.size(); ++i)
        if ((path[i] == '/' || path[i] == '\\') && i > 2)
            CreateDirectoryA(path.substr(0, i).c_str(), 0);
}

bool writeWhole(const std::string& path, const std::string& data)
{
    makeFolders(path);
    const HANDLE file = CreateFileA(path.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD written = 0;
    const BOOL ok = data.empty() || WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, 0);
    CloseHandle(file);
    return ok && written == data.size();
}

// Terrain.con's far tiling lines, lowered: EditableTerrain::loadGround applies them.
bool isFarTilingCommand(const std::string& command)
{
    return command == "terrain.farsidetiling" || command == "terrain.fartoptilinghi"
        || command == "terrain.fartoptilinglow" || command == "terrain.faryoffset";
}

// The lines of Terrain.con's editor branch: after `if v_arg1 == BF2Editor`, up to its `else` or `endIf`.
std::vector<std::string> editorBranch(const std::string& text)
{
    std::vector<std::string> lines;
    std::istringstream in(text);
    std::string line;
    bool inside = false;
    int depth = 0;
    while (std::getline(in, line))
    {
        const std::string t = trimmed(line);
        std::string flat;
        for (size_t i = 0; i < t.size(); ++i)
            if (t[i] != ' ' && t[i] != '\t')
                flat += static_cast<char>(std::tolower(static_cast<unsigned char>(t[i])));
        if (!inside)
        {
            if (flat == "ifv_arg1==bf2editor")
                inside = true;
            continue;
        }
        if (flat.compare(0, 2, "if") == 0 && flat.find("==") != std::string::npos)
            ++depth;
        else if (flat == "else" || flat == "endif")
        {
            if (depth == 0)
                break;
            if (flat == "endif")
                --depth;
        }
        if (!t.empty() && lowered(t).compare(0, 3, "rem") != 0)
            lines.push_back(t);
    }
    return lines;
}

bool parseVec3(const std::string& text, dice::hfe::Vec3& v)
{
    float a = 0.0f, b = 0.0f, c = 0.0f;
    char tail = 0;
    if (std::sscanf(text.c_str(), "%f/%f/%f%c", &a, &b, &c, &tail) != 3)
        return false;
    v.x = a;
    v.y = b;
    v.z = c;
    return true;
}

dice::hfe::world::IHeightmap* primaryHeightmap()
{
    dice::hfe::world::IHeightmapCluster* const cluster = dice::hfe::classManager
        ? static_cast<dice::hfe::world::IHeightmapCluster*>(dice::hfe::classManager->getSingleton("HeightmapCluster")) : 0;
    return cluster ? cluster->getPrimaryHeightmap() : 0;
}

std::vector<unsigned char> groundMaterials(dice::hfe::world::IHeightmap* heightmap)
{
    int sizeX = 0, sizeZ = 0;
    heightmap->getSize(sizeX, sizeZ);
    std::vector<unsigned char> materials;
    materials.reserve(static_cast<size_t>(sizeX) * sizeZ);
    for (int z = 0; z < sizeZ; ++z)
        for (int x = 0; x < sizeX; ++x)
            materials.push_back(heightmap->getMaterialFromGrid(x - sizeX / 2, z - sizeZ / 2));
    return materials;
}

void setGroundMaterials(dice::hfe::world::IHeightmap* heightmap, const std::vector<unsigned char>& materials)
{
    int sizeX = 0, sizeZ = 0;
    heightmap->getSize(sizeX, sizeZ);
    for (int z = 0; z < sizeZ; ++z)
        for (int x = 0; x < sizeX; ++x)
            heightmap->setMaterialInGrid(x - sizeX / 2, z - sizeZ / 2, materials[static_cast<size_t>(z) * sizeX + x]);
}

// Marks the squares of the ground whose middle lies in the circle; x, z, radius and a square's side in metres.
template <class Squares>
void markSquares(Squares& squares, int sizeX, int sizeZ, float side, float x, float z, float radius)
{
    x = x / side + sizeX / 2 - 0.5f;
    z = z / side + sizeZ / 2 - 0.5f;
    radius /= side;
    for (int gz = std::max(0, static_cast<int>(z - radius)); gz < sizeZ && gz <= z + radius; ++gz)
        for (int gx = std::max(0, static_cast<int>(x - radius)); gx < sizeX && gx <= x + radius; ++gx)
            if ((gx - x) * (gx - x) + (gz - z) * (gz - z) <= radius * radius)
                squares[static_cast<size_t>(gz) * sizeX + gx] = 1;
}

std::string unquoted(const std::string& text)
{
    const std::string t = trimmed(text);
    if (t.size() >= 2 && t[0] == '"' && t[t.size() - 1] == '"')
        return t.substr(1, t.size() - 2);
    return t;
}

// The folder a base name lives in: "Levels/X/Colormaps/tx" -> "Levels/X/Colormaps/".
std::string folderOf(const std::string& baseName)
{
    const size_t slash = baseName.find_last_of("/\\");
    return slash == std::string::npos ? std::string() : baseName.substr(0, slash + 1);
}

// The editor's staging folder under the game root (the working directory), a "terrain_<process id>_<n>" for each opened level.
const char kStagingFolder[] = "bf2editor_temp";

void removeTree(const std::string& folder)
{
    WIN32_FIND_DATAA found;
    const HANDLE search = FindFirstFileA((folder + "/*").c_str(), &found);
    if (search != INVALID_HANDLE_VALUE)
    {
        do
        {
            const std::string name = found.cFileName;
            if (name == "." || name == "..")
                continue;
            const std::string path = folder + "/" + name;
            if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                removeTree(path);
            else
                DeleteFileA(path.c_str());
        } while (FindNextFileA(search, &found));
        FindClose(search);
    }
    RemoveDirectoryA(folder.c_str());
}

// The staging folders of levels no longer open (closed by this editor, or their process is gone): only folders this code
// made.
void removeStaleStaging()
{
    WIN32_FIND_DATAA found;
    const HANDLE search = FindFirstFileA((std::string(kStagingFolder) + "/terrain_*").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            continue;
        const unsigned long pid = std::strtoul(found.cFileName + 8, 0, 10);
        const HANDLE process = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : 0;
        DWORD code = 0;
        const bool alive = process && GetExitCodeProcess(process, &code) && code == STILL_ACTIVE;
        if (process)
            CloseHandle(process);
        if (!alive || pid == GetCurrentProcessId())
            removeTree(std::string(kStagingFolder) + "/" + found.cFileName);
    } while (FindNextFileA(search, &found));
    FindClose(search);
}

// Every file directly in an engine folder (the level's archive or its loose folder), copied under `staging`.
int stageFolder(const std::string& folder, const std::string& staging, std::string& failed)
{
    using namespace dice::hfe;
    if (!io::fileManager || folder.empty())
        return 0;
    std::list<io::FileInfo> found;
    io::fileManager->findFiles(folder, false, found);
    int copied = 0;
    for (std::list<io::FileInfo>::const_iterator it = found.begin(); it != found.end(); ++it)
    {
        if (it->isDirectory || it->name.empty())
            continue;
        std::string name = it->name;
        const size_t slash = name.find_last_of("/\\");
        if (slash != std::string::npos)
            name = name.substr(slash + 1);
        std::string data;
        if (!readEngineFile(folder + name, data) || !writeWhole(staging + "/" + folder + name, data))
        {
            failed += (failed.empty() ? "" : ", ") + folder + name;
            continue;
        }
        ++copied;
    }
    return copied;
}

// The ring slot of a sector, as SurroundingPatchEditable's editor placement puts the slots: 0..2 the +z row from -x,
// 3 the +x side, 4..6 the -z row from +x, 7 the -x side. -1 for the primary tile and outside the 3x3.
int ringSlot(int x, int z)
{
    static const int kSlots[3][3] = { { 6, 5, 4 }, { 7, -1, 3 }, { 0, 1, 2 } };   // [z + 1][x + 1]
    return x < -1 || x > 1 || z < -1 || z > 1 ? -1 : kSlots[z + 1][x + 1];
}

// Whether the cluster holds a heightmap in sector x, z that is marked modified (Heightdata.con's setModified, or an
// edit since). The retail terrain save compiles such a sector into the ring even when it is not shown; a new level's
// surrounding heightmaps are not marked, so it has no ring.
bool sectorModified(int x, int z)
{
    using namespace dice::hfe;
    world::IHeightmapCluster* const cluster =
        classManager ? static_cast<world::IHeightmapCluster*>(classManager->getSingleton("HeightmapCluster")) : 0;
    const world::IHeightmap* const tile = cluster ? cluster->getHeightmapInSector(x, z) : 0;
    return tile && tile->getModified();
}

// The editable terrain's detail-map size: Terrain's constructor default, which nothing an editor branch sets changes.
const int kEditorDetailmapSize = 512;
// The game low-detail maps' size: the renderer's default low-detail settings, "-dxt1c -prescale 256 256 -Box"
// (TerrainEditable's constructor).
const int kLowDetailmapSize = 256;
// How closely recovered low-detail types must explain a level's low-detail maps: the mean difference of red and blue,
// of 255 [CHOSEN]. Stock Karkand's types explain its maps to 2.6, its compression's error.
const float kLowDetailFit = 10.0f;

bool readWholeFile(const std::string& path, std::string& data)
{
    const HANDLE file = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    const DWORD size = GetFileSize(file, 0);
    data.resize(size);
    DWORD read = 0;
    const BOOL ok = size == 0 || ReadFile(file, &data[0], size, &read, 0);
    CloseHandle(file);
    return ok && read == size;
}

// The .dds files of a folder by name, with their last-write times.
std::map<std::string, unsigned long long> ddsWriteTimes(const std::string& folder)
{
    std::map<std::string, unsigned long long> times;
    WIN32_FIND_DATAA found;
    const HANDLE search = FindFirstFileA((folder + "*.dds").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE)
        return times;
    do
    {
        if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            times[found.cFileName] = (static_cast<unsigned long long>(found.ftLastWriteTime.dwHighDateTime) << 32)
                                   | found.ftLastWriteTime.dwLowDateTime;
    } while (FindNextFileA(search, &found));
    FindClose(search);
    return times;
}

bool fileExists(const std::string& path)
{
    const DWORD attributes = GetFileAttributesA(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

// The patches read their colormaps and detail maps from the editor variants of the folders (the base names with
// "/Editor" inserted, QuadPatchEditable init): a patch takes paint only with an editor colormap, and its detail
// weights come from <editor detail base><XXxZZ>_1 / _2 (empty maps are made otherwise - a stock level then shows no
// detail). The level's own editor files are staged when it has them (a retail editor save keeps them in
// Levels/<level>/Editor/...); every other patch starts from a copy of its game file. `folder` is "/colormaps" or
// "/detailmaps" or "/lowdetailmaps"; `only`, when given, keeps the names holding it. Answers the editor files in place.
int stageEditorCopies(const std::string& base, const char* folder, const std::string& staging, std::string& failed,
                      const char* only = 0)
{
    const size_t at = lowered(base).find(folder);
    if (at == std::string::npos)
        return 0;
    const std::string& colormapBase = base;
    const std::string editorBase = colormapBase.substr(0, at) + "/Editor" + colormapBase.substr(at);
    const std::string gameFolder = folderOf(colormapBase);
    const std::string editorFolder = folderOf(editorBase);
    const std::string prefix = lowered(colormapBase.substr(gameFolder.size()));
    stageFolder(editorFolder, staging, failed);
    int present = 0;
    WIN32_FIND_DATAA found;
    const HANDLE search = FindFirstFileA((staging + "/" + gameFolder + "*.dds").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE)
        return 0;
    do
    {
        const std::string name = found.cFileName;
        if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || lowered(name).compare(0, prefix.size(), prefix) != 0
            || (only && lowered(name).find(only) == std::string::npos))
            continue;
        const std::string target = staging + "/" + editorFolder + name;
        if (!fileExists(target))
        {
            makeFolders(target);
            bool made = false;
            if (std::string(folder) == "/detailmaps")
            {
                // The editable patches read their detail maps as A8R8G8B8 of the terrain's detail-map size (512, the
                // renderer's default; QuadPatchEditable::importLayer ignores the pitch), while the game's are
                // compressed and smaller: converted and scaled here.
                std::string bytes, error;
                DdsImage image;
                if (readWholeFile(staging + "/" + gameFolder + name, bytes) && image.read(bytes, error))
                {
                    const DdsImage editor = image.width == kEditorDetailmapSize && image.height == kEditorDetailmapSize
                                          ? image : image.scaled(kEditorDetailmapSize, kEditorDetailmapSize);
                    made = writeWhole(target, editor.write());
                }
            }
            else
            {
                made = CopyFileA((staging + "/" + gameFolder + name).c_str(), target.c_str(), TRUE) != 0;
            }
            if (!made)
            {
                failed += (failed.empty() ? "" : ", ") + editorFolder + name;
                continue;
            }
        }
        ++present;
    } while (FindNextFileA(search, &found));
    FindClose(search);
    return present;
}

const char kSavePathKey[] = "Editor_LevelSavePath";

// Puts the staging folder in front of the engine's file paths for the lifetime of the object: relative writes land
// in it, reads find its files before the mod's, and the editor save-path setting names it (the atlas builder's
// folder). Both are restored on destruction.
class StagingRedirect
{
public:
    explicit StagingRedirect(const std::string& root)
        : m_path(root + "/")
        , m_previous(dice::hfe::settings->stringGet(kSavePathKey, std::string()))
    {
        dice::hfe::settings->stringSet(kSavePathKey, root);
        dice::hfe::io::fileManager->addPath(m_path);
    }
    ~StagingRedirect()
    {
        dice::hfe::io::fileManager->removePath(m_path);
        dice::hfe::settings->stringSet(kSavePathKey, m_previous);
    }

private:
    StagingRedirect(const StagingRedirect&);
    StagingRedirect& operator=(const StagingRedirect&);
    std::string m_path;
    std::string m_previous;
};

// The level's overgrowth folder as Overgrowth.path gives it, with '/' separators ("levels/<level>/overgrowth/").
std::string overgrowthFolder()
{
    std::string path = trimmed(runConsoleLine("Overgrowth.path").output);
    std::replace(path.begin(), path.end(), '\\', '/');
    return path;
}

// Copies the atlas sources listed by `folder`OvergrowthAtlas.tai from the engine's files to `root`/<source>, since
// the atlas builder reads plain files only. Returns the number staged; `missing` counts the sources the engine could
// not read.
int stageAtlasSources(const std::string& folder, const std::string& root, int& missing)
{
    missing = 0;
    std::string tai;
    if (!readEngineFile(folder + "OvergrowthAtlas.tai", tai))
        return 0;
    int staged = 0;
    std::istringstream in(tai);
    std::string line;
    while (std::getline(in, line))
    {
        const std::string entry = trimmed(line);
        if (entry.empty() || entry[0] == '#')
            continue;
        const std::string source = entry.substr(0, entry.find_first_of(" \t"));
        if (lowered(source).find(".dds") == std::string::npos)
            continue;
        const std::string target = root + "/" + source;
        std::string data;
        if (fileExists(target) || (readEngineFile(source, data) && writeWhole(target, data)))
            ++staged;
        else
            ++missing;
    }
    return staged;
}

// The textures the plants of `geometry` take from the atlas (those of its "_lod" mesh), staged as stageAtlasSources does.
bool stageGeometryTextures(const std::string& geometry, const std::string& root, std::string& error)
{
    std::string bytes;
    VisibleMesh mesh;
    const std::string path = PropertyPickers::overgrowthMesh(geometry);
    if (path.empty() || !readEngineFile(path, bytes))
    {
        error = "the overgrowth object " + geometry + " has no " + geometry + "_lod.staticmesh";
        return false;
    }
    if (!mesh.read(bytes, false, error))
        return false;
    if (mesh.geoms().empty())
        return true;
    for (const VisibleMesh::Material& material : mesh.geoms()[0].materials)
        for (const std::string& map : material.maps)
        {
            std::string data;
            const std::string target = root + "/" + map;
            if (!fileExists(target) && readEngineFile(map, data) && !writeWhole(target, data))
            {
                error = "could not write " + target;
                return false;
            }
        }
    return true;
}

// The lines of an Overgrowth.con that decide the atlas: the types and their geometries.
std::vector<std::string> overgrowthTypeLines(const std::string& text)
{
    std::vector<std::string> out;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line))
    {
        const std::string entry = trimmed(line);
        const std::string low = lowered(entry);
        if (low.compare(0, 18, "overgrowth.addtype") == 0 || low.compare(0, 23, "overgrowthtype.geometry") == 0)
            out.push_back(entry);
    }
    return out;
}

} // namespace

bool EditableTerrain::open(EditorLevel& openLevel, std::string& report)
{
    using namespace dice::hfe;
    const std::string& level = openLevel.name();
    report.clear();
    if (m_editable)
    {
        report = "the terrain is editable already (TerrainEditable is made once a session)";
        return false;
    }
    if (!classManager || !settings)
    {
        report = "no class manager or settings repository";
        return false;
    }
    const std::string levelPath = "Levels/" + level + "/";
    std::string text;
    if (!readEngineFile(levelPath + "Terrain.con", text))
    {
        report = "the level has no Terrain.con the engine can read";
        return false;
    }
    const std::vector<std::string> lines = editorBranch(text);
    bool asksForEditable = false;
    for (size_t i = 0; i < lines.size(); ++i)
        asksForEditable = asksForEditable || lowered(lines[i]) == "terrain.create terraineditable";
    if (!asksForEditable)
    {
        report = levelPath + "Terrain.con has no editor branch that makes a TerrainEditable";
        return false;
    }

    // TerrainEditable::init leaves the last row and column of an odd patch count unbuilt, and its loops then read them.
    int patchSize = 0;
    for (size_t i = 0; i < lines.size(); ++i)
        if (lowered(lines[i]).compare(0, 18, "terrain.patchsize ") == 0)
            patchSize = std::atoi(lines[i].c_str() + 18);
    world::IHeightmapCluster* const cluster =
        classManager ? static_cast<world::IHeightmapCluster*>(classManager->getSingleton("HeightmapCluster")) : 0;
    const world::IHeightmap* const heightmap = cluster ? cluster->getPrimaryHeightmap() : 0;
    int sizeX = 0, sizeZ = 0;
    if (heightmap)
        heightmap->getSize(sizeX, sizeZ);
    if (patchSize > 0 && (sizeX < 2 * patchSize || sizeX / patchSize % 2 != 0))
    {
        report = "its heightmap of " + std::to_string(sizeX) + " points with patches of " + std::to_string(patchSize)
               + " does not make an even number of patches";
        return false;
    }

    // The staging copy of the terrain texture folders the base names name (init reads them there and writes a
    // missing detail map there): <game folder>/bf2editor_temp/terrain_<process id>_<n>, absolute - a texture save goes
    // through the file manager's write path, which puts a relative name under the mod (FileManager::getWritePath).
    // No dot anywhere in it: texture names come without an extension and the texture manager strips one at the
    // last dot (TextureManager::getTexture, pathStripExtension), so a dot in a folder name ("Name.DOMAIN") cuts the
    // name, nothing loads, and the shipped loader then writes through the missing fallback's null texture.
    removeStaleStaging();
    char directory[MAX_PATH] = "";
    GetCurrentDirectoryA(MAX_PATH, directory);
    std::string root = directory;
    for (size_t i = 0; i < root.size(); ++i)
        if (root[i] == '\\')
            root[i] = '/';
    if (root.find('.') != std::string::npos)
    {
        report = "the game folder's path (" + root + ") holds a dot: the renderer cuts texture names at a dot, so the "
                 "editable terrain's textures could not be read from a staging folder there";
        return false;
    }
    char stamp[64];
    // A name of its own for each opened level, so the renderer never answers with a texture it read for an earlier one.
    static unsigned opened = 0;
    std::snprintf(stamp, sizeof(stamp), "/%s/terrain_%lu_%u", kStagingFolder,
                  static_cast<unsigned long>(GetCurrentProcessId()), ++opened);
    m_staging = root + stamp;
    std::vector<std::string> folders;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        const std::string l = lowered(lines[i]);
        if (l.find("basename") == std::string::npos)
            continue;
        const size_t space = lines[i].find_first_of(" \t");
        if (space == std::string::npos)
            continue;
        const std::string folder = folderOf(unquoted(lines[i].substr(space + 1)));
        bool known = false;
        for (size_t k = 0; k < folders.size(); ++k)
            known = known || lowered(folders[k]) == lowered(folder);
        if (!known && !folder.empty())
            folders.push_back(folder);
    }
    int staged = 0;
    std::string failed;
    for (size_t i = 0; i < folders.size(); ++i)
        staged += stageFolder(folders[i], m_staging, failed);
    int editorDetailmaps = 0;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        const size_t space = lines[i].find_first_of(" \t");
        const std::string command = space == std::string::npos ? std::string() : lowered(lines[i].substr(0, space));
        if (command == "terrain.colormapbasename")
            m_editorColormaps = stageEditorCopies(unquoted(lines[i].substr(space + 1)), "/colormaps", m_staging, failed);
        else if (command == "terrain.detailmapbasename")
            editorDetailmaps = stageEditorCopies(unquoted(lines[i].substr(space + 1)), "/detailmaps", m_staging, failed);
        else if (command == "terrain.lowdetailmapbasename")
            stageEditorCopies(unquoted(lines[i].substr(space + 1)), "/lowdetailmaps", m_staging, failed, "_s");
    }
    if (!failed.empty())
        logLine(LogLevel::Warning, "terrain: not staged: %s", failed.c_str());

    // The compiled terrain stays alive: the undergrowth system holds it from the load, and `terrain.create` releases
    // the singleton it replaces.
    IBase* const compiled = classManager->getSingleton("Terrain");
    if (compiled)
        openLevel.holdUntilClosed(compiled);
    const ConsoleLineResult created = runConsoleLine("terrain.create TerrainEditable");
    IBase* const made = classManager->getSingleton("Terrain");
    ITerrainEditable* const editable = made ? static_cast<ITerrainEditable*>(made->queryInterface(geom::kIID_ITerrainEditable)) : 0;
    if (!editable)
    {
        // Put the compiled terrain back as the game branch makes it.
        runConsoleLine("terrain.create Terrain");
        runConsoleLine("terrain.load " + levelPath + "terraindata.raw");
        report = "terrain.create TerrainEditable made no editable terrain"
               + (created.output.empty() ? std::string() : " (it answered '" + created.output + "')")
               + "; the compiled terrain was loaded again";
        return false;
    }

    // The settings, in the file's order; init with the staging folder as the save path.
    m_notApplied.clear();
    m_baseNames.clear();
    m_lightmapBase.clear();
    const auto rememberBase = [this](const std::string& name) -> std::string {
        m_baseNames.push_back(name);
        return name;
    };
    bool initialised = false;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        const std::string& line = lines[i];
        const size_t space = line.find_first_of(" \t");
        const std::string command = lowered(space == std::string::npos ? line : line.substr(0, space));
        const std::string value = space == std::string::npos ? std::string() : trimmed(line.substr(space + 1));
        Vec3 v;
        if (command == "terrain.create")
            continue;
        else if (command == "terrain.patchsize")
            editable->setPatchSize(std::atoi(value.c_str()));
        else if (command == "terrain.subdividepatches")
            editable->setSubdividePatches(std::atoi(value.c_str()) != 0);
        else if (command == "terrain.primaryworldscale" && parseVec3(value, v))
            editable->setPrimaryWorldScale(v);
        else if (command == "terrain.secondaryworldscale" && parseVec3(value, v))
            editable->setSecondaryWorldScale(v);
        else if (command == "terrain.patchcolormapsize")
            editable->setPatchColormapSize(std::atoi(value.c_str()));
        else if (command == "terrain.lowdetailmapsize")
            editable->setLowDetailmapSize(std::atoi(value.c_str()));
        else if (command == "terrain.detailmapbasename")
            editable->setDetailmapBaseName(rememberBase(unquoted(value)));
        else if (command == "terrain.lowdetailmapbasename")
            editable->setLowDetailmapBaseName(rememberBase(unquoted(value)));
        else if (command == "terrain.colormapbasename")
            editable->setColormapBaseName(rememberBase(unquoted(value)));
        else if (command == "terrain.lightmapbasename")
        {
            m_lightmapBase = unquoted(value);
            editable->setLightmapBaseName(rememberBase(m_lightmapBase));
        }
        else if (command == "terrain.terrainwatercolor" && parseVec3(value, v))
            editable->setTerrainWaterColor(v);
        else if (command == "terrain.init")
        {
            const std::string key = "Editor_LevelSavePath";
            const std::string previous = settings->stringGet(key, std::string());
            settings->stringSet(key, m_staging);
            const ConsoleLineResult r = runConsoleLine("terrain.init");
            settings->stringSet(key, previous);
            if (!r.output.empty())
                logLine(LogLevel::Warning, "terrain: terrain.init answered '%s'", r.output.c_str());
            initialised = true;
        }
        else if (!isFarTilingCommand(command))
            m_notApplied.push_back(line);
    }
    m_editable = editable;
    m_level = level;
    if (!initialised)
    {
        report = "Terrain.con's editor branch has no terrain.init: the editable terrain is made but not initialised";
        return false;
    }
    editable->setShaderTechnique(0);
    // Sky.con's terrain lines (terrain.sunColor, terrain.GIColor) and Water.con's water lines went to the compiled terrain
    // at load; the editable one that replaced it takes them again (in retail's editor load it existed before they ran).
    int skyLines = 0;
    const char* const files[] = { "Sky.con", "Water.con" };
    for (const char* const file : files)
    {
        std::string text;
        if (readEngineFile(levelPath + file, text))
        {
            std::istringstream in(text);
            std::string line;
            while (std::getline(in, line))
            {
                const std::string t = trimmed(line);
                const std::string command = lowered(t);
                if (command.compare(0, 8, "terrain.") != 0 && command.compare(0, 14, "renderer.water") != 0)
                    continue;
                const ConsoleLineResult r = runConsoleLine(t);
                if (!r.output.empty() || r.failed)
                    logLine(LogLevel::Warning, "terrain: %s's '%s' answered '%s'", file, t.c_str(), r.output.c_str());
                ++skyLines;
            }
        }
    }
    logLine(LogLevel::Info, "terrain: %d terrain line%s of Sky.con and Water.con applied to the editable terrain", skyLines,
            skyLines == 1 ? "" : "s");
    // The surrounding sectors the game draws: those marked modified, which the terrain save compiles into the ring
    // (retail showed a sector with its activation).
    int ring = 0;
    for (int z = -1; z <= 1; ++z)
        for (int x = -1; x <= 1; ++x)
        {
            std::string ignored;
            if ((x || z) && sectorModified(x, z) && setSectorShown(x, z, true, ignored))
                ++ring;
        }
    logLine(LogLevel::Info, "terrain: %d surrounding sector%s shown", ring, ring == 1 ? "" : "s");
    loadGround(levelPath, lines);
    char summary[256];
    std::snprintf(summary, sizeof(summary), "TerrainEditable from %sTerrain.con's editor branch: %u texture files staged, %u "
                  "editor colormaps, %u editor detail maps, %u line%s not applied", levelPath.c_str(),
                  static_cast<unsigned>(staged), static_cast<unsigned>(m_editorColormaps),
                  static_cast<unsigned>(editorDetailmaps), static_cast<unsigned>(m_notApplied.size()),
                  m_notApplied.size() == 1 ? "" : "s");
    report = summary;
    for (size_t i = 0; i < m_notApplied.size(); ++i)
        report += (i ? "; " : " (") + m_notApplied[i] + (i + 1 == m_notApplied.size() ? ")" : "");
    return true;
}

bool EditableTerrain::setTechnique(int technique, std::string& error)
{
    if (!m_editable)
    {
        error = "the terrain is not editable (start with +editableTerrain 1)";
        return false;
    }
    // Above 9 the shipped code has no bound.
    if (technique < 0 || technique > 9)
    {
        error = "the terrain technique is 0 (colormap and lightmap), 1 (grid), 2 (topographic grid), 3 (detail layers), "
                "4 (undergrowth overlay), 5 (overgrowth), 6 (overgrowth shadow), 7 (base pass), "
                "8 (material map) or 9 (hemi map)";
        return false;
    }
    // 5 and 6 export the level's overgrowth maps into the overlays; the shipped switch dereferences the overgrowth
    // without a test, and a missing map turns the look back to 0.
    if (technique == 5 || technique == 6)
    {
        std::string why;
        if (!overgrowthAvailable(why))
        {
            error = why;
            return false;
        }
    }
    m_editable->setShaderTechnique(technique);
    if (m_editable->getShaderTechnique() != technique)
    {
        error = "the overgrowth's maps are not loaded (the renderer turned the look back to 0)";
        return false;
    }
    return true;
}

bool EditableTerrain::paint(const TerrainBrushSettings& brush, float x, float z, float radius, bool secondary,
                            std::string& error)
{
    if (!m_editable)
    {
        error = "painting needs the editable terrain (start with +editableTerrain 1)";
        return false;
    }
    if (brush.layer < 0 || brush.layer > 5)
    {
        error = "no layer selected (the Terrain panel's layer, or EditorTerrain.brush layer 0..5)";
        return false;
    }
    const int amount = static_cast<int>(static_cast<float>(brush.strength) * 2.55f);
    const bool detail = brush.paintMode != TerrainPaintMode::Color;
    const bool colour = brush.paintMode != TerrainPaintMode::Detail;
    // The renderer paints nothing from a layer without a colour texture (and erases colour only through it).
    const std::map<int, GroundLayer>::const_iterator layerSettings = m_ground.layers.find(brush.layer);
    if (colour && (secondary || brush.colorFromTexture)
        && (layerSettings == m_ground.layers.end() || layerSettings->second.colorTexture.empty()))
    {
        error = "layer " + std::to_string(brush.layer) + " has no colour texture (Ground properties): painting colour "
                "from it, and erasing colour, need one";
        return false;
    }
    if (detail)
        keepLayerMaterials();
    if (detail)
        m_editable->paintDetail(x, z, radius, secondary ? -amount : amount, brush.layer);
    if (colour)
    {
        if (secondary || brush.colorFromTexture)
            m_editable->paintColorFromTexture(x, z, radius, secondary ? -amount : amount, brush.layer);
        else
            m_editable->paintColor(x, z, radius, amount, brush.color);
    }
    // The patches the stroke reaches, by grid place - the renderer paints a quarter of the radius; one heightmap cell
    // more is kept in hand: the compile re-encodes their game textures.
    const float cell = m_editable->getPrimaryWorldScale().x;
    const float patchWorld = static_cast<float>(m_editable->getPatchSize()) * cell;
    const float reach = radius * 0.25f + cell;
    const PaintArea area = { x, z, reach };
    if (colour)
        m_colorAreas.push_back(area);
    if (detail)
    {
        m_detailAreas.push_back(area);
        // The renderer's brush fades with the cosine of the distance and drops what rounds to nothing.
        if (amount > 0)
            coverSquares(x, z, radius * 0.25f * std::acos(1.0f / static_cast<float>(amount)) / 1.5707964f);
    }
    if (patchWorld > 0.0f)
    {
        const int x0 = static_cast<int>(std::floor((x - reach) / patchWorld));
        const int x1 = static_cast<int>(std::floor((x + reach) / patchWorld));
        const int z0 = static_cast<int>(std::floor((z - reach) / patchWorld));
        const int z1 = static_cast<int>(std::floor((z + reach) / patchWorld));
        for (int gz = z0; gz <= z1; ++gz)
        {
            for (int gx = x0; gx <= x1; ++gx)
            {
                if (detail)
                {
                    m_detailPainted.insert(std::make_pair(gx, gz));
                    m_detailUnmerged.insert(std::make_pair(gx, gz));
                    m_materialStale.insert(std::make_pair(gx, gz));
                }
                if (colour)
                    m_colorPainted.insert(std::make_pair(gx, gz));
            }
        }
    }
    m_painted = true;
    return true;
}

void EditableTerrain::coverSquares(float x, float z, float radius)
{
    int sizeX = 0, sizeZ = 0;
    primaryHeightmap()->getSize(sizeX, sizeZ);
    m_covered.resize(static_cast<size_t>(sizeX) * sizeZ);
    markSquares(m_covered, sizeX, sizeZ, m_editable->getPrimaryWorldScale().x, x, z, radius);
}

void EditableTerrain::refreshMaterialView()
{
    std::string error;
    const int patches = patchesPerSide(error);
    // Another view is filled whole when Materialmap Mode is chosen.
    if (technique() == 8)
        for (const std::pair<int, int>& patch : m_materialStale)
        {
            const int x = patch.first + patches / 2, z = patch.second + patches / 2;
            if (x >= 0 && z >= 0 && x < patches && z < patches)
                runConsoleLine("terrain.refreshMaterials " + std::to_string(z * patches + x));
        }
    m_materialStale.clear();
}

void EditableTerrain::markCompiled()
{
    ++m_compiles;
    m_detailPainted.clear();
    m_colorPainted.clear();
    m_colorAreas.clear();
    m_colorReplaced.clear();
    m_compileAll = false;
    if (m_lowDetailTypesKnown)
        for (int layer = 0; layer < 6; ++layer)
            m_compiledLowDetailTypes[layer] = lowDetailType(layer);
}

int EditableTerrain::lowDetailType(int layer) const
{
    const std::map<int, GroundLayer>::const_iterator it = m_ground.layers.find(layer);
    return it == m_ground.layers.end() ? 0 : it->second.lowDetailType;
}

bool EditableTerrain::mergeEdits(TerrainPaintMode mode, std::string& result)
{
    if (!m_editable)
    {
        result = "the terrain is not editable (start with +editableTerrain 1)";
        return false;
    }
    if (mode != TerrainPaintMode::Color)
    {
        m_editable->commitDetailLayers();
        m_mergedCovered = m_covered;
        m_detailUnmerged.clear();
    }
    if (mode != TerrainPaintMode::Detail)
        m_editable->commitColorMapEdits();
    result = std::string("merged the ") + (mode == TerrainPaintMode::Both ? "detail and colour" : mode == TerrainPaintMode::Detail
             ? "detail" : "colour") + " edits";
    return true;
}

bool EditableTerrain::clearEdits(TerrainPaintMode mode, std::string& result)
{
    if (!m_editable)
    {
        result = "the terrain is not editable (start with +editableTerrain 1)";
        return false;
    }
    if (mode != TerrainPaintMode::Color)
    {
        if (!m_detailUnmerged.empty())
            keepLayerMaterials();
        m_editable->revertDetailLayers();
        m_covered = m_mergedCovered;
        if (!m_detailUnmerged.empty())
        {
            m_detailReplaced.insert(m_detailUnmerged.begin(), m_detailUnmerged.end());
            m_detailPainted.insert(m_detailUnmerged.begin(), m_detailUnmerged.end());
            m_materialStale.insert(m_detailUnmerged.begin(), m_detailUnmerged.end());
            m_painted = true;
        }
        m_detailUnmerged.clear();
        refreshMaterialView();
    }
    if (mode != TerrainPaintMode::Detail)
        m_editable->clearColorMapEdits();
    result = std::string("cleared the unmerged ") + (mode == TerrainPaintMode::Both ? "detail and colour"
             : mode == TerrainPaintMode::Detail ? "detail" : "colour") + " edits";
    return true;
}

int EditableTerrain::patchesPerSide(std::string& error) const
{
    using namespace dice::hfe;
    if (!m_editable)
    {
        error = "the terrain is not editable (start with +editableTerrain 1)";
        return 0;
    }
    world::IHeightmapCluster* const cluster =
        classManager ? static_cast<world::IHeightmapCluster*>(classManager->getSingleton("HeightmapCluster")) : 0;
    const world::IHeightmap* const heightmap = cluster ? cluster->getPrimaryHeightmap() : 0;
    int sizeX = 0, sizeZ = 0;
    if (heightmap)
        heightmap->getSize(sizeX, sizeZ);
    const int patchSize = m_editable->getPatchSize();
    const int patches = patchSize > 0 ? sizeX / patchSize : 0;
    if (patches < 1 || sizeX != sizeZ)
    {
        error = "the primary heightmap does not divide into terrain patches";
        return 0;
    }
    return patches;
}

int EditableTerrain::stageTiles(const std::string& file, const std::string& levelFile, int size, std::string& target,
                                std::string& error) const
{
    const int patches = patchesPerSide(error);
    if (!patches)
        return 0;
    const std::string name = file.empty() ? "Levels/" + m_level + "/" + levelFile : file;
    DdsImage picture;
    {
        std::string bytes;
        if (!(file.empty() ? readEngineFile(name, bytes) : readWholeFile(name, bytes)))
        {
            error = "cannot read " + name;
            return 0;
        }
        if (!readTga(bytes, picture, error))
        {
            error = name + ": " + error;
            return 0;
        }
    }
    if (picture.width != picture.height || picture.width % patches != 0)
    {
        error = name + " is " + std::to_string(picture.width) + " x " + std::to_string(picture.height)
              + ": it must be square, with sides that " + std::to_string(patches) + " divides";
        return 0;
    }
    const std::string folder = m_staging + "/import/" + levelFile.substr(0, levelFile.find('.'));
    for (int z = 0; z < patches; ++z)
    {
        for (int x = 0; x < patches; ++x)
        {
            const DdsImage tile = terrainTile(picture, patches, x, z);
            char tileName[32];
            std::snprintf(tileName, sizeof(tileName), "/tx%02ix%02i.dds", x, z);
            if (!writeWhole(folder + tileName, (tile.width == size ? tile : tile.scaled(size, size)).write()))
            {
                error = "cannot write " + folder + tileName;
                return 0;
            }
        }
    }
    target = folder + ".tga";
    return patches;
}

bool EditableTerrain::importDetailLayers(int first, const std::string& file, std::string& result)
{
    if (first != 0 && (first < 3 || first > 5))
    {
        result = "the detail layers to import are base (1 to 3), 4, 5 or 6";
        return false;
    }
    std::string target;
    const int patches = stageTiles(file, first == 0 ? "BaseDetailLayers.tga" : "DetailLayers345.tga",
                                   kEditorDetailmapSize, target, result);
    if (!patches)
        return false;
    keepLayerMaterials();
    if (first == 0)
        m_editable->importBaseDetailLayers(target);
    else
        m_editable->importDetailLayer(first, target);
    for (int z = 0; z < patches; ++z)
    {
        for (int x = 0; x < patches; ++x)
        {
            m_detailPainted.insert(std::make_pair(x - patches / 2, z - patches / 2));
            m_materialStale.insert(std::make_pair(x - patches / 2, z - patches / 2));
            m_detailReplaced.insert(std::make_pair(x - patches / 2, z - patches / 2));
            if (first != 0)
                m_detailUnmerged.insert(std::make_pair(x - patches / 2, z - patches / 2));
        }
    }
    refreshMaterialView();
    m_painted = true;
    result = first == 0 ? std::string("imported detail layers 1 to 3")
                        : "imported detail layer " + std::to_string(first + 1);
    return true;
}

bool EditableTerrain::importColorMap(const std::string& file, std::string& result)
{
    std::string target;
    const int patches = stageTiles(file, "ColorMap.tga", m_editable ? m_editable->getPatchColormapSize() : 0, target, result);
    if (!patches)
        return false;
    m_editable->importColorMap(target);
    for (int z = 0; z < patches; ++z)
        for (int x = 0; x < patches; ++x)
            m_colorPainted.insert(std::make_pair(x - patches / 2, z - patches / 2));
    m_colorReplaced = m_colorPainted;
    m_painted = true;
    result = "imported the colour map";
    return true;
}

bool EditableTerrain::keepMaps(GroundMaps& maps, std::string& error)
{
    using namespace dice::hfe;
    const int patches = patchesPerSide(error);
    if (!patches)
        return false;
    const std::string kind = maps.detail ? "/Detailmaps" : "/Colormaps";
    std::string base;
    for (size_t i = 0; i < m_baseNames.size(); ++i)
    {
        const size_t at = m_baseNames[i].find(kind);
        if (at != std::string::npos)
            base = m_baseNames[i].substr(0, at) + "/Editor" + m_baseNames[i].substr(at);
    }
    if (base.empty())
    {
        error = "the terrain has no" + kind + " base name, so its ground could not be brought back";
        return false;
    }
    const std::string root = maps.folder.empty() ? m_staging + "/undo/" + std::to_string(++m_keptMaps)
                                                 : maps.folder.substr(0, maps.folder.size() - folderOf(base).size());
    makeFolders(root + "/" + base);

    const std::string previous = settings->stringGet(kSavePathKey, std::string());
    settings->stringSet(kSavePathKey, root);
    if (maps.detail)
    {
        // The save rebuilds the heightmap's material grid too, which is not wanted here.
        const std::vector<unsigned char> materials = groundMaterials(primaryHeightmap());
        m_editable->save("Levels/" + m_level, 2);
        setGroundMaterials(primaryHeightmap(), materials);
    }
    else
        m_editable->saveEditedColorMaps();
    settings->stringSet(kSavePathKey, previous);

    for (int z = 0; z < patches; ++z)
    {
        for (int x = 0; x < patches; ++x)
        {
            char name[24];
            std::snprintf(name, sizeof(name), maps.detail ? "%02ix%02i_1.dds" : "%02ix%02i.dds", x, z);
            if (GetFileAttributesA((root + "/" + base + name).c_str()) == INVALID_FILE_ATTRIBUTES)
            {
                error = "the ground as it is now could not be kept for Undo (" + base + name + ")";
                return false;
            }
        }
    }
    maps.folder = root + "/" + folderOf(base);
    maps.painted = maps.detail ? m_detailPainted : m_colorPainted;
    maps.replaced = m_colorReplaced;
    maps.covered = m_covered;
    maps.compiles = m_compiles;
    return true;
}

bool EditableTerrain::restoreMaps(const GroundMaps& maps, std::string& error)
{
    const int patches = patchesPerSide(error);
    if (!patches)
        return false;
    const std::string target = maps.folder.substr(0, maps.folder.size() - 1) + ".tga";
    if (maps.detail)
    {
        keepLayerMaterials();
        m_editable->importAllDetailLayers(target);
        m_detailUnmerged.clear();
        m_covered = m_mergedCovered = maps.covered;
        for (int z = 0; z < patches; ++z)
            for (int x = 0; x < patches; ++x)
                m_materialStale.insert(std::make_pair(x - patches / 2, z - patches / 2));
        m_detailReplaced = m_materialStale;
        refreshMaterialView();
    }
    else
        m_editable->importColorMap(target);
    std::set<std::pair<int, int> >& painted = maps.detail ? m_detailPainted : m_colorPainted;
    painted = maps.painted;
    // The game textures were made since: every patch may differ from them.
    if (maps.compiles != m_compiles)
        for (int z = 0; z < patches; ++z)
            for (int x = 0; x < patches; ++x)
                painted.insert(std::make_pair(x - patches / 2, z - patches / 2));
    if (!maps.detail)
        m_colorReplaced = maps.compiles != m_compiles ? painted : maps.replaced;
    m_painted = !m_detailPainted.empty() || !m_colorPainted.empty();
    return true;
}

bool EditableTerrain::setLowDetailTexture(const std::string& file, std::string& result)
{
    if (!m_editable)
    {
        result = "the terrain is not editable (start with +editableTerrain 1)";
        return false;
    }
    std::string bytes, error;
    DdsImage image;
    if (!readWholeFile(file, bytes))
    {
        result = "cannot read " + file;
        return false;
    }
    if (!image.read(bytes, error))
    {
        result = file + ": " + error;
        return false;
    }
    // A name of its own each time: the renderer keeps loaded textures by name.
    std::string own;
    if (!m_lowDetailTextures)
    {
        m_lowDetailOwn = readEngineFile("Levels/" + m_level + "/lowdetailtexture.dds", own);
        if (m_lowDetailOwn)
            writeWhole(m_staging + "/lowdetailtexture_0.dds", own);
    }
    if (!writeWhole(m_staging + "/lowdetailtexture_" + std::to_string(m_lowDetailTextures + 1) + ".dds", bytes))
    {
        result = "cannot write into " + m_staging;
        return false;
    }
    if (!showLowDetailTexture(++m_lowDetailTextures, result))
        return false;
    result = "low detail texture set (" + std::to_string(image.width) + " x " + std::to_string(image.height) + ")";
    return true;
}

bool EditableTerrain::showLowDetailTexture(int number, std::string& error)
{
    const std::string staged = m_staging + "/lowdetailtexture_" + std::to_string(number) + ".dds";
    std::string bytes;
    // Without one of its own the level shows the default texture, which the renderer takes for a file that is not there.
    const bool none = number == 0 && !m_lowDetailOwn;
    if (!m_editable || (!none && !readWholeFile(staged, bytes)))
    {
        error = "there is no low detail texture " + std::to_string(number);
        return false;
    }
    m_editable->setLowDetailTexture(staged);
    m_lowDetailShown = number;
    m_lowDetailTexture = number == m_lowDetailSaved ? std::string() : bytes;
    return true;
}

void EditableTerrain::keepLayerMaterials()
{
    dice::hfe::world::IHeightmap* const heightmap = primaryHeightmap();
    if (!m_layerMaterials.empty() || !heightmap)
        return;
    const std::vector<unsigned char> materials = groundMaterials(heightmap);
    m_editable->buildMaterialMap();
    m_layerMaterials = groundMaterials(heightmap);
    setGroundMaterials(heightmap, materials);
    if (m_firstMaterials.empty())
    {
        m_firstMaterials = materials;
        m_firstLayerMaterials = m_layerMaterials;
    }
}

std::vector<char> EditableTerrain::detailSquares(int sizeX, int sizeZ) const
{
    std::vector<char> squares(static_cast<size_t>(sizeX) * sizeZ, 0);
    const int patchSize = m_editable->getPatchSize();
    for (const std::pair<int, int>& patch : m_detailReplaced)
        for (int z = 0; z < patchSize; ++z)
            for (int x = 0; x < patchSize; ++x)
            {
                const int gx = patch.first * patchSize + sizeX / 2 + x, gz = patch.second * patchSize + sizeZ / 2 + z;
                if (gx >= 0 && gz >= 0 && gx < sizeX && gz < sizeZ)
                    squares[static_cast<size_t>(gz) * sizeX + gx] = 1;
            }
    const float cell = m_editable->getPrimaryWorldScale().x;
    for (const PaintArea& area : m_detailAreas)
        markSquares(squares, sizeX, sizeZ, cell, area.x, area.z, area.radius);
    return squares;
}

void EditableTerrain::markMapsSaved()
{
    if (!m_savedMaterials.empty())
        setGroundMaterials(primaryHeightmap(), m_savedMaterials);
    m_savedMaterials.clear();
    m_painted = false;
    m_savedCovered = m_covered;
    m_layerMaterials.clear();
    m_detailAreas.clear();
    m_detailReplaced.clear();
}

bool EditableTerrain::stageMaterials(RoadNetwork& roads, dice::hfe::world::IHeightmap* heightmap,
                                     const std::vector<unsigned char>& held, const std::string& levelPath,
                                     const std::string& materialFile,
                                     std::vector<std::pair<std::string, std::string> >& files, std::string& error)
{
    int sizeX = 0, sizeZ = 0;
    heightmap->getSize(sizeX, sizeZ);
    const auto covered = [](const std::vector<bool>& squares, size_t i) { return i < squares.size() && squares[i]; };
    // The kept materials have the roads as they are shown, most of them as ghosts, so the comparison has too.
    const std::vector<unsigned char> shown = groundMaterials(heightmap);
    std::vector<char> squares = detailSquares(sizeX, sizeZ);
    bool changed = false;
    for (size_t i = 0; i < squares.size(); ++i)
    {
        squares[i] = squares[i] && (shown[i] != m_layerMaterials[i] || covered(m_covered, i) != covered(m_savedCovered, i));
        changed = changed || squares[i];
    }
    if (!changed)
        return true;

    std::string materials;
    const int scale = heightmap->getMaterialScale();
    if (materialFile.empty() || !readEngineFile(materialFile, materials) || scale < 1
        || materials.size() < static_cast<size_t>(scale) * scale * sizeX * sizeZ)
    {
        error = "the ground's materials changed, and the level's material file " + materialFile + " cannot be read whole";
        return false;
    }
    if (lowered(materialFile).compare(0, levelPath.size(), lowered(levelPath)) != 0)
    {
        error = "the ground's materials changed, and " + materialFile + " lies outside " + levelPath;
        return false;
    }
    roads.drawFinal([this]() { m_editable->buildMaterialMap(); });
    const std::vector<unsigned char> built = groundMaterials(heightmap);
    // Around a compiled road that is not editable, a square whose material is not its layer's may be the road's.
    std::vector<char> besideRoad(squares.size(), 0);
    const float cell = m_editable->getPrimaryWorldScale().x;
    for (const RoadArea& area : roads.finishedRoadAreas(levelPath))
        markSquares(besideRoad, sizeX, sizeZ, cell, area.x, area.z, area.radius + cell);

    m_savedMaterials = held;
    bool written = false;
    for (int gz = 0; gz < sizeZ; ++gz)
        for (int gx = 0; gx < sizeX; ++gx)
        {
            const size_t square = static_cast<size_t>(gz) * sizeX + gx;
            char& inFile = materials[static_cast<size_t>(scale) * gz * scale * sizeX + static_cast<size_t>(scale) * gx];
            const unsigned char was = static_cast<unsigned char>(inFile);
            // Layers back as they were first, by an undo after a save: the square gets the level's own material again.
            // Ground a stroke covered gets its strongest layer's, also when that is the one it had.
            const unsigned char now = shown[square] == m_firstLayerMaterials[square] && !covered(m_covered, square)
                                    ? m_firstMaterials[square] : built[square];
            if (!squares[square] || now == was || (besideRoad[square] && was != m_layerMaterials[square]))
                continue;
            inFile = static_cast<char>(now);
            m_savedMaterials[square] = now;
            written = true;
        }
    if (!written)
    {
        m_savedMaterials.clear();
        return true;
    }
    // Not under the level's own path, where it would be read in place of the level's file.
    const std::string staged = m_staging + "/materials/" + materialFile.substr(levelPath.size());
    if (!writeWhole(staged, materials))
    {
        m_savedMaterials.clear();
        error = "the ground's materials could not be written to the staging folder";
        return false;
    }
    files.push_back(std::make_pair(staged, materialFile.substr(levelPath.size())));
    return true;
}

bool EditableTerrain::saveMaps(RoadNetwork& roads, std::vector<std::pair<std::string, std::string> >& files,
                               std::string& error)
{
    using namespace dice::hfe;
    files.clear();
    m_savedMaterials.clear();
    if (!m_editable)
    {
        error = "the terrain is not editable";
        return false;
    }
    // The renderer finds each editor folder by inserting "/Editor" before the case-sensitive folder name; any other
    // spelling makes the editor-map saves overwrite the game maps.
    static const char* const kFolders[] = { "/Colormaps", "/Detailmaps", "/Lightmap", "/LowDetailmaps" };
    const std::string levelPath = "Levels/" + m_level + "/";
    std::vector<std::string> editorFolders;
    for (size_t i = 0; i < m_baseNames.size(); ++i)
    {
        size_t at = std::string::npos;
        for (size_t k = 0; k < sizeof(kFolders) / sizeof(kFolders[0]) && at == std::string::npos; ++k)
            at = m_baseNames[i].find(kFolders[k]);
        if (at == std::string::npos)
        {
            error = "the base name " + m_baseNames[i] + " is not spelled as the renderer expects (Colormaps, Detailmaps, "
                    "Lightmaps, LowDetailmaps): its editor maps would overwrite the game's";
            return false;
        }
        const std::string folder = folderOf(m_baseNames[i].substr(0, at) + "/Editor" + m_baseNames[i].substr(at));
        if (lowered(folder).compare(0, levelPath.size(), lowered(levelPath)) != 0)
        {
            error = "the base name " + m_baseNames[i] + " lies outside " + levelPath + ": its maps are not this level's";
            return false;
        }
        bool known = false;
        for (size_t k = 0; k < editorFolders.size(); ++k)
            known = known || editorFolders[k] == folder;
        if (!known)
            editorFolders.push_back(folder);
        makeFolders(m_staging + "/" + folder + "x");
    }

    // The primary heightmap's material file, as Heightdata.con loads it.
    std::string materialFile;
    {
        std::string text;
        readEngineFile(levelPath + "Heightdata.con", text);
        std::istringstream in(text);
        std::string line;
        bool primary = false;
        while (std::getline(in, line))
        {
            const std::string l = lowered(trimmed(line));
            if (l.compare(0, 29, "heightmapcluster.addheightmap") == 0)
                primary = l.find(" 0 0") != std::string::npos;
            else if (primary && materialFile.empty() && l.compare(0, 26, "heightmap.loadmaterialdata") == 0)
                materialFile = unquoted(trimmed(trimmed(line).substr(26)));
        }
    }

    world::IHeightmap* const heightmap = primaryHeightmap();
    const std::vector<unsigned char> held = heightmap ? groundMaterials(heightmap) : std::vector<unsigned char>();
    const std::string key = "Editor_LevelSavePath";
    const std::string previous = settings->stringGet(key, std::string());
    settings->stringSet(key, m_staging);
    runConsoleLine("texturemanager.takeFailedSave");
    m_editable->save(levelPath.substr(0, levelPath.size() - 1), 2);
    m_editable->saveEditedColorMaps();
    const std::string failed = runConsoleLine("texturemanager.takeFailedSave").output;
    settings->stringSet(key, previous);

    // The save above gave every square the material of its strongest layer, or of the road on it, as the retail one does.
    // [CHOSEN, not recovered] Only squares whose layers were changed since the last save, and whose material changed with
    // them, are written; the others keep the level's, which may be made another way. The heightmap itself takes them once
    // they are written (markMapsSaved): this save may still be called off.
    if (heightmap)
    {
        if (!m_layerMaterials.empty() && !stageMaterials(roads, heightmap, held, levelPath, materialFile, files, error))
        {
            setGroundMaterials(heightmap, held);
            return false;
        }
        setGroundMaterials(heightmap, held);
    }
    if (!failed.empty())
    {
        files.clear();
        m_savedMaterials.clear();
        error = failed + " could not be written to the staging folder " + m_staging;
        return false;
    }

    // Every staged file under the level's Editor folders. A colormap the renderer loaded with a skipped mip level
    // (+skipMips) is saved at that lower resolution: refused rather than written over the level's.
    const int colormapSize = m_editable->getPatchColormapSize();
    for (size_t i = 0; i < editorFolders.size(); ++i)
    {
        WIN32_FIND_DATAA found;
        const HANDLE search = FindFirstFileA((m_staging + "/" + editorFolders[i] + "*").c_str(), &found);
        if (search == INVALID_HANDLE_VALUE)
            continue;
        const bool colormaps = lowered(editorFolders[i]).find("/editor/colormaps/") != std::string::npos;
        do
        {
            if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            const std::string staged = m_staging + "/" + editorFolders[i] + found.cFileName;
            std::string header;
            if (colormaps && readWholeFile(staged, header) && header.size() >= 20
                && *reinterpret_cast<const unsigned*>(header.data() + 16) < static_cast<unsigned>(colormapSize))
            {
                FindClose(search);
                files.clear();
                error = std::string(found.cFileName) + " was loaded below the terrain's colormap size (" +
                        std::to_string(colormapSize) + "; started with +skipMips?): saving it would lower its resolution";
                return false;
            }
            files.push_back(std::make_pair(staged, editorFolders[i].substr(levelPath.size()) + found.cFileName));
        } while (FindNextFileA(search, &found));
        FindClose(search);
    }
    return true;
}

std::string EditableTerrain::colormapBaseName() const
{
    for (size_t i = 0; i < m_baseNames.size(); ++i)
        if (m_baseNames[i].find("/Colormaps") != std::string::npos)
            return m_baseNames[i];
    return std::string();
}

bool EditableTerrain::compileColormaps(RoadNetwork& roads, bool first,
                                       std::vector<std::pair<std::string, std::string> >& files,
                                       std::string& result, std::string& warning)
{
    using namespace dice::hfe;
    const std::string levelPath = "Levels/" + m_level + "/";
    const std::string colormapBase = colormapBaseName();
    const int patches = patchesPerSide(result);
    if (!patches)
        return false;
    const float extent = static_cast<float>(m_editable->getPatchSize()) * m_editable->getPrimaryWorldScale().x;
    // The nearest point of the patch to the area's centre lies in the area.
    const auto touches = [extent](const RoadArea& area, const std::pair<int, int>& patch) {
        const float dx = area.x - std::min(std::max(area.x, patch.first * extent), (patch.first + 1) * extent);
        const float dz = area.z - std::min(std::max(area.z, patch.second * extent), (patch.second + 1) * extent);
        return dx * dx + dz * dz <= area.radius * area.radius;
    };
    std::set<std::pair<int, int> > changed = m_colorPainted;
    const std::vector<RoadArea> moved = roads.changedRoadAreas();
    const size_t baseAt = colormapBase.find("/Colormaps");
    const auto ownColormap = [&](int x, int z) {
        char name[32];
        std::snprintf(name, sizeof(name), "%02ix%02i.dds", x + patches / 2, z + patches / 2);
        return baseAt != std::string::npos
            && io::fileManager->fileExists(colormapBase.substr(0, baseAt) + "/Editor" + colormapBase.substr(baseAt) + name);
    };
    const auto whole = [&](int x, int z) { return first || (m_compileAll && ownColormap(x, z)); };
    for (int z = -patches / 2; z < patches - patches / 2; ++z)
        for (int x = -patches / 2; x < patches - patches / 2; ++x)
        {
            bool draw = whole(x, z);
            for (size_t a = 0; a < moved.size() && !draw; ++a)
                draw = touches(moved[a], std::make_pair(x, z));
            if (draw)
                changed.insert(std::make_pair(x, z));
        }
    if (colormapBase.empty() || changed.empty())
        return true;
    if (lowered(colormapBase).compare(0, levelPath.size(), lowered(levelPath)) != 0)
    {
        result = "the colormaps' base name " + colormapBase + " lies outside " + levelPath + ": they are not this level's";
        return false;
    }
    const std::vector<RoadArea> finished = roads.finishedRoadAreas(levelPath);
    const auto patchName = [](const std::pair<int, int>& patch) {
        char name[16];
        std::snprintf(name, sizeof(name), "%02ix%02i", patch.first, patch.second);
        return std::string(name);
    };
    std::vector<std::pair<int, int> > drawn, beside;
    std::string kept;
    for (std::set<std::pair<int, int> >::const_iterator it = changed.begin(); it != changed.end(); ++it)
    {
        const int x = it->first + patches / 2, z = it->second + patches / 2;
        if (x < 0 || z < 0 || x >= patches || z >= patches)
            continue;
        bool drawable = true;
        for (size_t a = 0; a < finished.size() && drawable; ++a)
            drawable = !touches(finished[a], *it);
        if (drawable)
            drawn.push_back(std::make_pair(x, z));
        else if (m_colorPainted.count(*it))
            beside.push_back(std::make_pair(x, z));
        else
            kept += (kept.empty() ? "" : ", ") + patchName(std::make_pair(x, z));
    }

    makeFolders(m_staging + "/" + colormapBase);
    const std::string previous = settings->stringGet(kSavePathKey, std::string());
    settings->stringSet(kSavePathKey, m_staging);
    std::string failed;
    roads.drawFinal([&]() {
        for (size_t d = 0; d < drawn.size() && failed.empty(); ++d)
        {
            const ConsoleLineResult r = runConsoleLine("terrain.renderColormap "
                                                       + std::to_string(drawn[d].first + drawn[d].second * patches));
            if (r.failed || trimmed(r.output) != "1")
                failed = r.failed ? r.output : "the renderer could not read the picture back";
        }
    });
    settings->stringSet(kSavePathKey, previous);
    if (!failed.empty())
    {
        result = "the colormaps could not be drawn: " + failed;
        return false;
    }
    // Only the painted ground and the ground under the changed roads take the new picture.
    const auto add = [&](const std::pair<int, int>& patch, const DdsImage& picture) {
        const std::string file = colormapBase + patchName(patch);
        const int gridX = patch.first - patches / 2, gridZ = patch.second - patches / 2;
        const auto encode = [](const DdsImage& image) { return encodeDxt1(image, true); };
        std::string game, texture;
        if (whole(gridX, gridZ) || m_colorReplaced.count(std::make_pair(gridX, gridZ)) || !readEngineFile(file + ".dds", game))
            texture = encode(picture);
        else
        {
            std::vector<char> texels(picture.pixels.size(), 0);
            const float perWorld = static_cast<float>(picture.width) / extent;
            const auto mark = [&](float x, float z, float radius) {
                markCircle(texels, picture.width, (x - gridX * extent) * perWorld, (z - gridZ * extent) * perWorld,
                           radius * perWorld);
            };
            for (size_t a = 0; a < m_colorAreas.size(); ++a)
                mark(m_colorAreas[a].x, m_colorAreas[a].z, m_colorAreas[a].radius);
            for (size_t a = 0; a < moved.size(); ++a)
                mark(moved[a].x, moved[a].z, moved[a].radius + 1.0f);       // a road's edges waver
            texture = encodeChanged(game, picture, texels, encode);
        }
        if (!writeWhole(m_staging + "/" + file + ".dds", texture))
        {
            result = "the colormap " + file + " could not be written";
            return false;
        }
        files.push_back(std::make_pair(m_staging + "/" + file + ".dds", (file + ".dds").substr(levelPath.size())));
        return true;
    };
    for (size_t d = 0; d < drawn.size(); ++d)
    {
        const std::string file = colormapBase + patchName(drawn[d]);
        std::string data, error;
        DdsImage picture;
        if (!readWholeFile(m_staging + "/" + file + "_u8888.dds", data))
            continue;       // a patch without detail layers has no colormap in the game, one without an editor colormap keeps it
        if (!picture.read(data, error))
        {
            result = "the drawn colormap " + file + " could not be read: " + error;
            return false;
        }
        if (!add(drawn[d], picture))
            return false;
    }
    const size_t at = colormapBase.find("/Colormaps");
    const std::string editorBase = colormapBase.substr(0, at) + "/Editor" + colormapBase.substr(at);
    for (size_t b = 0; b < beside.size(); ++b)
    {
        const std::string name = patchName(beside[b]);
        std::string gameData, beforeData, afterData, error;
        DdsImage game, before, after;
        if (!readEngineFile(colormapBase + name + ".dds", gameData) || !game.read(gameData, error))
        {
            kept += (kept.empty() ? "" : ", ") + name;
            continue;
        }
        // A level without an editor colormap for the patch started from the game's.
        const bool own = readEngineFile(editorBase + name + ".dds", beforeData);
        if (!before.read(own ? beforeData : gameData, error)
            || !readWholeFile(m_staging + "/" + editorBase + name + ".dds", afterData) || !after.read(afterData, error)
            || game.pixels.size() != before.pixels.size() || game.pixels.size() != after.pixels.size())
        {
            kept += (kept.empty() ? "" : ", ") + name;
            continue;
        }
        if (!add(beside[b], paintBesideRoads(game, before, after)))
            return false;
    }
    if (!kept.empty())
        warning += (warning.empty() ? "" : "; ")
                 + ("the game's colormap of these terrain squares was kept, without the change, because it holds roads the "
                    "level has no editable road for: " + kept);
    return true;
}

std::string EditableTerrain::groundOutOfStep() const
{
    using namespace dice::hfe;
    world::IHeightmapCluster* const cluster =
        classManager ? static_cast<world::IHeightmapCluster*>(classManager->getSingleton("HeightmapCluster")) : 0;
    TerrainRawFile file;
    std::string bytes, error;
    if (!cluster || !readEngineFile("Levels/" + m_level + "/terraindata.raw", bytes) || !file.parse(bytes, error))
        return std::string();
    // A new level's file holds no ground yet.
    bool drawn = false;
    for (size_t p = 0; p < file.patches.size() && !drawn; ++p)
        drawn = !file.patches[p].layers.empty();
    if (!drawn)
        return std::string();

    std::string detailBase;
    for (size_t i = 0; i < m_baseNames.size() && detailBase.empty(); ++i)
        if (lowered(m_baseNames[i]).find("/detailmaps") != std::string::npos)
            detailBase = m_baseNames[i];
    const size_t at = lowered(detailBase).find("/detailmaps");
    size_t differ = 0, missing = 0;
    for (size_t p = 0; p < 2 * file.patches.size() && at != std::string::npos; ++p)
    {
        const TerrainRawPatch& patch = file.patches[p / 2];
        const int half = static_cast<int>(file.patchCount / 2);
        char name[32];
        std::snprintf(name, sizeof(name), "%02ix%02i_%u.dds", patch.gridX + half, patch.gridZ + half, static_cast<unsigned>(p % 2 + 1));
        std::string data, gameData;
        DdsImage editor, game;
        if (!readEngineFile(detailBase.substr(0, at) + "/Editor" + detailBase.substr(at) + name, data) || !editor.read(data, error))
            continue;
        const bool made = readEngineFile(detailBase + name, gameData);
        if ((!made || game.read(gameData, error)) && countChangedPaint(editor, made ? &game : 0))
            ++(made ? differ : missing);
    }
    if (differ || missing)
        logLine(LogLevel::Warning, "terrain: the painted ground is not the ground the game draws: %u of the game's detail maps differ "
                "and %u are missing. Compile > Rebuild All Ground makes them again", static_cast<unsigned>(differ),
                static_cast<unsigned>(missing));

    const world::IHeightmap* const primary = cluster->getPrimaryHeightmap();
    int sizeX = 0, sizeZ = 0;
    if (primary)
        primary->getSize(sizeX, sizeZ);
    if (sizeX != static_cast<int>(file.patchCount * file.patchSize) + 1)
    {
        logLine(LogLevel::Info, "terrain: the heightmap of %d points is not the size the game's ground was made with (%u): not compared",
                sizeX, file.patchCount * file.patchSize + 1);
        return std::string();
    }
    const TerrainHeightGap gap = compareTerrainHeights(file, [cluster](float x, float z) {
        return static_cast<double>(cluster->getHeightInWorldCoords(x, z));
    }, 0.011f);
    if (!gap.points)
        return std::string();
    char text[400];
    std::snprintf(text, sizeof(text), "The heights of this level are not those of the ground the game draws: %u points in %u of %u "
                  "ground patches differ, by up to %.2f m. Another program may have changed them. Compile > Rebuild All Ground "
                  "makes the ground again.", static_cast<unsigned>(gap.points), static_cast<unsigned>(gap.patches),
                  static_cast<unsigned>(file.patches.size()), gap.largest);
    logLine(LogLevel::Warning, "terrain: %s", text);
    return text;
}

bool EditableTerrain::compileTerrain(const TerrainEditing& saved, RoadNetwork& roads,
                                     std::vector<std::pair<std::string, std::string> >& files,
                                     std::vector<std::string>& unused, std::string& result, std::string& warning)
{
    using namespace dice::hfe;
    files.clear();
    warning.clear();
    if (!m_editable)
    {
        result = "the terrain is not editable (start with +editableTerrain 1)";
        return false;
    }
    world::IHeightmapCluster* const cluster =
        classManager ? static_cast<world::IHeightmapCluster*>(classManager->getSingleton("HeightmapCluster")) : 0;
    world::IHeightmap* const primary = cluster ? cluster->getPrimaryHeightmap() : 0;
    if (!primary)
    {
        result = "the level has no primary heightmap";
        return false;
    }
    const std::string levelPath = "Levels/" + m_level + "/";
    std::string bytes, error;
    TerrainRawFile templ;
    if (!readEngineFile(levelPath + "terraindata.raw", bytes) || !templ.parse(bytes, error))
    {
        result = "the level's terraindata.raw cannot be read" + (error.empty() ? std::string() : ": " + error);
        return false;
    }

    // A new level's file draws no ground: its first terrain save compiles every patch, as the retail editor's does.
    bool first = true;
    for (size_t p = 0; p < templ.patches.size() && first; ++p)
        first = templ.patches[p].layers.empty();
    const bool every = first || m_compileAll;

    // The weights: the staged editor detail maps <detail base with /Editor><XXxZZ>_1 and _2; layer 3k + c is byte c of
    // map k's texels, as QuadPatchEditable::importLayer reads them. A patch without a map has no weight in its layers.
    std::string detailBase;
    for (size_t i = 0; i < m_baseNames.size() && detailBase.empty(); ++i)
    {
        const size_t at = m_baseNames[i].find("/Detailmaps");
        if (at != std::string::npos)
            detailBase = m_baseNames[i].substr(0, at) + "/Editor" + m_baseNames[i].substr(at);
    }
    if (detailBase.empty())
    {
        result = "the terrain has no detail map base name";
        return false;
    }
    const int half = static_cast<int>(templ.patchCount) / 2;
    std::vector<std::vector<unsigned char> > weights(templ.patches.size() * 6);
    int maps = 0;
    for (size_t p = 0; p < templ.patches.size(); ++p)
    {
        for (int k = 0; k < 2; ++k)
        {
            char name[32];
            std::snprintf(name, sizeof(name), "%02ix%02i_%i.dds", templ.patches[p].gridX + half, templ.patches[p].gridZ + half,
                          k + 1);
            std::string data;
            if (!readWholeFile(m_staging + "/" + detailBase + name, data))
                continue;
            DdsImage image;
            if (!image.read(data, error) || image.width != kEditorDetailmapSize || image.height != kEditorDetailmapSize)
            {
                result = detailBase + name + " is not a " + std::to_string(kEditorDetailmapSize) + "-square detail map" +
                         (error.empty() ? std::string() : ": " + error);
                return false;
            }
            ++maps;
            for (int c = 0; c < 3; ++c)
            {
                std::vector<unsigned char>& layer = weights[p * 6 + 3 * k + c];
                layer.resize(image.pixels.size());
                bool any = false;
                for (size_t t = 0; t < layer.size(); ++t)
                {
                    layer[t] = static_cast<unsigned char>(image.pixels[t] >> (8 * c));
                    any = any || layer[t] != 0;
                }
                if (!any)
                    layer.clear();
            }
        }
    }

    // A whole compile draws ground only where a detail map has weight.
    std::string bare;
    for (size_t p = 0; p < templ.patches.size() && every && !first; ++p)
    {
        bool weighted = templ.patches[p].layers.empty();
        for (int layer = 0; layer < 6 && !weighted; ++layer)
            weighted = !weights[p * 6 + layer].empty();
        char name[16];
        std::snprintf(name, sizeof(name), "%02ix%02i", templ.patches[p].gridX + half, templ.patches[p].gridZ + half);
        if (!weighted)
            bare += (bare.empty() ? "" : ", ") + std::string(name);
    }
    if (!bare.empty())
    {
        result = "these patches have no painted detail map, so the whole ground cannot be made again: " + bare;
        return false;
    }

    TerrainCompileSource source;
    source.height = [cluster](float x, float z) { return cluster->getHeightInWorldCoords(x, z); };
    source.seaWaterLevel = cluster->getSeaWaterLevel();
    int sizeX = 0, sizeZ = 0;
    primary->getSize(sizeX, sizeZ);
    source.heightmapSize = sizeX;
    source.weightSize = kEditorDetailmapSize;
    if (!every)
        source.heightBefore = [&saved](float x, float z) { return saved.savedHeight(x, z); };
    source.seaWaterLevelBefore = saved.savedSeaLevel();
    source.primaryScaleY = saved.changedScale(true);
    source.secondaryScaleY = saved.changedScale(false);
    source.painted = [this, &templ](int patch) {
        return m_detailPainted.count(std::make_pair(templ.patches[patch].gridX, templ.patches[patch].gridZ)) != 0;
    };
    source.weights = [&weights](int patch, int layer) -> const unsigned char* {
        const std::vector<unsigned char>& w = weights[static_cast<size_t>(patch) * 6 + layer];
        return w.empty() ? 0 : &w[0];
    };
    // The ring: the surrounding sectors whose heightmap is marked modified, by ring slot (sector x, z). The retail save
    // also wrote the sectors whose surrounding patch existed; here showing a sector is the view only, and activating
    // it (EditorTerrain.sector) marks it.
    static const int kSectors[8][2] = { { -1, 1 }, { 0, 1 }, { 1, 1 }, { 1, 0 }, { 1, -1 }, { 0, -1 }, { -1, -1 }, { -1, 0 } };
    for (int slot = 0; slot < 8; ++slot)
        if (sectorModified(kSectors[slot][0], kSectors[slot][1]))
            source.ringSlots.push_back(slot);
    // The ground properties' layers (the name as the compiled file holds it: no extension) and far terrain.
    source.replaceDetailTextures = true;
    source.detailTextures = templ.detailTextures;
    source.detailTextures.resize(6);
    for (std::map<int, GroundLayer>::const_iterator it = m_ground.layers.begin(); it != m_ground.layers.end(); ++it)
    {
        if (it->first < 0 || it->first > 5)
            continue;
        TerrainRawDetailTexture& texture = source.detailTextures[it->first];
        std::string name = it->second.detailTexture;
        if (name.size() > 4 && lowered(name.substr(name.size() - 4)) == ".dds")
            name.erase(name.size() - 4);
        texture.name = name;
        texture.planeMap = static_cast<unsigned char>(it->second.planeMap);
        texture.sideTiling[0] = it->second.sideTiling[0];
        texture.sideTiling[1] = it->second.sideTiling[1];
        texture.topTiling = it->second.topTiling;
        texture.yOffset = it->second.yOffset;
        texture.envMap = it->second.envMap ? 1 : 0;
    }
    source.replaceFar = true;
    source.farSideTiling[0] = m_ground.misc.farSideTiling[0];
    source.farSideTiling[1] = m_ground.misc.farSideTiling[1];
    source.farTopTilingHi = m_ground.misc.farTopTilingHi;
    source.farTopTilingLow = m_ground.misc.farTopTilingLow;
    source.farYOffset = m_ground.misc.farYOffset;

    // A painted patch's maps before the paint, as the terrain was opened with them: the level's editor detail map, or its
    // game detail map scaled (stageEditorCopies). One patch at a time.
    const std::string gameDetailBase = detailBase.substr(0, detailBase.find("/Editor")) +
                                       detailBase.substr(detailBase.find("/Editor") + 7);
    int patchBefore = -1;
    DdsImage mapsBefore[2];
    std::vector<unsigned char> weightsBefore[6];
    const auto loadBefore = [&](int patch) {
        if (patch == patchBefore)
            return;
        patchBefore = patch;
        for (int k = 0; k < 2; ++k)
        {
            char name[32];
            std::snprintf(name, sizeof(name), "%02ix%02i_%i.dds", templ.patches[patch].gridX + half,
                          templ.patches[patch].gridZ + half, k + 1);
            DdsImage& map = mapsBefore[k];
            std::string data, ignored;
            if ((!readEngineFile(detailBase + name, data) && !readEngineFile(gameDetailBase + name, data))
                || !map.read(data, ignored))
            {
                map.width = map.height = kEditorDetailmapSize;          // no map: no weight
                map.pixels.assign(static_cast<size_t>(kEditorDetailmapSize) * kEditorDetailmapSize, 0u);
            }
            if (map.width != kEditorDetailmapSize || map.height != kEditorDetailmapSize)
                map = map.scaled(kEditorDetailmapSize, kEditorDetailmapSize);
            for (int c = 0; c < 3; ++c)
            {
                std::vector<unsigned char>& layer = weightsBefore[3 * k + c];
                layer.resize(map.pixels.size());
                for (size_t t = 0; t < layer.size(); ++t)
                    layer[t] = static_cast<unsigned char>(map.pixels[t] >> (8 * c));
            }
        }
    };
    source.weightsBefore = [&](int patch, int layer) -> const unsigned char* {
        loadBefore(patch);
        return &weightsBefore[layer][0];
    };

    TerrainRawFile compiled;
    if (!compileTerrainRaw(templ, source, compiled, error))
    {
        result = error;
        return false;
    }
    const size_t emptied = every && !first ? countEmptiedCells(templ, compiled, source.seaWaterLevel) : 0;
    if (emptied)
        warning = std::to_string(emptied) + " ground squares the game draws now have no paint in the detail maps: they would be holes";
    const std::string rawPath = m_staging + "/" + levelPath + "terraindata.raw";
    makeFolders(rawPath);
    if (!writeWhole(rawPath, compiled.render()))
    {
        result = "cannot write " + rawPath;
        return false;
    }
    files.push_back(std::make_pair(rawPath, std::string("terraindata.raw")));

    // The game textures of the painted patches (a new level's first save: of all), changed where the paint is; the
    // others keep theirs. A detail map is
    // written when one of its three layers has triangles, R5G6B5 when the patch draws a layer above 2 and DXT1
    // otherwise, from the editor detail map halved by the box filter, without mips (the retail writer's nvdxt
    // settings). The colormaps are drawn by compileColormaps.
    std::string lowDetailBase;
    for (size_t i = 0; i < m_baseNames.size() && lowDetailBase.empty(); ++i)
        if (lowered(m_baseNames[i]).find("/lowdetailmaps") != std::string::npos)
            lowDetailBase = m_baseNames[i];
    // The low-detail maps: QuadPatchEditable::rebuildLowDetailMap over the editor detail maps, halved by the box filter
    // to the renderer's default -prescale 256 256 and written as DXT1 with the mip chain (the retail writer's nvdxt
    // settings). Every patch's when a layer's low-detail type changed since the level's maps were built or detail was
    // painted in a level without any, else those of the detail-painted patches; none while the types are unknown, so the
    // level's stay.
    int types[6];
    bool typesChanged = false;
    for (int layer = 0; layer < 6; ++layer)
    {
        types[layer] = lowDetailType(layer);
        typesChanged = typesChanged || types[layer] != m_compiledLowDetailTypes[layer];
    }
    const bool lowDetail = m_lowDetailTypesKnown && !lowDetailBase.empty();
    bool lowDetailMade = false;
    for (size_t p = 0; p < compiled.patches.size() && !lowDetailMade; ++p)
    {
        char name[16];
        std::snprintf(name, sizeof(name), "%02ix%02i", compiled.patches[p].gridX + half, compiled.patches[p].gridZ + half);
        lowDetailMade = io::fileManager->fileExists(lowDetailBase + name + ".dds");
    }
    const bool lowDetailAll = lowDetail && (first || typesChanged || (!lowDetailMade && !m_detailPainted.empty()));
    // The game textures are copied into the level by their path under it: a base name elsewhere is refused.
    const auto inLevel = [&levelPath](const std::string& name) {
        return name.empty() || lowered(name).compare(0, levelPath.size(), lowered(levelPath)) == 0;
    };
    const bool insideLevel = inLevel(gameDetailBase) && inLevel(lowDetailBase);
    if (!insideLevel && (every || !m_detailPainted.empty() || lowDetailAll))
    {
        result = "the terrain's texture base names lie outside " + levelPath + ": its game textures are not this level's";
        return false;
    }
    const size_t beforeColormaps = files.size();
    if (!compileColormaps(roads, first, files, result, warning))
        return false;
    const int colormaps = static_cast<int>(files.size() - beforeColormaps);
    int detailMaps = 0, lowDetailMaps = 0;
    unused.clear();
    std::string defaultMap;
    if (first)
        readWholeFile("bf2editor/Content/Terrain/defaultdetail_2.dds", defaultMap);
    for (size_t p = 0; p < compiled.patches.size(); ++p)
    {
        const std::pair<int, int> place(compiled.patches[p].gridX, compiled.patches[p].gridZ);
        char name[16];
        std::snprintf(name, sizeof(name), "%02ix%02i", place.first + half, place.second + half);
        const auto ownDetailMap = [&](int k) {
            return io::fileManager->fileExists(detailBase + name + "_" + std::to_string(k + 1) + ".dds");
        };
        const bool rebuilt = first || (m_compileAll && (ownDetailMap(0) || ownDetailMap(1)));
        if (rebuilt || m_detailPainted.count(place))
        {
            int highest = -1;
            bool needed[2] = { false, false };
            for (size_t l = 0; l < compiled.patches[p].layers.size(); ++l)
            {
                const unsigned index = compiled.patches[p].layers[l].detailIndex;
                if (index > 5)
                    continue;
                highest = static_cast<int>(index) > highest ? static_cast<int>(index) : highest;
                needed[index / 3] = true;
            }
            for (int k = 0; k < 2; ++k)
            {
                const std::string suffix = std::string(name) + "_" + std::to_string(k + 1) + ".dds";
                if (!needed[k])
                {
                    std::string made;
                    if (k == 1 && !defaultMap.empty() && readEngineFile(gameDetailBase + suffix, made) && made == defaultMap)
                        unused.push_back((gameDetailBase + suffix).substr(levelPath.size()));
                    continue;
                }
                std::string data;
                DdsImage editor;
                if (!readWholeFile(m_staging + "/" + detailBase + suffix, data) || !editor.read(data, error))
                {
                    result = "the editor detail map " + detailBase + suffix + " cannot be read";
                    return false;
                }
                const bool wide = highest >= 3;
                const auto encode = [wide](const DdsImage& image) {
                    return wide ? encodeR5G6B5(image) : encodeDxt1(image, false);
                };
                std::string texture;
                if (rebuilt)
                    texture = encode(halveBox(editor));
                else
                {
                    std::string game;
                    readEngineFile(gameDetailBase + suffix, game);
                    loadBefore(static_cast<int>(p));
                    texture = encodePaint(game, halveBox(mapsBefore[k]), halveBox(editor), encode);
                }
                const std::string target = m_staging + "/" + gameDetailBase + suffix;
                makeFolders(target);
                if (!writeWhole(target, texture))
                {
                    result = "cannot write " + target;
                    return false;
                }
                files.push_back(std::make_pair(target, (gameDetailBase + suffix).substr(levelPath.size())));
                ++detailMaps;
            }
        }
        if (lowDetail && (lowDetailAll || rebuilt || m_detailPainted.count(place)))
        {
            DdsImage editor[2];
            const DdsImage* maps[2] = { 0, 0 };
            for (int k = 0; k < 2; ++k)
            {
                const std::string suffix = std::string(name) + "_" + std::to_string(k + 1) + ".dds";
                std::string data;
                if (!readWholeFile(m_staging + "/" + detailBase + suffix, data))
                    continue;                                   // a patch without the map: its layers weigh nothing
                if (!editor[k].read(data, error) || editor[k].width != kEditorDetailmapSize
                    || editor[k].height != kEditorDetailmapSize)
                {
                    result = "the editor detail map " + detailBase + suffix + " cannot be read";
                    return false;
                }
                maps[k] = &editor[k];
            }
            const auto lowDetailMap = [&types](const DdsImage* const from[2]) {
                DdsImage low = buildLowDetailMap(from, types, kEditorDetailmapSize);
                while (low.width > kLowDetailmapSize)
                    low = halveBox(low);
                return low;
            };
            const auto encode = [](const DdsImage& image) { return encodeDxt1(image, true); };
            std::string texture;
            if (lowDetailAll || rebuilt)
                texture = encode(lowDetailMap(maps));
            else
            {
                loadBefore(static_cast<int>(p));
                const DdsImage* const old[2] = { &mapsBefore[0], &mapsBefore[1] };
                std::string game;
                readEngineFile(lowDetailBase + name + ".dds", game);
                texture = encodePaint(game, lowDetailMap(old), lowDetailMap(maps), encode);
            }
            const std::string target = m_staging + "/" + lowDetailBase + name + ".dds";
            makeFolders(target);
            if (!writeWhole(target, texture))
            {
                result = "cannot write " + target;
                return false;
            }
            files.push_back(std::make_pair(target, (lowDetailBase + name + ".dds").substr(levelPath.size())));
            ++lowDetailMaps;
        }
    }

    size_t layers = 0;
    for (size_t p = 0; p < compiled.patches.size(); ++p)
        layers += compiled.patches[p].layers.size();
    const char* const lowDetailNote = lowDetailAll ? typesChanged ? " (every patch's: a layer's low-detail type changed)"
                                                                  : " (every patch's: the level had none)"
                                    : !lowDetail && !m_detailPainted.empty()
                                    ? " (the level's kept: the layers' low-detail types are unknown)" : "";
    char text[400];
    std::snprintf(text, sizeof(text), "terrain compiled into the staging folder: %u patches (%u detail maps read), %u layer "
                  "records, %u surrounding sectors, %u culler nodes; %d game detail map%s and %d colormap%s of painted "
                  "patches, %d low-detail map%s%s", static_cast<unsigned>(compiled.patches.size()),
                  static_cast<unsigned>(maps), static_cast<unsigned>(layers), static_cast<unsigned>(compiled.ring.size()),
                  static_cast<unsigned>(compiled.culler.size()), detailMaps, detailMaps == 1 ? "" : "s", colormaps,
                  colormaps == 1 ? "" : "s", lowDetailMaps, lowDetailMaps == 1 ? "" : "s", lowDetailNote);
    result = text;
    if (!warning.empty())
        result += "; WARNING: " + warning;
    return true;
}

bool EditableTerrain::overgrowthAvailable(std::string& why) const
{
    if (!m_editable)
    {
        why = "the terrain is not editable (start with +editableTerrain 1)";
        return false;
    }
    // The renderer's Overgrowth rows answer only while the level has an overgrowth.
    const ConsoleLineResult r = runConsoleLine("Overgrowth.path");
    if (r.failed || r.output.empty() || r.output.find("Unknown") != std::string::npos)
    {
        why = "this level has no overgrowth";
        return false;
    }
    return true;
}

// Overgrowth.getMaterialList's answer: "tree1 [1]\pinebushes [2]".
std::vector<std::pair<std::string, int> > EditableTerrain::materialPairs(const std::string& list)
{
    std::vector<std::pair<std::string, int> > out;
    size_t start = 0;
    while (start < list.size())
    {
        size_t end = list.find('\\', start);
        if (end == std::string::npos)
            end = list.size();
        const std::string item = list.substr(start, end - start);
        const size_t open = item.rfind('[');
        if (open != std::string::npos && open > 0)
            out.push_back(std::make_pair(trimmed(item.substr(0, open)), std::atoi(item.c_str() + open + 1)));
        start = end + 1;
    }
    return out;
}

bool EditableTerrain::paintOvergrowth(const TerrainBrushSettings& brush, float x, float z, float radius, bool secondary,
                                      std::string& error)
{
    if (!overgrowthAvailable(error))
        return false;
    char line[160];
    if (brush.overgrowthShadow)
        std::snprintf(line, sizeof(line), "Overgrowth.paintShadowmap %f %f %f %d", x, z, radius,
                      secondary ? 0 : brush.overgrowthShade);
    else
        std::snprintf(line, sizeof(line), "Overgrowth.paintMaterial %f %f %f %d", x, z, radius,
                      secondary ? 0 : brush.overgrowthMaterial);
    if (m_lastOvergrowthCommand == line)
        return true;
    const ConsoleLineResult r = runConsoleLine(line);
    if (r.failed || !r.output.empty())
    {
        error = std::string(line) + " answered '" + r.output + "'";
        return false;
    }
    m_lastOvergrowthCommand = line;
    m_overgrowthPainted = true;
    return true;
}

bool EditableTerrain::applyOvergrowth(const OvergrowthScript& script, std::string& result)
{
    if (!overgrowthAvailable(result))
        return false;
    const std::string folder = overgrowthFolder(), root = m_staging + "/overgrowth";
    if (folder.empty() || folder[folder.size() - 1] != '/')
    {
        result = "the overgrowth's path '" + folder + "' is not a folder";
        return false;
    }
    makeFolders(root + "/" + folder + "x");
    int missing = 0;
    stageAtlasSources(folder, root, missing);
    bool types = false;
    for (size_t m = 0; m < script.materials.size(); ++m)
        for (size_t t = 0; t < script.materials[m].types.size(); ++t)
        {
            types = true;
            if (!stageGeometryTextures(overgrowthValue(script.materials[m].types[t].values, "geometry"), root, result))
                return false;
        }

    const StagingRedirect redirect(root);
    const std::string path = runConsoleLine("Overgrowth.path").output;
    std::string failed;
    const auto line = [&failed](const std::string& text) {
        const ConsoleLineResult r = runConsoleLine(text);
        if (r.failed && failed.empty())
            failed = text + " answered '" + r.output + "'";
        return r.output;
    };
    // The maps as they are painted, read back below.
    line("Overgrowth.editorEnable 1");
    line("Overgrowth.save");
    // Every change of a type grows the plants again. Without a path the first one only puts the grown plants away, and
    // the others find nothing to grow.
    line("Overgrowth.path \"\"");
    const std::string materials = line("Overgrowth.getMaterialList");
    for (const std::pair<std::string, int>& old : materialPairs(materials))
    {
        line("Overgrowth.setActiveMaterial " + old.first);
        const std::string names = line("Overgrowth.getTypeList");
        if (!names.empty())
        {
            line("Overgrowth.setActiveType " + names.substr(0, names.find('\\')));
            line("OvergrowthType.density 0");
        }
        line("Overgrowth.removeActiveMaterial");
    }
    std::istringstream lines(script.render());
    std::string text;
    while (std::getline(lines, text))
        if (lowered(text).compare(0, 15, "overgrowth.path") != 0 && lowered(text) != "overgrowth.preload")
            line(text);
    line("Overgrowth.path " + path);
    line("Overgrowth.preLoad");
    if (types)
        line("Overgrowth.generateAtlas");
    line("Overgrowth.postLoad");
    if (!failed.empty())
    {
        result = failed;
        return false;
    }
    return true;
}

bool EditableTerrain::generateOvergrowth(std::string& result)
{
    if (!overgrowthAvailable(result))
        return false;
    const std::string folder = overgrowthFolder();
    if (folder.empty() || folder[folder.size() - 1] != '/')
    {
        result = "the overgrowth's path '" + folder + "' is not a folder";
        return false;
    }
    const std::string root = m_staging + "/overgrowth";
    makeFolders(root + "/" + folder + "x");
    int missing = 0;
    const int sources = stageAtlasSources(folder, root, missing);
    {
        StagingRedirect redirect(root);
        runConsoleLine("Overgrowth.editorEnable 1");
        const ConsoleLineResult r = runConsoleLine("Overgrowth.generateAll");
        if (r.failed || !r.output.empty())
        {
            result = "Overgrowth.generateAll answered '" + r.output + "'";
            return false;
        }
    }
    if (!fileExists(root + "/" + folder + "Overgrowth.raw"))
    {
        result = "the regenerated overgrowth was not written to " + root + "/" + folder;
        return false;
    }
    char text[256];
    std::snprintf(text, sizeof(text), "overgrowth regenerated from its maps (%d atlas source%s staged%s); the level's "
                  "files change when it is saved", sources, sources == 1 ? "" : "s",
                  missing ? (", " + std::to_string(missing) + " unreadable").c_str() : "");
    result = text;
    return true;
}

bool EditableTerrain::saveOvergrowth(std::vector<std::pair<std::string, std::string> >& files, std::string& result)
{
    files.clear();
    if (!generateOvergrowth(result))
        return false;
    const std::string folder = overgrowthFolder();
    const std::string root = m_staging + "/overgrowth";
    static const char* const kData[] = { "Overgrowth.con", "Overgrowth.raw", "OvergrowthShadowmap.raw",
                                         "OvergrowthCollision.con" };
    // The files of an earlier save would pass for a part that is not written now.
    for (size_t i = 0; i < sizeof(kData) / sizeof(kData[0]); ++i)
    {
        const std::string staged = root + "/" + folder + kData[i];
        if (fileExists(staged) && !DeleteFileA(staged.c_str()))
        {
            result = "could not replace " + staged;
            return false;
        }
    }
    {
        StagingRedirect redirect(root);
        const ConsoleLineResult r = runConsoleLine("Overgrowth.save");
        if (r.failed || !r.output.empty())
        {
            result = "Overgrowth.save answered '" + r.output + "'";
            return false;
        }
    }
    const std::string levelPrefix = "levels/" + lowered(m_level) + "/";
    if (lowered(folder).compare(0, levelPrefix.size(), levelPrefix) != 0)
    {
        result = "the overgrowth's path " + folder + " lies outside the level";
        return false;
    }
    const std::string inLevel = folder.substr(levelPrefix.size());
    for (size_t i = 0; i < sizeof(kData) / sizeof(kData[0]); ++i)
    {
        const std::string staged = root + "/" + folder + kData[i];
        if (!fileExists(staged))
        {
            result = std::string("the overgrowth save did not write ") + kData[i];
            files.clear();
            return false;
        }
        files.push_back(std::make_pair(staged, inLevel + kData[i]));
    }
    // The atlas only follows a change of types: a rebuilt atlas of the same textures is left out of the level.
    std::string stagedCon, levelCon;
    readWholeFile(root + "/" + folder + "Overgrowth.con", stagedCon);
    readEngineFile(folder + "Overgrowth.con", levelCon);
    const bool typesChanged = overgrowthTypeLines(stagedCon) != overgrowthTypeLines(levelCon);
    if (typesChanged)
    {
        // The builder writes its output path into the .tai's first (comment) line; the stock form names the mod's
        // folder instead, so no local staging path reaches the level.
        std::string tai;
        const std::string taiPath = root + "/" + folder + "OvergrowthAtlas.tai";
        if (readWholeFile(taiPath, tai) && !tai.empty() && tai[0] == '#')
        {
            const std::string mod = dice::hfe::settings->stringGet("GSModDirectory", std::string());
            std::string stockFolder = folder;
            std::replace(stockFolder.begin(), stockFolder.end(), '/', '\\');
            size_t end = tai.find('\n');
            if (end != std::string::npos && end > 0 && tai[end - 1] == '\r')
                --end;
            tai = "# " + mod + stockFolder + "OvergrowthAtlas.tai" + (end == std::string::npos ? std::string() : tai.substr(end));
            writeWhole(taiPath, tai);
        }
        WIN32_FIND_DATAA found;
        const HANDLE search = FindFirstFileA((root + "/" + folder + "OvergrowthAtlas*").c_str(), &found);
        if (search != INVALID_HANDLE_VALUE)
        {
            do
            {
                if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                    files.push_back(std::make_pair(root + "/" + folder + found.cFileName, inLevel + found.cFileName));
            } while (FindNextFileA(search, &found));
            FindClose(search);
        }
    }
    result = typesChanged ? "the atlas rebuilt for the changed types" : "the atlas kept: the types are unchanged";
    return true;
}

bool EditableTerrain::traceLightmaps(bool primary, bool surrounding,
                                     std::vector<std::pair<std::string, std::string> >& files, std::string& result)
{
    using namespace dice::hfe;
    files.clear();
    if (!m_editable)
    {
        result = "the terrain is not editable (start with +editableTerrain 1)";
        return false;
    }
    const std::string levelPrefix = "levels/" + lowered(m_level) + "/";
    if (m_lightmapBase.empty() || lowered(m_lightmapBase).compare(0, levelPrefix.size(), levelPrefix) != 0)
    {
        result = "Terrain.con's lightmap base name does not lie in the level (" + m_lightmapBase + ")";
        return false;
    }
    // The generator writes the patches' lightmaps under the lightmap base and the ring patches' under its editor
    // variant ("/Editor" before "/Lightmap", as the renderer inserts it).
    std::vector<std::string> folders(1, folderOf(m_lightmapBase));
    const size_t at = m_lightmapBase.find("/Lightmap");
    if (at != std::string::npos)
        folders.push_back(folderOf(m_lightmapBase.substr(0, at) + "/Editor" + m_lightmapBase.substr(at)));
    std::vector<std::map<std::string, unsigned long long> > before;
    for (size_t i = 0; i < folders.size(); ++i)
        before.push_back(ddsWriteTimes(m_staging + "/" + folders[i]));
    const ConsoleLineResult primaryWas = runConsoleLine("terrain.drawPrimaryLightmaps");
    const ConsoleLineResult surroundingWas = runConsoleLine("terrain.drawSurroundingLightmaps");
    if (primaryWas.failed || surroundingWas.failed)
    {
        result = "the renderer binds no terrain.drawPrimaryLightmaps / drawSurroundingLightmaps (the editor's renderer "
                 "flavour does): " + primaryWas.output + surroundingWas.output;
        return false;
    }
    runConsoleLine(std::string("terrain.drawPrimaryLightmaps ") + (primary ? "1" : "0"));
    runConsoleLine(std::string("terrain.drawSurroundingLightmaps ") + (surrounding ? "1" : "0"));
    const std::string previous = settings->stringGet(kSavePathKey, std::string());
    settings->stringSet(kSavePathKey, m_staging);
    const ConsoleLineResult traced = runConsoleLine("lightmapGeneration.traceTerrain");
    // The patches read their lightmaps again from the save path, the staging folder.
    m_editable->rebuildTerrain();
    settings->stringSet(kSavePathKey, previous);
    runConsoleLine("terrain.drawPrimaryLightmaps " + trimmed(primaryWas.output));
    runConsoleLine("terrain.drawSurroundingLightmaps " + trimmed(surroundingWas.output));
    if (traced.failed || trimmed(traced.output) == "0")
    {
        result = "lightmapGeneration.traceTerrain answered '" + traced.output + "'";
        return false;
    }
    for (size_t i = 0; i < folders.size(); ++i)
    {
        const std::map<std::string, unsigned long long> after = ddsWriteTimes(m_staging + "/" + folders[i]);
        for (std::map<std::string, unsigned long long>::const_iterator it = after.begin(); it != after.end(); ++it)
        {
            const std::map<std::string, unsigned long long>::const_iterator old = before[i].find(it->first);
            if (old == before[i].end() || old->second != it->second)
                files.push_back(std::make_pair(m_staging + "/" + folders[i] + it->first,
                                               folders[i].substr(levelPrefix.size()) + it->first));
        }
    }
    return true;
}

bool EditableTerrain::setSectorShown(int x, int z, bool shown, std::string& result)
{
    using namespace dice::hfe;
    if (!m_editable)
    {
        result = "the terrain is not editable (start with +editableTerrain 1)";
        return false;
    }
    const int slot = ringSlot(x, z);
    if (slot < 0)
    {
        result = "a surrounding sector is x, z in -1..1 (0, 0 is the primary tile)";
        return false;
    }
    world::IHeightmapCluster* const cluster =
        classManager ? static_cast<world::IHeightmapCluster*>(classManager->getSingleton("HeightmapCluster")) : 0;
    if (!cluster || !cluster->getHeightmapInSector(x, z))
    {
        result = "no tile in sector " + std::to_string(x) + "," + std::to_string(z);
        return false;
    }
    char text[96];
    std::snprintf(text, sizeof(text), "sector %d,%d (ring slot %d) %s", x, z, slot, shown ? "shown" : "hidden");
    result = text;
    if (m_sectorShown[slot] == shown)
        return true;
    // The patch reads its textures from <Editor_LevelSavePath><editor base>_s<slot>: the staging folder for the call.
    const std::string key = "Editor_LevelSavePath";
    const std::string previous = settings->stringGet(key, std::string());
    settings->stringSet(key, m_staging);
    if (shown)
        m_editable->createSurroundingPatch(slot);
    else
        m_editable->removeSurroundingPatch(slot);
    settings->stringSet(key, previous);
    m_sectorShown[slot] = shown;
    return true;
}

bool EditableTerrain::sectorShown(int x, int z) const
{
    const int slot = ringSlot(x, z);
    return slot >= 0 && m_sectorShown[slot];
}

void EditableTerrain::loadGround(const std::string& levelPath, const std::vector<std::string>& lines)
{
    m_ground = GroundProperties();
    std::string text, error;
    std::string raw, rawError;
    TerrainRawLayers compiled;
    const bool haveCompiled = readEngineFile(levelPath + "terraindata.raw", raw) && compiled.read(raw, rawError);
    const std::string file = levelPath + "Editor/GroundProperties.con";
    m_lowDetailTypesKnown = false;
    if (readEngineFile(file, text) && (m_ground.parse(text, error) || !m_ground.layers.empty()))
    {
        if (!error.empty())
            logLine(LogLevel::Warning, "terrain: %s: %s is not understood; a save keeps the line", file.c_str(), error.c_str());
        m_groundSource = file;
        m_lowDetailTypesKnown = true;
    }
    else
    {
        if (!text.empty())
            logLine(LogLevel::Warning, "terrain: %s: %s - the compiled terrain's layers are used instead", file.c_str(),
                    error.c_str());
        const std::vector<std::string> unread = m_ground.unread;
        m_ground = GroundProperties();
        m_ground.unread = unread;
        // The terrain's own settings as the editor branch gives them (what the retail editor wrote back), the LOD
        // distance from the renderer.
        for (size_t i = 0; i < lines.size(); ++i)
        {
            const size_t space = lines[i].find_first_of(" \t");
            if (space == std::string::npos)
                continue;
            const std::string command = lowered(lines[i].substr(0, space));
            const std::string value = trimmed(lines[i].substr(space + 1));
            std::string ignored;
            if (isFarTilingCommand(command))
                m_ground.setMisc(command.substr(8), value, ignored);
        }
        m_ground.misc.lodSwitchDistance = m_editable->getLodSwitchDistance();
        if (haveCompiled)
        {
            for (size_t i = 0; i < compiled.layers.size() && i < 6; ++i)
            {
                const TerrainRawLayer& c = compiled.layers[i];
                GroundLayer layer;
                if (!c.name.empty())
                    layer.detailTexture = c.name + ".dds";
                layer.planeMap = c.planeMap;
                layer.sideTiling[0] = c.sideTiling[0];
                layer.sideTiling[1] = c.sideTiling[1];
                layer.topTiling = c.topTiling;
                layer.yOffset = c.yOffset;
                layer.envMap = c.envMap;
                m_ground.layers[static_cast<int>(i)] = layer;
            }
            m_groundSource = levelPath + "terraindata.raw (the compiled terrain's layers)";
        }
        else
        {
            m_groundSource = "none (no Editor/GroundProperties.con, and terraindata.raw: " + rawError + ")";
        }
    }
    bool anyType = false;
    for (std::map<int, GroundLayer>::const_iterator it = m_ground.layers.begin(); it != m_ground.layers.end(); ++it)
        anyType = anyType || it->second.lowDetailType != 0;
    if (!anyType && haveCompiled && recoverLowDetailTypes(compiled.patchCount))
        m_lowDetailTypesKnown = true;
    for (int layer = 0; layer < 6; ++layer)
        m_compiledLowDetailTypes[layer] = lowDetailType(layer);
    m_groundSaved = m_ground;
    std::string notApplied;
    for (std::map<int, GroundLayer>::const_iterator it = m_ground.layers.begin(); it != m_ground.layers.end(); ++it)
    {
        const std::string missing = applyGroundLayer(m_editable, it->first, it->second);
        if (!missing.empty())
            notApplied += (notApplied.empty() ? "" : "; ") + std::string("layer ") + std::to_string(it->first) + ": " + missing;
    }
    applyGroundMisc(m_editable, m_ground.misc);
    logLine(LogLevel::Info, "terrain: ground properties from %s: %u layer%s%s%s", m_groundSource.c_str(),
            static_cast<unsigned>(m_ground.layers.size()), m_ground.layers.size() == 1 ? "" : "s",
            notApplied.empty() ? "" : ", not applied: ", notApplied.c_str());
}

// [added] The compiled terrain holds no low-detail types, and no stock level ships its ground properties: the types are
// recovered from the level's game detail and low-detail maps (Framework/TerrainLowDetail), and taken when they explain
// the low-detail maps to within kLowDetailFit. A level without low-detail maps, such as a new one, keeps the types it has.
bool EditableTerrain::recoverLowDetailTypes(unsigned patchCount)
{
    std::string detailBase, lowDetailBase;
    for (size_t i = 0; i < m_baseNames.size(); ++i)
    {
        const std::string name = lowered(m_baseNames[i]);
        if (lowDetailBase.empty() && name.find("/lowdetailmaps") != std::string::npos)
            lowDetailBase = m_baseNames[i];
        else if (detailBase.empty() && name.find("/detailmaps") != std::string::npos)
            detailBase = m_baseNames[i];
    }
    if (detailBase.empty() || lowDetailBase.empty() || patchCount == 0 || patchCount > 64)
    {
        logLine(LogLevel::Warning, "terrain: the layers' low-detail types are unknown (no detail or low-detail base name, "
                "or %u patches per side): saving keeps the level's low-detail maps", patchCount);
        return false;
    }
    std::deque<DdsImage> images;
    std::vector<LowDetailSample> samples;
    bool anyMap = false;
    for (unsigned z = 0; z < patchCount; ++z)
    {
        for (unsigned x = 0; x < patchCount; ++x)
        {
            char name[16];
            std::snprintf(name, sizeof(name), "%02ux%02u", x, z);
            std::string data, error;
            DdsImage image;
            if (!readEngineFile(lowDetailBase + name + ".dds", data))
                continue;
            anyMap = true;
            if (!image.read(data, error))
                continue;
            LowDetailSample sample;
            images.push_back(image);
            sample.lowDetail = &images.back();
            for (int k = 0; k < 2; ++k)
            {
                if (readEngineFile(detailBase + name + "_" + std::to_string(k + 1) + ".dds", data) && image.read(data, error))
                {
                    images.push_back(image);
                    sample.detail[k] = &images.back();
                }
            }
            samples.push_back(sample);
        }
    }
    if (!anyMap)
    {
        logLine(LogLevel::Info, "terrain: the level has no low-detail maps yet: the next save of painted detail makes every patch's");
        return true;
    }
    int types[6] = { 0, 0, 0, 0, 0, 0 };
    float error = 0.0f;
    if (!inferLowDetailTypes(samples, types, error))
    {
        logLine(LogLevel::Warning, "terrain: the layers' low-detail types are unknown (no patch has both a low-detail map "
                "and a detail map): saving keeps the level's low-detail maps");
        return false;
    }
    char list[32];
    std::snprintf(list, sizeof(list), "%d %d %d %d %d %d", types[0], types[1], types[2], types[3], types[4], types[5]);
    if (error > kLowDetailFit)
    {
        logLine(LogLevel::Warning, "terrain: the layers' low-detail types are unknown (the closest, %s, miss the level's "
                "low-detail maps by %.1f of 255): saving keeps the level's low-detail maps", list, error);
        return false;
    }
    for (std::map<int, GroundLayer>::iterator it = m_ground.layers.begin(); it != m_ground.layers.end(); ++it)
        if (it->first >= 0 && it->first < 6)
            it->second.lowDetailType = types[it->first];
    logLine(LogLevel::Info, "terrain: the layers' low-detail types recovered from the level's compiled maps (%u patches): "
            "%s, within %.1f of 255", static_cast<unsigned>(samples.size()), list, error);
    return true;
}

bool EditableTerrain::setGround(int layer, const std::string& name, const std::string& value, std::string& result)
{
    if (!m_editable)
    {
        result = "the terrain is not editable (start with +editableTerrain 1)";
        return false;
    }
    std::string error;
    if (layer < 0)
    {
        if (!m_ground.setMisc(name, value, error))
        {
            result = error;
            return false;
        }
        applyGroundMisc(m_editable, m_ground.misc);
        std::string now;
        m_ground.getMisc(name, now);
        result = name + " " + now;
        return true;
    }
    if (!m_ground.setLayer(layer, name, value, error))
    {
        result = error;
        return false;
    }
    if (lowered(name) == "lowdetailtype")
        m_lowDetailTypesKnown = true;
    const std::string missing = applyGroundLayer(m_editable, layer, m_ground.layers[layer]);
    std::string now;
    m_ground.getLayer(layer, name, now);
    result = "layer " + std::to_string(layer) + " " + name + " " + now;
    if (!missing.empty())
        result += " (kept in GroundProperties.con; not applied to the renderer: " + missing + ")";
    return true;
}

bool EditableTerrain::removeGroundLayer(int layer, std::string& result)
{
    if (!m_ground.layers.erase(layer))
    {
        result = "layer " + std::to_string(layer) + " is not in the ground properties";
        return false;
    }
    result = "layer " + std::to_string(layer) + " taken out of the ground properties";
    return true;
}

int EditableTerrain::technique() const
{
    return m_editable ? m_editable->getShaderTechnique() : -1;
}

std::string EditableTerrain::describe() const
{
    if (!m_editable)
        return "the compiled terrain (start with +editableTerrain 1 for the editable one)";
    char text[200];
    const dice::hfe::Vec3& scale = m_editable->getPrimaryWorldScale();
    std::snprintf(text, sizeof(text), "TerrainEditable: patch size %d, colormap size %d, primary scale %g/%g/%g, technique %d",
                  m_editable->getPatchSize(), m_editable->getPatchColormapSize(), scale.x, scale.y, scale.z,
                  m_editable->getShaderTechnique());
    return text;
}

} // namespace bf2editor
