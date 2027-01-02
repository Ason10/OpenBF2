// Code/Tools/BF2Editor/App/EditorLevel.cpp - see EditorLevel.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/EditorLevel.h"

#include "App/EditorGame.h"
#include "App/LooseContent.h"
#include "App/ModObjects.h"
#include "App/StagingFolder.h"
#include "Framework/EditorConsole.h"
#include "Framework/EditorLog.h"
#include "Framework/GameplayLayers.h"
#include "Framework/LevelObjectFile.h"
#include "Framework/ObjectLibrary.h"

#include "Core/ClassManager.h"
#include "Core/ConsoleObject.h"
#include "Core/ConsoleObjects.h"
#include "Core/EventManager.h"
#include "Core/Ids.h"
#include "Core/LoadStat.h"
#include "Core/SettingsRepostitory.h"
#include "Core/SmartItf.h"
#include "Game/IGame.h"
#include "Game/IGameLogic.h"
#include "Game/Objects/IObject.h"
#include "Game/Objects/IObjectTemplate.h"
#include "IO/Console/Console.h"
#include "IO/File/File.h"
#include "IO/File/FileManager.h"
#include "Scene/Object/ObjectManager.h"
#include "Scene/Object/ObjectTypes/Base/ObjectTemplateManager.h"
#include "Physics/Heightmap.h"
#include "Physics/HeightmapCluster.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <list>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

namespace bf2editor
{

using namespace dice::hfe;

namespace
{
// ECCore event ids the game's load posters use (GameServer::loadPath, GameClient::load).
const unsigned int kPreLoad = 2;            // CEPreLoad: GameLogicInit.con, RendDX9's shader archive
const unsigned int kPostLoad = 3;           // CEPostLoad: nametags, animations, sounds, env maps
const unsigned int kResourcesLoaded = 7;    // CEResourcesLoaded: load stats end, water meshes

// The commands of the level's files that no object answers to, or not one of the active kind, by their lower-case name.
// A level's scripts drop such a line without a word.
std::map<std::string, std::string> g_unknownCommands;

void noteUnknownCommand(const std::string& command)
{
    std::string key = command;
    for (size_t i = 0; i < key.size(); ++i)
        key[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(key[i])));
    g_unknownCommands.insert(std::make_pair(key, command));
}

// [CHOSEN, not recovered] The original editor gives every script of a level its word as the first argument. This engine has not
// got the commands most of them then run, so only a script that the word ends at once gets it: its changes to the mod's sounds and
// weapons are for the game alone. Not while the mod's own scripts run: a full load runs those before any level.
std::string argumentFor(const std::string& script)
{
    return !world::editorLoadsMod && endsForEditor(script) ? std::string(kEditorWord) : std::string();
}

void reportUnknownCommands(const std::string& level)
{
    io::editorUnknownCommand = 0;
    std::string names;
    for (std::map<std::string, std::string>::const_iterator c = g_unknownCommands.begin(); c != g_unknownCommands.end(); ++c)
        names += (names.empty() ? "" : ", ") + c->second;
    if (!names.empty())
        logLine(LogLevel::Warning, "level: %s has lines the editor could not run, with these %u commands: %s",
                level.c_str(), static_cast<unsigned>(g_unknownCommands.size()), names.c_str());
    g_unknownCommands.clear();
}

bool readEngineText(const std::string& path, std::string& text)
{
    if (!io::fileManager)
        return false;
    io::File file;
    if (!file.open(path, io::IFileSystem::FILEMODE_READ, static_cast<io::IFileSystem::FileAccess>(0), 0))
        return false;
    const int size = file.getSize();
    if (size < 0)
        return false;
    text.assign(static_cast<size_t>(size), '\0');
    return size == 0 || file.read(&text[0], static_cast<unsigned>(size)) == static_cast<unsigned>(size);
}

std::string trimmedLower(const std::string& line)
{
    size_t begin = 0, end = line.size();
    while (begin < end && (line[begin] == ' ' || line[begin] == '\t'))
        ++begin;
    while (end > begin && (line[end - 1] == ' ' || line[end - 1] == '\t' || line[end - 1] == '\r'))
        --end;
    std::string out = line.substr(begin, end - begin);
    for (size_t i = 0; i < out.size(); ++i)
        out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(out[i])));
    return out;
}

