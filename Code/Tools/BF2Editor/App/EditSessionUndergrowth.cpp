// Code/Tools/BF2Editor/App/EditSessionUndergrowth.cpp

// EditSession's undergrowth. 1.50 ships no undergrowth editing: the
// five editor hooks of RendDX9's UndergrowthSystem are empty bodies, and the 2006 editor replaced the whole
// system with an editable one (UndergrowthSystemEditable). The editor keeps the level's density map itself
// (Framework/UndergrowthMap) and paints it as the 2006 editable's paint hook did - a disc of one material
// id, or 0 - one undoable edit per stroke, and writes Undergrowth.raw whole with the level. The renderer
// loads the edited files again after each edit, from a staging folder, so what is painted grows at once.
// Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/EditSession.h"

#include "App/LevelDocument.h"
#include "Framework/EditorConsole.h"
#include "Framework/EditorLog.h"
#include "Framework/ObjectLibrary.h"
#include "Framework/SourceControl.h"
#include "App/StagingFolder.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace bf2editor
{

namespace
{

// The meshes (.obj) and textures (.dds) of the plants, as the retail editor kept them.
const char kSourceFolder[] = "bf2editor/Content/Terrain/Undergrowth/";
const char kPageFile[] = "UndergrowthAtlas0.dds";
// The renderer counts the materials 0 to 15 of a cell, and 0 is no undergrowth.
const int kLastUndergrowthMaterial = 15;

// A file of the level that is there; false with "" in `error` when the level has none.
bool readLevelFile(const std::string& path, std::string& bytes, std::string& error)
{
    error.clear();
    return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES && ObjectLibrary::readTextFile(path, bytes, error);
}

UndergrowthData::FindTexture texturesOf(const UndergrowthAtlas& atlas)
{
    return [&atlas](const std::string& texture, UndergrowthData::AtlasRect& rect) {
        const AtlasEntry* const entry = atlas.find(texture);
        if (!entry)
            return false;
        rect.u = entry->rect[0];
        rect.v = entry->rect[1];
        rect.width = entry->rect[2];
        rect.height = entry->rect[3];
        return true;
    };
}

bool readSource(const std::string& file, std::string& bytes)
{
    std::string error;
    return readLevelFile(kSourceFolder + file, bytes, error);
}

} // namespace

bool EditSession::loadUndergrowth(std::string& error)
{
    if (m_undergrowthTried)
    {
        if (!m_undergrowthLoaded)
            error = "the level's undergrowth could not be read (see the log)";
        return m_undergrowthLoaded;
    }
    m_undergrowthTried = true;
    if (!m_document || !m_document->isOpen())
    {
        error = "no level document";
        return false;
    }
    const std::string folder = m_document->levelDirectory();
    std::string raw, config;
    if (!readLevelFile(folder + "Undergrowth.raw", raw, error) && error.empty())
    {
        // A level without undergrowth: a map with none anywhere, one byte for each point (two bytes) of the heightmap.
        WIN32_FILE_ATTRIBUTE_DATA heights;
        if (onlyInArchive("Undergrowth.raw"))
            error = "Undergrowth.raw is in an archive, not in the level's folder: it is not edited";
        else if (GetFileAttributesExA((folder + "HeightmapPrimary.raw").c_str(), GetFileExInfoStandard, &heights))
            raw.assign(heights.nFileSizeLow / 2, '\0');
        else
            error = "the level has neither Undergrowth.raw nor HeightmapPrimary.raw";
        m_undergrowthNew = error.empty();
    }
    if (!error.empty() || !m_undergrowth.load(raw, error))
    {
        logLine(LogLevel::Warning, "undergrowth: %s", error.c_str());
        return false;
    }
    // A level can have none of the other files yet. One that is broken, or missing beside the others, must not be taken
    // for an empty one: the next save would write the rest without what it held.
    std::string& fault = m_undergrowthConfigFault;
    const bool hasConfig = readLevelFile(folder + "Undergrowth.cfg", config, fault);
    if (!hasConfig)
        m_undergrowthConfig.setDefaults();
    else if (!m_undergrowthConfig.parse(config, fault))
        fault = "Undergrowth.cfg: " + fault;
    std::string data, why;
    const bool hasData = readLevelFile(folder + "Undergrowth.dat", data, why);
    if (hasData && !m_undergrowthLevelData.parse(data, why))
        why = "Undergrowth.dat: " + why;
    if (!why.empty())
        logLine(LogLevel::Warning, "undergrowth: %s", why.c_str());
    if (fault.empty() && !hasConfig && hasData)
        fault = "the level has an Undergrowth.dat but no Undergrowth.cfg";
    else if (fault.empty() && !m_undergrowthLevelData.notIn(m_undergrowthConfig).empty())
        fault = "Undergrowth.cfg does not have " + m_undergrowthLevelData.notIn(m_undergrowthConfig) + ", which Undergrowth.dat has";
    if (!fault.empty())
        logLine(LogLevel::Warning, "undergrowth: the plants cannot be edited: %s", fault.c_str());

    std::string index, page;
    if (readLevelFile(folder + "UndergrowthAtlas.tai", index, why) && readLevelFile(folder + kPageFile, page, why))
        m_undergrowthLevelAtlas.parse(index, page, why);
    if (!why.empty())
        logLine(LogLevel::Warning, "undergrowth: the level's atlas: %s", why.c_str());
    m_undergrowthData = m_undergrowthLevelData;
    m_undergrowthSaved = raw;
    m_undergrowthConfigSaved = m_undergrowthConfig.render();
    m_undergrowthLoaded = true;
    char text[160];
    std::snprintf(text, sizeof(text), "%s %dx%d, %u materials in Undergrowth.cfg",
                  m_undergrowthNew ? "none yet, a map of" : "Undergrowth.raw", m_undergrowth.size(), m_undergrowth.size(),
                  static_cast<unsigned>(m_undergrowthConfig.materials.size()));
    logLine(LogLevel::Info, "undergrowth: %s", text);
    return true;
}

// For the edits of Undergrowth.cfg; painting needs the map alone.
bool EditSession::loadEditableUndergrowth(std::string& error)
{
    if (!loadUndergrowth(error))
        return false;
    if (m_undergrowthConfigFault.empty())
        return true;
    error = "the plants cannot be edited: " + m_undergrowthConfigFault;
    return false;
}

// Makes the atlas and every shape again for what Undergrowth.cfg says. False with `error`, and nothing changed, when the
// textures do not fit on the page or, with `refuseMissing`, when a plant now needs a file that was not missing before.
bool EditSession::remakeUndergrowth(bool refuseMissing, std::string& error)
{
    UndergrowthAtlas atlas = m_undergrowthAtlas;
    std::vector<std::string> textures = UndergrowthData::texturesOf(m_undergrowthConfig);
    if (textures.empty())
        textures.push_back("default");          // the page of undergrowth without a type
    // A missing texture can have been added to the folder since.
    const bool pack = !m_undergrowthMade || textures != m_undergrowthTextures || !m_undergrowthMissing.empty();
    if (pack)
    {
        const UndergrowthAtlas::ReadTexture fromFile = [](const std::string& name, std::string& dds) {
            return readSource(name + ".dds", dds);
        };
        const UndergrowthAtlas::ReadTexture fromLevel = [this](const std::string& name, std::string& dds) {
            return m_undergrowthLevelAtlas.cut(name, dds);
        };
        if (!atlas.make(textures, { fromFile, fromLevel }, error))
            return false;
    }
    UndergrowthData data;
    std::vector<std::string> missing, bare;
    data.make(m_undergrowthConfig, m_undergrowthLevelData, texturesOf(m_undergrowthLevelAtlas), texturesOf(atlas),
              [](const std::string& mesh, std::string& text) { return readSource(mesh + ".obj", text); }, missing,
              bare);
    for (size_t i = 0; refuseMissing && i < missing.size(); ++i)
        if (std::find(m_undergrowthMissing.begin(), m_undergrowthMissing.end(), missing[i]) == m_undergrowthMissing.end())
        {
            error = missing[i] + ", which is neither in " + kSourceFolder + " nor in the level";
            return false;
        }
    m_undergrowthData = data;
    m_undergrowthMissing = missing;
    m_undergrowthBare = bare;
    m_undergrowthMade = true;
    if (pack)
    {
        m_undergrowthAtlas = atlas;
        m_undergrowthTextures = textures;
        ++m_undergrowthAtlasEdits;
    }
    return true;
}

void EditSession::logUndergrowthNotShown(const std::string& reason)
{
    if (m_undergrowthFailureLogged)
        return;
    logLine(LogLevel::Warning, "undergrowth: not shown as edited: %s", reason.c_str());
    m_undergrowthFailureLogged = m_undergrowthStroke;
}

// The renderer's undergrowth loaded again from the maps and settings as they are edited. The level's own files stay as
// they are until it is saved.
void EditSession::growUndergrowth()
{
    const unsigned long start = GetTickCount();
    m_undergrowthGrownAt = start;       // a stroke waits before it tries again, also when it fails
    std::string levelDirectory, levelPath, error;
    if (!lightingLevel(levelDirectory, levelPath, error)
        || (m_undergrowthStaging.empty() && !makeStagingFolder("undergrowth", m_undergrowthStaging, error)))
    {
        logUndergrowthNotShown(error);
        return;
    }
    if (!m_undergrowthData.loaded())
    {
        logUndergrowthNotShown("the level has no readable Undergrowth.dat");
        return;
    }
    const std::string staged = m_undergrowthStaging + "/" + levelPath + "/";
    // A page under a new name each time it is packed: the renderer keeps a texture it has read by its name.
    const std::string pageFile = "UndergrowthAtlas0_" + std::to_string(m_undergrowthAtlasEdits) + ".dds";
    if (m_undergrowthAtlasEdits
        && (!ObjectLibrary::writeTextFile(staged + "UndergrowthAtlas.tai", m_undergrowthAtlas.index(levelPath, pageFile), error)
            || !ObjectLibrary::writeTextFile(staged + pageFile, m_undergrowthAtlas.page(), error)))
    {
        logUndergrowthNotShown(error);
        return;
    }
    if (!ObjectLibrary::writeTextFile(staged + "Undergrowth.raw", m_undergrowth.bytes(), error)
        || !ObjectLibrary::writeTextFile(staged + "Undergrowth.cfg", m_undergrowthConfig.render(), error)
        || !ObjectLibrary::writeTextFile(staged + "Undergrowth.dat", m_undergrowthData.render(), error))
    {
        logUndergrowthNotShown(error);
        return;
    }
    const StagingRedirect redirect(m_undergrowthStaging);
    // The simple shader has the ground colour in its vertices, read as DXT1, which the editable terrain does not use.
    runConsoleLine("undergrowth.simpleShaderEnable 0");
    const ConsoleLineResult loaded = runConsoleLine("undergrowth.load " + levelPath + "/");
    if (loaded.failed)
        logUndergrowthNotShown("undergrowth.load: " + loaded.output);
    m_undergrowthGrownAt = GetTickCount();
    m_undergrowthGrowTime = m_undergrowthGrownAt - start;
}

const UndergrowthMap* EditSession::undergrowthMap()
{
    std::string ignored;
    return loadUndergrowth(ignored) ? &m_undergrowth : 0;
}

const UndergrowthConfig* EditSession::undergrowthConfig()
{
    std::string ignored;
    return loadUndergrowth(ignored) ? &m_undergrowthConfig : 0;
}

bool EditSession::undergrowthChanged() const
{
    return m_undergrowthLoaded && (m_undergrowth.bytes() != m_undergrowthSaved || undergrowthConfigChanged());
}

bool EditSession::undergrowthConfigChanged() const
{
    return m_undergrowthLoaded && m_undergrowthConfig.render() != m_undergrowthConfigSaved;
}

bool EditSession::recordUndergrowthConfig(const std::string& before, const std::string& label, std::string& result)
{
    const std::string after = m_undergrowthConfig.render();
    if (after == before)
    {
        result = "Undergrowth.cfg has that already";
        return true;
    }
    std::string error, ignored;
    // What the level lacked before its first edit does not refuse the edit.
    if (!m_undergrowthMade)
    {
        m_undergrowthConfig.parse(before, ignored);
        const bool made = remakeUndergrowth(false, error);
        m_undergrowthConfig.parse(after, ignored);
        if (!made)
            logLine(LogLevel::Warning, "undergrowth: %s", error.c_str());
        for (size_t i = 0; i < m_undergrowthMissing.size(); ++i)
            logLine(LogLevel::Warning, "undergrowth: %s, which is missing", m_undergrowthMissing[i].c_str());
        for (size_t i = 0; i < m_undergrowthBare.size(); ++i)
            logLine(LogLevel::Warning, "undergrowth: %s, which is missing; the plant had no shape before either",
                    m_undergrowthBare[i].c_str());
    }
    if (!remakeUndergrowth(true, error))
    {
        m_undergrowthConfig.parse(before, ignored);
        result = error;
        return false;
    }
    const int id = m_nextUndergrowthChange++;
    m_undergrowthConfigEdits[id] = std::make_pair(before, after);
    HistoryEntry entry;
    entry.label = label;
    char line[80];
    std::snprintf(line, sizeof(line), "EditorUndergrowth.applyConfig %d after\n", id);
    entry.doScript = line;
    std::snprintf(line, sizeof(line), "EditorUndergrowth.applyConfig %d before\n", id);
    entry.undoScript = line;
    m_history.record(entry);
    logLine(LogLevel::Info, "edit: %s", label.c_str());
    result = label;
    growUndergrowth();
    return true;
}

bool EditSession::setUndergrowthSetting(const std::string& key, float value, std::string& result)
{
    if (!loadEditableUndergrowth(result))
        return false;
    const std::string before = m_undergrowthConfig.render();
    for (size_t i = 0; i < m_undergrowthConfig.settings.size(); ++i)
    {
        if (_stricmp(m_undergrowthConfig.settings[i].first.c_str(), key.c_str()) != 0)
            continue;
        if (_stricmp(key.c_str(), "PatchSubdivide") == 0 && (value < 0.0f || value != std::floor(value)))
        {
            result = "PatchSubdivide is a whole number, 0 or more";
            return false;
        }
        m_undergrowthConfig.settings[i].second = value;
        char label[128];
        std::snprintf(label, sizeof(label), "Set the undergrowth's %s to %g", m_undergrowthConfig.settings[i].first.c_str(), value);
        return recordUndergrowthConfig(before, label, result);
    }
    result = "Undergrowth.cfg has no setting '" + key + "' (ViewDistance, ViewDistanceFadeScale, ViewDistanceHeightScale, "
             "ViewDistanceHeight2Scale, ViewDistanceStreamingScale, PatchSubdivide, SwayScale, LightingScale, AlphaRef)";
    return false;
}

bool EditSession::setUndergrowthMaterialHeight(int id, float value, std::string& result)
{
    if (!loadEditableUndergrowth(result))
        return false;
    UndergrowthMaterial* material = m_undergrowthConfig.materialById(id);
    if (!material)
    {
        result = "no undergrowth material with that id";
        return false;
    }
    const std::string before = m_undergrowthConfig.render();
    material->generalHeight = value;
    char label[160];
    std::snprintf(label, sizeof(label), "Set the height of the undergrowth material %s to %g", material->name.c_str(), value);
    return recordUndergrowthConfig(before, label, result);
}

bool EditSession::addUndergrowthMaterial(int id, const std::string& name, std::string& result)
{
    if (!loadEditableUndergrowth(result) || !validGrowthName(name, result))
        return false;
    if (id < 1 || id > kLastUndergrowthMaterial || m_undergrowthConfig.materialById(id))
    {
        result = "a new undergrowth material needs a free number from 1 to " + std::to_string(kLastUndergrowthMaterial);
        return false;
    }
    for (size_t i = 0; i < m_undergrowthConfig.materials.size(); ++i)
        if (_stricmp(m_undergrowthConfig.materials[i].name.c_str(), name.c_str()) == 0)
        {
            result = "the undergrowth has a material named " + name + " already";
            return false;
        }
    const std::string before = m_undergrowthConfig.render();
    UndergrowthMaterial added;
    added.name = name;
    added.id = id;
    m_undergrowthConfig.materials.push_back(added);
    if (!recordUndergrowthConfig(before, "Add the undergrowth material " + name, result))
        return false;
    if (!m_undergrowthConfig.materialById(m_undergrowthMaterial))
        m_undergrowthMaterial = id;
    return true;
}

// The places painted with it keep its number: nothing grows there until a material has that number again.
bool EditSession::removeUndergrowthMaterial(int id, std::string& result)
{
    if (!loadEditableUndergrowth(result))
        return false;
    std::vector<UndergrowthMaterial>& materials = m_undergrowthConfig.materials;
    const UndergrowthMaterial* const material = m_undergrowthConfig.materialById(id);
    if (!material)
    {
        result = "no undergrowth material with that id";
        return false;
    }
    const std::string before = m_undergrowthConfig.render();
    const std::string label = "Remove the undergrowth material " + material->name;
    materials.erase(materials.begin() + (material - &materials[0]));
    return recordUndergrowthConfig(before, label, result);
}

// The type starts with the engine's own values: until it has a mesh or a texture, two crossed quads with the default one.
bool EditSession::addUndergrowthType(int id, const std::string& type, std::string& result)
{
    if (!loadEditableUndergrowth(result) || !validGrowthName(type, result))
        return false;
    UndergrowthMaterial* const material = m_undergrowthConfig.materialById(id);
    if (!material)
    {
        result = "no undergrowth material with that id";
        return false;
    }
    for (size_t i = 0; i < material->types.size(); ++i)
        if (_stricmp(material->types[i].name.c_str(), type.c_str()) == 0)
        {
            result = material->name + " has a type named " + type + " already";
            return false;
        }
    const std::string before = m_undergrowthConfig.render();
    UndergrowthType added;
    added.name = type;
    material->types.push_back(added);
    return recordUndergrowthConfig(before, "Add the undergrowth type " + type + " to " + material->name, result);
}

bool EditSession::removeUndergrowthType(int id, const std::string& type, std::string& result)
{
    if (!loadEditableUndergrowth(result))
        return false;
    UndergrowthMaterial* const material = m_undergrowthConfig.materialById(id);
    for (size_t i = 0; material && i < material->types.size(); ++i)
        if (_stricmp(material->types[i].name.c_str(), type.c_str()) == 0)
        {
            const std::string before = m_undergrowthConfig.render();
            material->types.erase(material->types.begin() + i);
            return recordUndergrowthConfig(before, "Remove the undergrowth type " + type + " from " + material->name, result);
        }
    result = "no undergrowth type '" + type + "' in that material";
    return false;
}

bool EditSession::setUndergrowthTypeProperty(int id, const std::string& typeName, const std::string& key,
                                             const std::string& value, std::string& result)
{
    if (!loadEditableUndergrowth(result))
        return false;
    UndergrowthMaterial* material = m_undergrowthConfig.materialById(id);
    UndergrowthType* type = 0;
    for (size_t i = 0; material && i < material->types.size(); ++i)
        if (_stricmp(material->types[i].name.c_str(), typeName.c_str()) == 0)
            type = &material->types[i];
    if (!type)
    {
        result = "no undergrowth type '" + typeName + "' in that material";
        return false;
    }
    const std::string before = m_undergrowthConfig.render();
    char* end = 0;
    const float number = static_cast<float>(std::strtod(value.c_str(), &end));
    const bool isNumber = !value.empty() && end && *end == 0;
    const bool mesh = _stricmp(key.c_str(), "mesh") == 0;
    const bool crossSize = _stricmp(key.c_str(), "crossSize") == 0;
    if (mesh || _stricmp(key.c_str(), "texture") == 0)
    {
        if (value != "-" && !validGrowthName(value, result))
            return false;
        (mesh ? type->mesh : type->texture) = value == "-" ? std::string() : value;
    }
    else if (crossSize || _stricmp(key.c_str(), "randomSizeScale") == 0)
    {
        const size_t slash = value.find('/');
        char* end0 = 0;
        char* end1 = 0;
        const float a = slash == std::string::npos ? 0.0f : static_cast<float>(std::strtod(value.substr(0, slash).c_str(), &end0));
        const float b = slash == std::string::npos ? 0.0f : static_cast<float>(std::strtod(value.c_str() + slash + 1, &end1));
        if (slash == std::string::npos || !end0 || *end0 || !end1 || *end1)
        {
            result = crossSize ? "crossSize is width/height" : "randomSizeScale is min/max";
            return false;
        }
        if (crossSize && (!type->mesh.empty() || type->texture.empty()))
        {
            result = "CrossSize is only for a type with a texture and no mesh, and " + type->name
                   + (type->mesh.empty() ? " has no texture" : " has the mesh " + type->mesh);
            return false;
        }
        float* const pair = crossSize ? type->crossSize : type->randomSizeScale;
        pair[0] = a;
        pair[1] = b;
    }
    else if (!isNumber)
    {
        result = key + " takes a number";
        return false;
    }
    else if (_stricmp(key.c_str(), "density") == 0)
        type->density = std::min(std::max(number, 0.01f), 10.0f);      // the limits the game sets at the load
    else if (_stricmp(key.c_str(), "variation") == 0)
        type->variation = std::min(std::max(number, -1.0f), 1.0f);
    else if (_stricmp(key.c_str(), "terrainColorScale") == 0)
        type->terrainColorScale = number;
    else if (_stricmp(key.c_str(), "typeSwayScale") == 0)
        type->typeSwayScale = number;
    else if (_stricmp(key.c_str(), "skew") == 0 && (number == 0.0f || number == 1.0f))
        type->skew = number != 0.0f;
    else
    {
        result = "a type's values are mesh and texture (a name, or - for none), crossSize (width/height), density, variation, "
                 "terrainColorScale, typeSwayScale, skew (0 or 1) and randomSizeScale (min/max)";
        return false;
    }
    const float limited = _stricmp(key.c_str(), "density") == 0 ? type->density
                        : _stricmp(key.c_str(), "variation") == 0 ? type->variation : number;
    char shown[32];
    std::snprintf(shown, sizeof(shown), "%g", limited);
    return recordUndergrowthConfig(before, "Set " + key + " of the undergrowth type " + type->name + " to "
                                   + (limited == number ? value : std::string(shown)), result);
}

bool EditSession::applyUndergrowthConfig(int id, const std::string& state, std::string& error)
{
    std::map<int, std::pair<std::string, std::string> >::const_iterator found = m_undergrowthConfigEdits.find(id);
    if (found == m_undergrowthConfigEdits.end() || (state != "before" && state != "after"))
    {
        error = "no Undergrowth.cfg edit with that id, or the state is not before or after";
        return false;
    }
    const std::string before = m_undergrowthConfig.render();
    if (!m_undergrowthConfig.parse(state == "after" ? found->second.second : found->second.first, error))
        return false;
    if (!remakeUndergrowth(false, error))
    {
        std::string ignored;
        m_undergrowthConfig.parse(before, ignored);
        return false;
    }
    growUndergrowth();
    return true;
}

bool EditSession::undergrowthInfo(std::string& result)
{
    if (!loadUndergrowth(result))
        return false;
    const std::vector<int> counts = m_undergrowth.counts();
    char text[200];
    std::snprintf(text, sizeof(text), "Undergrowth.raw %dx%d (%.2f m a cell), %d cells without undergrowth; painting %d "
                  "within %.1f m%s; materials:", m_undergrowth.size(), m_undergrowth.size(), undergrowthScale(), counts[0],
                  m_undergrowthMaterial, m_undergrowthRadius, undergrowthChanged() ? "; painted since the save" : "");
    result = text;
    for (size_t i = 0; i < m_undergrowthConfig.materials.size(); ++i)
    {
        const UndergrowthMaterial& material = m_undergrowthConfig.materials[i];
        std::snprintf(text, sizeof(text), " %s %d (%d cells)", material.name.c_str(), material.id,
                      material.id >= 0 && material.id < 256 ? counts[static_cast<size_t>(material.id)] : 0);
        result += (i ? "," : "") + std::string(text);
    }
    return true;
}

void EditSession::setUndergrowthToolActive(bool active)
{
    if (!active && m_undergrowthStroke)
        endUndergrowthStroke();
    // One tool has the mouse at a time.
    if (active && m_terrainTool)
        setTerrainToolActive(false);
    if (active && m_brushTool)
        setBrushToolActive(false);
    m_undergrowthTool = active;
}

bool EditSession::setUndergrowthTool(bool active, std::string& result)
{
    if (active && !loadUndergrowth(result))
        return false;
    setUndergrowthToolActive(active);
    char text[160];
    std::snprintf(text, sizeof(text), "the undergrowth tool is on: the left button paints material %d, the right button "
                  "or Shift+left erases", m_undergrowthMaterial);
    result = active ? std::string(text) : std::string("the undergrowth tool is off");
    return true;
}

bool EditSession::setUndergrowthMaterial(int id, std::string& result)
{
    if (!loadUndergrowth(result))
        return false;
    if (id < 1 || id > 255 || !m_undergrowthConfig.materialById(id))
    {
        result = "no undergrowth material with that id in Undergrowth.cfg (EditorUndergrowth.info lists them)";
        return false;
    }
    m_undergrowthMaterial = id;
    result = "painting " + m_undergrowthConfig.materialById(id)->name;
    return true;
}

bool EditSession::setUndergrowthRadius(float radius, std::string& result)
{
    if (!(radius >= 0.5f && radius <= 200.0f))
    {
        result = "the undergrowth brush's radius is 0.5 to 200 metres";
        return false;
    }
    m_undergrowthRadius = radius;
    char text[64];
    std::snprintf(text, sizeof(text), "the undergrowth brush reaches %g m", radius);
    result = text;
    return true;
}

bool EditSession::beginUndergrowthStroke(bool erase, std::string& error)
{
    if (m_undergrowthStroke)
        endUndergrowthStroke();
    if (!loadUndergrowth(error))
        return false;
    if (!(undergrowthScale() > 0.0f))
    {
        error = "no heightmap to lay the undergrowth map on";
        return false;
    }
    if (!erase && !m_undergrowthConfig.materialById(m_undergrowthMaterial))
    {
        error = "No material selected!";
        return false;
    }
    m_undergrowthStroke = true;
    m_undergrowthFailureLogged = false;
    m_undergrowthStrokeErase = erase;
    m_undergrowthStrokeStart = m_undergrowth.bytes();
    return true;
}

bool EditSession::undergrowthStrokeTick(float x, float z, std::string& error)
{
    if (!m_undergrowthStroke)
    {
        error = "no undergrowth stroke under way";
        return false;
    }
    const int material = m_undergrowthStrokeErase ? 0 : m_undergrowthMaterial;
    if (!m_undergrowth.paintDisc(x, z, m_undergrowthRadius, undergrowthScale(), static_cast<unsigned char>(material)))
        return true;
    // Shown at once by the undergrowth view.
    char line[96];
    std::snprintf(line, sizeof(line), "undergrowth.paint %f %f %f %d", x, z, m_undergrowthRadius, material);
    runConsoleLine(line);
    // The plants follow the stroke, as in the retail editor, with enough time between for the stroke to stay smooth.
    const unsigned long pause = 10 * m_undergrowthGrowTime;
    if (GetTickCount() - m_undergrowthGrownAt > (pause > 250 ? pause : 250))
        growUndergrowth();
    return true;
}

void EditSession::endUndergrowthStroke()
{
    if (!m_undergrowthStroke)
        return;
    m_undergrowthStroke = false;
    const UndergrowthChange change = m_undergrowth.changeSince(m_undergrowthStrokeStart);
    m_undergrowthStrokeStart.clear();
    if (change.empty())
        return;
    char text[160];
    std::snprintf(text, sizeof(text), "%s undergrowth (%dx%d cells)", m_undergrowthStrokeErase ? "Erase" : "Paint",
                  change.columns, change.rows);
    recordUndergrowthChange(change, text);
    m_undergrowthFailureLogged = false;
}

void EditSession::recordUndergrowthChange(const UndergrowthChange& change, const std::string& label)
{
    const int id = m_nextUndergrowthChange++;
    m_undergrowthChanges[id] = change;
    HistoryEntry entry;
    entry.label = label;
    char text[80];
    std::snprintf(text, sizeof(text), "EditorUndergrowth.applyChange %d after\n", id);
    entry.doScript = text;
    std::snprintf(text, sizeof(text), "EditorUndergrowth.applyChange %d before\n", id);
    entry.undoScript = text;
    // Made already, so the history records it as done.
    m_history.record(entry);
    logLine(LogLevel::Info, "edit: %s", entry.label.c_str());
    growUndergrowth();
}

// As the original's UndergrowthEditable.importDetailLayers (EditorRendDX9.dll 102B2DB0). A cell keeps its material when
// that is above 6, or when Undergrowth.cfg has no material with the layer's number. Ground without any layer counts as
// layer 1, as there.
bool EditSession::importUndergrowthDetailLayers(std::string& result)
{
    const int kLastLayerMaterial = 6;
    if (!loadEditableUndergrowth(result))
        return false;
    endUndergrowthStroke();
    const int cells = m_undergrowth.size() - 1;
    std::vector<std::string> layers;
    for (int row = 0; row < cells; ++row)
    {
        layers.push_back(runConsoleLine("terrain.strongestDetailLayers " + std::to_string(row)).output);
        if (static_cast<int>(layers.back().size()) != cells)
        {
            result = "the ground's detail layers cannot be read for each cell of Undergrowth.raw";
            return false;
        }
    }
    const std::string before = m_undergrowth.bytes();
    for (int row = 0; row < cells; ++row)
        for (int column = 0; column < cells; ++column)
        {
            const int material = layers[row][column] - '0' + 1;
            if (m_undergrowth.at(column, row) <= kLastLayerMaterial && m_undergrowthConfig.materialById(material))
                m_undergrowth.set(column, row, static_cast<unsigned char>(material));
        }
    const UndergrowthChange change = m_undergrowth.changeSince(before);
    result = change.empty() ? "the undergrowth follows the detail layers already" : "Import DetailLayers into the undergrowth";
    if (!change.empty())
        recordUndergrowthChange(change, result);
    return true;
}

bool EditSession::generateUndergrowth(std::string& result)
{
    if (!loadUndergrowth(result))
        return false;
    endUndergrowthStroke();
    growUndergrowth();
    result = "the undergrowth has grown again everywhere";
    return true;
}

bool EditSession::undergrowthDab(float x, float z, bool erase, std::string& result)
{
    if (!beginUndergrowthStroke(erase, result))
        return false;
    std::string error;
    undergrowthStrokeTick(x, z, error);
    const UndergrowthChange change = m_undergrowth.changeSince(m_undergrowthStrokeStart);
    endUndergrowthStroke();
    char text[160];
    std::snprintf(text, sizeof(text), "%s %d cells of undergrowth around %.1f/%.1f", erase ? "erased" : "painted",
                  change.empty() ? 0 : change.columns * change.rows, x, z);
    result = change.empty() ? std::string("nothing changed (the cells hold that already)") : std::string(text);
    return true;
}

bool EditSession::applyUndergrowthChange(int id, const std::string& state, std::string& error)
{
    std::map<int, UndergrowthChange>::const_iterator found = m_undergrowthChanges.find(id);
    if (found == m_undergrowthChanges.end() || (state != "before" && state != "after"))
    {
        error = "no undergrowth change with that id, or the state is not before or after";
        return false;
    }
    m_undergrowth.apply(found->second, state == "after");
    growUndergrowth();
    return true;
}

void EditSession::planUndergrowth(SavePlan& plan)
{
    const std::string raw = m_document ? m_document->levelDirectory() + "Undergrowth.raw" : std::string();
    const std::string cells = m_undergrowth.bytes();
    const bool first = m_undergrowthNew && undergrowthChanged();
    if (undergrowthConfigChanged() || first)
    {
        // The atlas, the shapes and the settings belong together: all of them are saved, or none. The first time the map too.
        SavePart& part = plan.part("undergrowth plants");
        std::string levelDirectory, levelPath, error;
        if (!m_undergrowthMissing.empty())
            error = m_undergrowthMissing[0] + ", which is neither in " + kSourceFolder + " nor in the level";
        if (!error.empty() || !lightingLevel(levelDirectory, levelPath, error))
            part.refuse("the undergrowth's plants NOT saved: " + error);
        else
        {
            const std::string text = m_undergrowthConfig.render();
            const int edits = m_undergrowthAtlasEdits;
            part.add(levelDirectory + "Undergrowth.cfg", text);
            part.add(levelDirectory + "Undergrowth.dat", m_undergrowthData.render());
            if (first)
                part.add(raw, cells);
            if (edits != m_undergrowthAtlasSaved)
            {
                part.add(levelDirectory + "UndergrowthAtlas.tai", m_undergrowthAtlas.index(levelPath, kPageFile));
                part.add(levelDirectory + kPageFile, m_undergrowthAtlas.page());
            }
            part.onWritten([this, text, edits, first, cells]() {
                m_undergrowthConfigSaved = text;
                m_undergrowthAtlasSaved = edits;
                if (first)
                    m_undergrowthSaved = cells;
                m_undergrowthNew = false;
            });
            part.onReport([levelDirectory](const SavePart&) { return "saved " + levelDirectory + "Undergrowth.cfg"; });
        }
    }
    if (cells != m_undergrowthSaved && !first)
    {
        SavePart& part = plan.part("undergrowth");
        part.add(raw, cells);
        part.onWritten([this, cells]() { m_undergrowthSaved = cells; });
        part.onReport([raw](const SavePart&) { return "saved " + raw; });
    }
}

} // namespace bf2editor