// The lines inside every top-level `if v_arg1 == <argument>` ... `endIf` block of a .con text, in order.
// A block with a conditional of its own inside is left out and counted in `refused`.
std::vector<std::string> blockLines(const std::string& text, const std::string& argument, int& refused)
{
    std::vector<std::string> lines, block;
    std::string compact = "ifv_arg1==" + argument;
    for (size_t i = 0; i < compact.size(); ++i)
        compact[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(compact[i])));
    int depth = 0;                  // conditionals open around the current line
    bool inside = false;            // inside a wanted block (at depth 1)
    bool nested = false;
    size_t start = 0;
    while (start <= text.size())
    {
        size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        const std::string line = text.substr(start, end - start);
        start = end + 1;
        const std::string low = trimmedLower(line);
        std::string squeezed;
        for (size_t k = 0; k < low.size(); ++k)
            if (low[k] != ' ' && low[k] != '\t')
                squeezed += low[k];
        if (low.compare(0, 3, "if ") == 0)
        {
            ++depth;
            if (depth == 1 && squeezed == compact)
            {
                inside = true;
                nested = false;
                block.clear();
                continue;
            }
            if (inside)
                nested = true;
        }
        else if (low == "endif")
        {
            if (depth == 1 && inside)
            {
                if (nested)
                    ++refused;
                else
                    lines.insert(lines.end(), block.begin(), block.end());
                inside = false;
            }
            if (depth > 0)
                --depth;
            continue;
        }
        else if (low == "else" && depth == 1 && inside)
        {
            nested = true;              // an else of the block itself: not a plain block either
        }
        if (inside && !low.empty() && low.compare(0, 3, "rem") != 0)
            block.push_back(line);
        if (end == text.size())
            break;
    }
    return lines;
}

// What running a block did: the objects it asked for and made, the templates it could not make
// (Object.create answers "NoObject"; a made object answers "id<n>"), and the other lines that answered
// with text - lines after a failed create are not counted, they had no object to act on.
struct BlockRun
{
    int                      asked;
    int                      made;
    std::vector<std::string> unknown;
    int                      complaints;
    std::string              firstComplaint;
    BlockRun() : asked(0), made(0), complaints(0) {}
};

BlockRun runEngineLines(const std::vector<std::string>& lines)
{
    BlockRun run;
    bool objectFailed = false;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        std::string answer;
        io::mainConsole->executeLine(lines[i] + "\n", answer, false, false, false, false, true);
        const std::string low = trimmedLower(lines[i]);
        const size_t first = answer.find_first_not_of(" \t\r\n");
        const std::string said = first == std::string::npos ? std::string() : answer.substr(first);
        if (low.compare(0, 14, "object.create ") == 0)
        {
            ++run.asked;
            objectFailed = said.compare(0, 2, "id") != 0;
            if (objectFailed)
                run.unknown.push_back(trimmedLower(low.substr(14)));
            else
                ++run.made;
        }
        else if (!said.empty() && !(objectFailed && low.compare(0, 7, "object.") == 0))
        {
            if (run.complaints++ == 0)
                run.firstComplaint = lines[i] + " -> " + said;
        }
    }
    return run;
}

// The objects of the editor itself, such as the one that marks where a reflection is wanted: each file of its object
// folder defines the template it is named after.
void loadEditorObjects()
{
    const std::string folder = "bf2editor/Content/Objects";
    std::vector<std::string> files;
    listFolderFiles(folder, "", files);
    for (const std::string& file : files)
    {
        const size_t name = file.find_last_of("/\\") + 1, dot = file.rfind('.');
        if (dot == std::string::npos || dot < name || trimmedLower(file.substr(dot)) != ".con"
            || world::objectTemplateManager->getTemplate(file.substr(name, dot - name)))
            continue;
        const BlockRun run = runEngineLines(std::vector<std::string>(1, "run /" + folder + "/" + file));
        if (run.complaints || !world::objectTemplateManager->getTemplate(file.substr(name, dot - name)))
            logLine(LogLevel::Warning, "level: the editor's object %s is not loaded: %s", file.c_str(), run.firstComplaint.c_str());
    }
}

// One object of an overgrowth collision script as Overgrowth.save writes it: `Object.create <template>`, then
// `Object.absoluteTransformation [..][..][..][x/y/z/1]`, whose last row is the position.
struct CollisionRecord
{
    std::string templateName;   // lower case
    float       position[3];
    bool        placed;
};

std::vector<CollisionRecord> parseCollisionScript(const std::string& text)
{
    std::vector<CollisionRecord> records;
    size_t start = 0;
    while (start < text.size())
    {
        size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        const std::string line = trimmedLower(text.substr(start, end - start));
        start = end + 1;
        if (line.compare(0, 14, "object.create ") == 0)
        {
            CollisionRecord record;
            record.templateName = trimmedLower(line.substr(14));
            record.position[0] = record.position[1] = record.position[2] = 0.0f;
            record.placed = false;
            records.push_back(record);
        }
        else if (line.compare(0, 30, "object.absolutetransformation ") == 0 && !records.empty())
        {
            const size_t row = line.rfind('[');
            CollisionRecord& record = records.back();
            record.placed = row != std::string::npos
                && std::sscanf(line.c_str() + row, "[%f/%f/%f/", &record.position[0], &record.position[1],
                               &record.position[2]) == 3;
        }
    }
    return records;
}

// Removes the objects a level's Overgrowth/OvergrowthCollision.con made: each record takes the nearest loaded
// object marked isOvergrowth with its template within 0.01 m, the document's binding tolerance. `records`
// receives the script's record count; returns the number of objects removed.
int removeOvergrowthCollisionObjects(const std::string& levelPath, int& records)
{
    records = 0;
    std::string text;
    if (!world::objectManager || !readEngineText(levelPath + "Overgrowth/OvergrowthCollision.con", text))
        return 0;
    const std::vector<CollisionRecord> script = parseCollisionScript(text);
    records = static_cast<int>(script.size());

    const std::map<unsigned int, world::IObject*>& roots = world::objectManager->getAllObjectsFromGrid();
    // The candidates by template and by the 1 m cell they stand in: a record looks only at the cells its 0.01 m reach
    // touches, not at every object of its template.
    std::vector<world::IObject*> candidates;
    typedef std::tuple<std::string, int, int, int> Cell;
    const auto cellOf = [](float value) { return static_cast<int>(std::floor(value)); };
    std::map<Cell, std::vector<size_t> > byCell;
    for (std::map<unsigned int, world::IObject*>::const_iterator it = roots.begin(); it != roots.end(); ++it)
    {
        world::IObject* const object = it->second;
        if (!object || !object->getTemplate() || !object->getIsOvergrowth())
            continue;
        const Mat4& m = object->getAbsoluteTransformation();
        byCell[Cell(trimmedLower(object->getTemplate()->getName()), cellOf(m.m[12]), cellOf(m.m[13]), cellOf(m.m[14]))]
            .push_back(candidates.size());
        candidates.push_back(object);
    }

    // Collected first: removal changes the map the candidates came from.
    std::vector<bool> taken(candidates.size(), false);
    std::vector<world::IObject*> doomed;
    for (size_t r = 0; r < script.size(); ++r)
    {
        if (!script[r].placed)
            continue;
        const float* const p = script[r].position;
        std::vector<size_t> group;
        for (int x = cellOf(p[0] - 0.01f); x <= cellOf(p[0] + 0.01f); ++x)
            for (int y = cellOf(p[1] - 0.01f); y <= cellOf(p[1] + 0.01f); ++y)
                for (int z = cellOf(p[2] - 0.01f); z <= cellOf(p[2] + 0.01f); ++z)
                {
                    const std::map<Cell, std::vector<size_t> >::const_iterator cell =
                        byCell.find(Cell(script[r].templateName, x, y, z));
                    if (cell != byCell.end())
                        group.insert(group.end(), cell->second.begin(), cell->second.end());
                }
        // In the order the objects were found, so a tie goes to the same object as before.
        std::sort(group.begin(), group.end());
        size_t best = candidates.size();
        float bestDistance = 0.01f * 0.01f;
        for (size_t c = 0; c < group.size(); ++c)
        {
            const size_t index = group[c];
            if (taken[index])
                continue;
            const Mat4& m = candidates[index]->getAbsoluteTransformation();
            const float dx = m.m[12] - script[r].position[0];
            const float dy = m.m[13] - script[r].position[1];
            const float dz = m.m[14] - script[r].position[2];
            const float distance = dx * dx + dy * dy + dz * dz;
            if (distance <= bestDistance)
            {
                bestDistance = distance;
                best = index;
            }
        }
        if (best < candidates.size())
        {
            taken[best] = true;
            doomed.push_back(candidates[best]);
        }
    }
    // The engine's own removal, as the editor's delete does it: forceDestroy, then the destroy list drained.
    for (size_t i = 0; i < doomed.size(); ++i)
        doomed[i]->forceDestroy();
    if (!doomed.empty())
        world::objectManager->destroyObjects();
    return static_cast<int>(doomed.size());
}
}

EditorLevel::EditorLevel()
    : m_game(0)
    , m_loadsObjects(true)
    , m_open(false)
    , m_maxPlayers(0)
    , m_layerSize(0)
{
}

// Leaving the editor does not close the level: while the renderer is up the editor exits the way
// BF2.exe does (EditorApp::run), which never unloads a level either, and GameLogic::unload's client
// path has not run live yet (RW-240). Closing is explicit (close()).
EditorLevel::~EditorLevel()
{
}

// The editor's IGame, published as the game's own are (BF2Engine::startGame: registerSingleton
// {"Game", &game, IID_IGame, cid, 2}); flags 4 because the object exists already and stays the
// editor's (Core/ClassManager.h). Then the game logic: a ClientGameLogic (shared code casts
// `gameLogic` to GameLogic, so it must be a real one) and its init(), which marks the template
// manager initialised so a level's templates are the ones unload() removes.
bool EditorLevel::updateObjects(const std::string& checkFile)
{
    m_loadsObjects = false;
    if (!ensureGameObjects())
        return false;
    if (!checkFile.empty())
        return loadEachObjectAlone(checkFile);
    return updateObjectList();
}

bool EditorLevel::ensureGameObjects()
{
    if (!m_game)
    {
        if (game)
        {
            logLine(LogLevel::Error, "level: the engine already has a game object; the editor will not replace it");
            return false;
        }
        m_game = new EditorGame();
        game = m_game;
        SingletonRegInfo info = { std::string("Game"), reinterpret_cast<IBase**>(&game), IID_IGame, 0, 4 };
        classManager->registerSingleton(info);
        game->init();
    }
    if (!gameLogic)
        return replaceGameLogic();
    return true;
}

bool EditorLevel::replaceGameLogic()
{
    // setGameLogic releases the previous one first (Core/ModuleRegistry.cpp).
    if (!setGameLogic(CID_ClientGameLogic) || !gameLogic)
    {
        logLine(LogLevel::Error, "level: no ClientGameLogic could be created");
        return false;
    }
    if (m_loadsObjects && !objectsOnDemand())
        loadModObjects();
    gameLogic->init();
    if (m_loadsObjects && objectsOnDemand())
        findModObjects();
    return true;
}

// The level's game mode folders that hold a gameplay layer the engine can load, in alphabetical order.
static std::set<std::string> gameModesOf(const std::string& levelPath)
{
    static const char* const kLayers[] = { "/16/gameplayobjects.con", "/32/gameplayobjects.con", "/64/gameplayobjects.con",
                                           "/128/gameplayobjects.con" };
    std::list<io::FileInfo> files;
    io::fileManager->findFiles(levelPath + "GameModes/", true, files);
    std::set<std::string> modes;
    for (std::list<io::FileInfo>::const_iterator f = files.begin(); f != files.end(); ++f)
    {
        std::string file = f->name;
        for (size_t i = 0; i < file.size(); ++i)
            file[i] = file[i] == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(file[i])));
        for (size_t i = 0; i < sizeof(kLayers) / sizeof(kLayers[0]); ++i)
        {
            const std::string layer = kLayers[i];
            if (file.size() <= layer.size() || file.compare(file.size() - layer.size(), layer.size(), layer) != 0)
                continue;
            file.erase(file.size() - layer.size());
            modes.insert(file.substr(file.rfind('/') + 1));
            break;
        }
    }
    return modes;
}

// Whether an editor file holds an object on a layer other than the Default: its save made game mode files. A layer
// saved without an object makes none.
static bool hasLayerObjects(const std::string& editorFile)
{
    const std::string file = io::fileManager->fileExistsEx(editorFile, true);
    std::string text, error;
    GameplaySet set;
    if (file.empty() || !ObjectLibrary::readTextFile(file, text, error) || !set.parse(text, error))
        return false;
    for (size_t i = 0; i < set.objects().size(); ++i)
        if (set.objects()[i].layer != 1)
            return true;
    return false;
}

bool EditorLevel::open(const std::string& name, const std::string& askedGameMode, int maxPlayers)
{
    if (m_open)
        close();
    if (name.empty() || name.find_first_of("/\\:.") != std::string::npos)
    {
        logLine(LogLevel::Error, "level: '%s' is not a level folder name", name.c_str());
        return false;
    }
    const std::string levelDirectory = settings->stringGet("GSLevelDirectory", "Levels/");
    const std::string path = levelDirectory + name + "/";
    if (!io::fileManager->fileExists(path + "Init.con"))
    {
        logLine(LogLevel::Error, "level: %sInit.con not found in the mod", path.c_str());
        return false;
    }
    // A level without the asked mode (gungame and insurgency maps have no conquest) opens on one it has.
    const std::set<std::string> modes = gameModesOf(path);
    std::string gameMode = askedGameMode;
    for (size_t i = 0; i < gameMode.size(); ++i)
        gameMode[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(gameMode[i])));
    if (!modes.empty() && !modes.count(gameMode))
    {
        std::string others;
        for (std::set<std::string>::const_iterator m = modes.begin(); m != modes.end(); ++m)
            others += (others.empty() ? "" : ", ") + *m;
        gameMode = *modes.begin();
        logLine(LogLevel::Warning, "level: %s has no %s layer, so it opens on %s (it has %s; +gameMode picks one)",
                name.c_str(), askedGameMode.c_str(), gameMode.c_str(), others.c_str());
    }
    else
        gameMode = askedGameMode;
    // GameLogic::load probes GameModes/<mode>/{16,32,64,128}/GamePlayObjects.con and treats "none" as
    // fatal (a severity-6 Debug: exit). The editor asks the same question first and gives such a level an empty one.
    static const int kSizes[] = { 16, 32, 64, 128 };
    std::string layers;
    for (size_t i = 0; i < sizeof(kSizes) / sizeof(kSizes[0]); ++i)
    {
        char size[8];
        std::snprintf(size, sizeof(size), "%d", kSizes[i]);
        if (io::fileManager->fileExists(path + "GameModes/" + gameMode + "/" + size + "/GamePlayObjects.con"))
            layers += (layers.empty() ? "" : ", ") + std::string(size);
    }
    if (!ensureGameObjects())
        return false;
    m_layersLost.clear();
    if (layers.empty())
    {
        // Before the empty layer is searched: its own file would be found here.
        std::list<io::FileInfo> files;
        io::fileManager->findFiles(path + "GameModes/", true, files);
        const bool hadLayers = !files.empty() || hasLayerObjects(path + "Editor/GamePlayObjects.con");
        std::string error;
        if (!searchEmptyLayer(path, gameMode, error))
        {
            logLine(LogLevel::Error, "level: %s has no gameplay layer, and an empty one to open it on: %s", name.c_str(),
                    error.c_str());
            return false;
        }
        if (hadLayers)
            m_layersLost = name + " had gameplay layers, but none of its game mode files (GameModes/<mode>/<size>/GamePlayObjects.con) "
                                  "was found. Look for a missing or renamed folder before you add a layer: a save would write new "
                                  "files beside the old ones.";
        logLine(LogLevel::Warning, "level: %s", m_layersLost.empty()
                ? (name + " has no gameplay layer yet: the game cannot start it before one is added").c_str() : m_layersLost.c_str());
    }
    else
        logLine(LogLevel::Info, "level: %s layers for %s: %s", gameMode.c_str(), name.c_str(), layers.c_str());

    // What both posters establish before GameLogic::load: the settings RendDX9 and the level code
    // read (GSLoadLevel: terrain water, static-mesh lightmaps; GSGameMode / GSMaxNrOfPlayers), and
    // the map info GameLogic::load reads back through the game object (the gameplay-object layer
    // GameModes/<mode>/<size>/). GSUseObjectCache off: no 64-per-kit object warm-up in an editor.
    settings->stringSet("GSLoadLevel", name);
    settings->stringSet("GSGameMode", gameMode);
    settings->intSet("GSMaxNrOfPlayers", maxPlayers);
    settings->boolSet("GSUseObjectCache", false);
    // The renderer drops the geometry of every template the level does not use, and an object of such a type placed
    // later would not be drawn.
    settings->boolSet("GSKeepTemplates", true);
    m_game->setLevel(levelDirectory, name, gameMode, maxPlayers);

    logLine(LogLevel::Info, "level: opening %s (%s, %d players)", path.c_str(), gameMode.c_str(), maxPlayers);
    LARGE_INTEGER frequency, start, end;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
    io::editorFileCounts = io::EditorFileCounts();

    searchLevelFolder(path);
    io::editorUnknownCommand = &noteUnknownCommand;
    io::editorArgumentFor = &argumentFor;
    eventManager->postEvent(ECCore, kPreLoad, const_cast<char*>(name.c_str()), 0.0f);
    if (!gameLogic->load(path))
    {
        // GameServer::loadPath's failure arm: unload what came in, end the load stats. A load that
        // aborted (ECCore 14) leaves the GameLogic refusing every later load, so it is replaced.
        logLine(LogLevel::Error, "level: GameLogic::load refused %s", path.c_str());
        reportUnknownCommands(name);
        undoLevelChanges();
        gameLogic->unload();
        forgetLevelFolder();
        loadStat->unregisterLoadCallback();
        loadStat->resetLoadStats();
        replaceGameLogic();
        return false;
    }
    // The retail editor loads a level through Init.con's editor branch, which runs Overgrowth.con and then
    // `Overgrowth.editorEnable 1`, and never OvergrowthCollision.con. In editor mode the renderer's resource
    // pre-load leaves the static isOvergrowth objects (Karkand's palms) to draw as themselves and the
    // overgrowth generates its plants from its maps. This load ran the game branch, so editor mode is set
    // before the post-load event initialises the overgrowth, and the objects the collision script made
    // are removed: the generated plants stand where they stood.
    const BlockRun editorMode = runEngineLines(std::vector<std::string>(1, "Overgrowth.editorEnable 1"));
    // A level without overgrowth gets an empty one, as the retail editor does it, so that the first can be made.
    if (runConsoleLine("Overgrowth.path").output.empty() && !io::fileManager->fileExists(path + "Overgrowth/Overgrowth.con"))
        runEngineLines({ "Overgrowth.path Levels\\" + name + "\\Overgrowth\\", "Overgrowth.preLoad" });
    loadGameplayObjects(path);
    eventManager->postEvent(ECCore, kPostLoad, static_cast<void*>(0), 0.0f);
    eventManager->postEvent(ECCore, kResourcesLoaded, static_cast<void*>(0), 0.0f);
    int collisionRecords = 0;
    const int collisionRemoved = removeOvergrowthCollisionObjects(path, collisionRecords);
    if (editorMode.complaints)
        logLine(LogLevel::Warning, "level: %s", editorMode.firstComplaint.c_str());
    else if (collisionRecords)
        logLine(LogLevel::Info, "level: overgrowth in editor mode, as the retail editor loads it; %d of %d "
                "OvergrowthCollision.con objects removed (the retail editor never runs that script)",
                collisionRemoved, collisionRecords);

    QueryPerformanceCounter(&end);
    m_open = true;
    m_name = name;
    m_gameMode = gameMode;
    m_maxPlayers = maxPlayers;
    m_layerSize = m_game->getCurrentMapSize();
    logLine(LogLevel::Info, "level: %s open (%.1f s; files: %u unpacked, %u from archives), %s layer %d, %u MB of memory left",
            name.c_str(), static_cast<double>(end.QuadPart - start.QuadPart) / frequency.QuadPart,
            io::editorFileCounts.unpacked, io::editorFileCounts.archived, gameMode.c_str(), m_layerSize, memoryLeft());
    reportUnknownCommands(name);
    loadMissedObjects();
    return true;
}

bool EditorLevel::groundHeight(float x, float z, float& height) const
{
    if (!m_open || !classManager)
        return false;
    world::IHeightmapCluster* const cluster =
        static_cast<world::IHeightmapCluster*>(classManager->getSingleton("HeightmapCluster"));
    world::IHeightmap* const heightmap = cluster ? cluster->getPrimaryHeightmap() : 0;
    if (!heightmap)
        return false;
    // Heightmap::getHeightFromGrid indexes the height data with no bounds check (as shipped), and the
    // sample reads the cell under (x, z) and its +1 neighbours (getWorldScaledHeightInWorldCoords ->
    // getHeightInLocalCoords, Physics/Heightmap.cpp). A point off the map is refused here: a pick ray
    // marching past the edge read outside the grid and faulted.
    int sizeX = 0, sizeZ = 0, posX = 0, posZ = 0;
    heightmap->getSize(sizeX, sizeZ);
    heightmap->getPos(posX, posZ);
    const Vec3& scale = heightmap->getScale();
    if (sizeX < 2 || sizeZ < 2 || scale.x <= 0.0f || scale.z <= 0.0f)
        return false;
    const float gridX = (x - static_cast<float>(posX)) / scale.x;
    const float gridZ = (z - static_cast<float>(posZ)) / scale.z;
    const float halfX = static_cast<float>(sizeX / 2);
    const float halfZ = static_cast<float>(sizeZ / 2);
    if (!(gridX >= -halfX && gridX < static_cast<float>(sizeX - 1) - halfX
          && gridZ >= -halfZ && gridZ < static_cast<float>(sizeZ - 1) - halfZ))
        return false;
    height = heightmap->getWorldScaledHeightInWorldCoords(x, z);
    return true;
}

bool EditorLevel::worldBounds(float bounds[4]) const
{
    if (!m_open || !classManager)
        return false;
    world::IHeightmapCluster* const cluster =
        static_cast<world::IHeightmapCluster*>(classManager->getSingleton("HeightmapCluster"));
    world::IHeightmap* const heightmap = cluster ? cluster->getPrimaryHeightmap() : 0;
    if (!heightmap)
        return false;
    // The same grid groundHeight samples: columns -size/2 .. size-1-size/2 about the heightmap's position.
    int sizeX = 0, sizeZ = 0, posX = 0, posZ = 0;
    heightmap->getSize(sizeX, sizeZ);
    heightmap->getPos(posX, posZ);
    const Vec3& scale = heightmap->getScale();
    if (sizeX < 2 || sizeZ < 2 || scale.x <= 0.0f || scale.z <= 0.0f)
        return false;
    bounds[0] = static_cast<float>(posX) - static_cast<float>(sizeX / 2) * scale.x;
    bounds[1] = static_cast<float>(posZ) - static_cast<float>(sizeZ / 2) * scale.z;
    bounds[2] = static_cast<float>(posX) + static_cast<float>(sizeX - 1 - sizeX / 2) * scale.x;
    bounds[3] = static_cast<float>(posZ) + static_cast<float>(sizeZ - 1 - sizeZ / 2) * scale.z;
    return true;
}

bool EditorLevel::loadEditorContent(int& made)
{
    made = 0;
    if (!m_open || !io::mainConsole || !world::objectManager)
        return false;
    const size_t before = world::objectManager->getAllObjectsFromGrid().size();
    const std::string levelPath = settings->stringGet("GSLevelDirectory", "Levels/") + m_name + "/";
    char layer[128];
    std::snprintf(layer, sizeof(layer), "GameModes/%s/%d/GamePlayObjects.con", m_gameMode.c_str(), m_layerSize);
    struct Source { std::string file; const char* argument; } sources[] = {
        { levelPath + layer, "host" },
        { levelPath + "AmbientObjects.con", "BF2Editor" },
        { levelPath + "StaticObjects.con", "BF2Editor" },
    };
    loadEditorObjects();
    for (size_t i = 0; i < sizeof(sources) / sizeof(sources[0]); ++i)
    {
        std::string text;
        if (!readEngineText(sources[i].file, text))
        {
            logLine(LogLevel::Warning, "level: %s could not be read; its editor-only objects are not shown",
                    sources[i].file.c_str());
            continue;
        }
        int refused = 0;
        std::vector<std::string> lines = blockLines(text, sources[i].argument, refused);
        // StaticObjects.con also has a block of load lines: the mod's objects are loaded already.
        if (i == 2)
            lines.erase(std::remove_if(lines.begin(), lines.end(), [](const std::string& line) {
                return trimmedLower(line).compare(0, 7, "object.") != 0;
            }), lines.end());
        if (lines.empty())
            continue;
        const BlockRun run = runEngineLines(lines);
        logLine(LogLevel::Info, "level: %s: its `if v_arg1 == %s` blocks made %d of %d objects for the editor%s",
                sources[i].file.c_str(), sources[i].argument, run.made, run.asked,
                refused ? " (a block with conditionals inside was left out)" : "");
        // A Sound template makes no world object in this engine: SoundObjectTemplate::createObject marks
        // the template used and returns none, as the 1.50 game does (Sound/SoundObjectTemplate.cpp). The
        // editor-only Object.create lines of the ambient sounds meant something only to the retail
        // editor's own engine, so those sounds need markers of the editor's own.
        if (!run.unknown.empty())
            logLine(LogLevel::Info, "level: %u of those make no world object in this engine (%s%s: a Sound template "
                    "creates none); their records are kept as written", static_cast<unsigned>(run.unknown.size()),
                    run.unknown[0].c_str(), run.unknown.size() > 1 ? ", ..." : "");
        if (run.complaints)
            logLine(LogLevel::Warning, "level: %d other lines answered, the first: %s", run.complaints,
                    run.firstComplaint.c_str());
    }
    // The triggerable objects: a file without blocks, which the engine loads on a server only. A line
    // whose command the engine does not have is left out.
    std::string text, line;
    readEngineText(levelPath + "Triggerables.con", text);
    std::istringstream file(text);
    std::vector<std::string> lines;
    std::set<std::string> known;
    for (ConsoleObject* const row : mainConsoleObjects->getConsoleObjects())
        known.insert(trimmedLower(std::string(row->getObjectName()) + "." + row->getFunctionName()));
    while (std::getline(file, line))
    {
        // As written: the game finds a switch's moving parts by the exact spelling of their names.
        const std::string low = trimmedLower(line);
        if (known.count(low.substr(0, low.find(' '))))
            lines.push_back(line.substr(line.find_first_not_of(" \t"), low.size()));
    }
    if (!lines.empty())
    {
        const BlockRun run = runEngineLines(lines);
        logLine(run.complaints ? LogLevel::Warning : LogLevel::Info, "level: Triggerables.con: %d triggerable objects%s%s", run.asked,
                run.complaints ? "; the first line that answered: " : "", run.firstComplaint.c_str());
    }
    made = static_cast<int>(world::objectManager->getAllObjectsFromGrid().size()) - static_cast<int>(before);
    return true;
}

int EditorLevel::runObjectLines(const std::vector<std::string>& lines, std::string& firstComplaint)
{
    firstComplaint.clear();
    if (!m_open || !io::mainConsole)
        return 0;
    const BlockRun run = runEngineLines(lines);
    firstComplaint = run.firstComplaint;
    return run.made;
}

std::vector<unsigned> EditorLevel::placeObjects(const std::string& script, size_t& wanted)
{
    wanted = 0;
    std::vector<unsigned> made;
    if (!m_open || !io::mainConsole || !world::objectManager)
        return made;
    std::vector<std::string> lines;
    for (size_t start = 0; start < script.size();)
    {
        const size_t end = std::min(script.find('\n', start), script.size());
        const std::string line = trimmedLower(script.substr(start, end - start));
        if (!line.empty() && line.compare(0, 3, "rem") != 0)
            lines.push_back(line);
        wanted += line.compare(0, 14, "object.create ") == 0;
        start = end + 1;
    }
    world::IObject* const active = world::objectManager->getActiveObject();
    const std::map<unsigned int, world::IObject*> before = world::objectManager->getAllObjectsFromGrid();
    runEngineLines(lines);
    const std::map<unsigned int, world::IObject*>& now = world::objectManager->getAllObjectsFromGrid();
    for (std::map<unsigned int, world::IObject*>::const_iterator it = now.begin(); it != now.end(); ++it)
        if (!before.count(it->first))
            made.push_back(it->first);
    world::objectManager->setActiveObject(active);
    return made;
}

std::string EditorLevel::overgrowthCollision() const
{
    std::string text;
    if (m_open)
        readEngineText("Levels/" + m_name + "/Overgrowth/OvergrowthCollision.con", text);
    return text;
}

void EditorLevel::removeObjects(const std::vector<unsigned>& ids)
{
    if (ids.empty() || !world::objectManager)
        return;
    const std::map<unsigned int, world::IObject*>& objects = world::objectManager->getAllObjectsFromGrid();
    std::vector<world::IObject*> doomed;
    for (size_t i = 0; i < ids.size(); ++i)
    {
        const std::map<unsigned int, world::IObject*>::const_iterator it = objects.find(ids[i]);
        if (it != objects.end() && it->second)
            doomed.push_back(it->second);
    }
    for (size_t i = 0; i < doomed.size(); ++i)
        doomed[i]->forceDestroy();
    world::objectManager->destroyObjects();
}

void EditorLevel::holdUntilClosed(IBase* object)
{
    object->addRef();
    m_held.push_back(object);
}

void EditorLevel::close()
{
    if (!m_open)
        return;
    logLine(LogLevel::Info, "level: closing %s", m_name.c_str());
    undoLevelChanges();
    if (gameLogic)
        gameLogic->unload();                    // posts CEUnloadLevel, unmounts the level archives
    for (size_t i = 0; i < m_held.size(); ++i)
        m_held[i]->release();
    m_held.clear();
    const ConsoleLineResult released = runConsoleLine("GeometryTemplate.releaseUnused");
    if (released.failed || !released.output.empty())
        logLine(LogLevel::Error, "level: its meshes and textures stay loaded: %s", released.output.c_str());
    forgetLevelFolder();
    m_open = false;
    m_name.clear();
    m_layerSize = 0;
}

void EditorLevel::release()
{
    close();
    if (m_game)
    {
        classManager->unregisterSingleton("Game");
        if (game == m_game)
            game = 0;
        delete m_game;
        m_game = 0;
    }
    // The ClientGameLogic stays with the engine: BF2Engine's own teardown releases `gameLogic`
    // (shutdownGame), and the editor leaves the process the way BF2.exe does while the renderer is up.
}

} // namespace bf2editor
