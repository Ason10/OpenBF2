// Code/Tools/BF2Editor/App/EditSessionOvergrowth.cpp

// EditSession's overgrowth settings, materials and types. An edit changes the script kept here and hands the whole of
// it to the renderer (EditableTerrain::applyOvergrowth), which grows the plants again; the level's own files stay as
// they are until it is saved. The painted maps are kept. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/EditSession.h"

#include "App/LevelDocument.h"
#include "App/PropertyPickers.h"
#include "Framework/EditorConsole.h"
#include "Framework/EditorLog.h"
#include "Framework/ObjectLibrary.h"

#include "Scene/Object/ObjectTypes/Base/ObjectTemplateManager.h"

#include <cstdlib>

namespace bf2editor
{

namespace
{

// The highest material id the renderer has a place for.
const int kLastOvergrowthMaterial = 15;

bool isNumber(const std::string& text)
{
    char* end = 0;
    std::strtod(text.c_str(), &end);
    return !text.empty() && end && *end == 0;
}

// Whether the renderer can grow the object: it draws the far plants with the object's "_lod" twin.
bool validGeometry(const std::string& geometry, std::string& error)
{
    if (dice::hfe::world::objectTemplateManager->getTemplate(geometry)
        && dice::hfe::world::objectTemplateManager->getTemplate(geometry + "_lod")
        && !PropertyPickers::overgrowthMesh(geometry).empty())
        return true;
    error = "'" + geometry + "' cannot be grown: it needs an object of that name and one named " + geometry + "_lod";
    return false;
}

bool setValue(OvergrowthValues& values, const std::string& name, const std::string& value)
{
    for (size_t i = 0; i < values.size(); ++i)
        if (_stricmp(values[i].first.c_str(), name.c_str()) == 0)
        {
            values[i].second = value;
            return true;
        }
    return false;
}

} // namespace

bool EditSession::validGrowthName(const std::string& name, std::string& error)
{
    if (!name.empty() && name.find_first_of(" \t\"\\") == std::string::npos)
        return true;
    error = "'" + name + "' is not a name: no blanks, quotes or backslashes";
    return false;
}

const OvergrowthScript& EditSession::overgrowth()
{
    const std::string level = m_document ? m_document->levelDirectory() : std::string();
    if (level != m_overgrowthLevel)
    {
        m_overgrowthLevel = level;
        std::string text, error;
        m_overgrowthUnread.clear();
        const std::string path = level + "Overgrowth/Overgrowth.con";
        if (!hasLevelFile("Overgrowth/Overgrowth.con") && !onlyInArchive("Overgrowth/Overgrowth.con"))
            // None yet: the engine's start values.
            text = "Overgrowth.viewDistance 500\nOvergrowth.viewDistanceScale 1\nOvergrowth.closeDistPercentage 0.15\n";
        else if (!ObjectLibrary::readTextFile(path, text, error))
        {
            logLine(LogLevel::Info, "overgrowth: %s", error.c_str());
            m_overgrowthUnread = error;
        }
        m_overgrowth = OvergrowthScript::parse(text);
        m_overgrowthSaved = m_overgrowth.render();
    }
    return m_overgrowth;
}

bool EditSession::overgrowthChanged() const
{
    return m_editableTerrain.overgrowthPainted() || m_overgrowth.render() != m_overgrowthSaved
           || (overgrowthGrows() && m_terrain.changedScale(true) != 0.0f);      // the plants stand on the ground
}

bool EditSession::overgrowthGrows() const
{
    for (size_t m = 0; m < m_overgrowth.materials.size(); ++m)
        if (!m_overgrowth.materials[m].types.empty())
            return true;
    return false;
}

void EditSession::markOvergrowthSaved()
{
    m_editableTerrain.markOvergrowthSaved();
    m_overgrowthSaved = m_overgrowth.render();
}

// The renderer takes away every material before it adds the script's: a failed line leaves it half empty, which the
// next save would write. The script it had is then applied again.
bool EditSession::applyOvergrowthOrRestore(const OvergrowthScript& script, std::string& result)
{
    if (m_editableTerrain.applyOvergrowth(script, result))
        return true;
    std::string restored;
    if (!m_editableTerrain.applyOvergrowth(m_overgrowth, restored))
        result += "; putting the overgrowth as it was back failed too: " + restored;
    return false;
}

bool EditSession::editOvergrowth(const OvergrowthScript& changed, const std::string& label, std::string& result)
{
    const std::string before = m_overgrowth.render(), after = changed.render();
    if (before == after)
    {
        result = "the overgrowth has that already";
        return true;
    }
    if (!applyOvergrowthOrRestore(changed, result))
        return false;
    m_overgrowth = changed;
    const std::string id = std::to_string(m_overgrowthEdits.size());
    m_overgrowthEdits.push_back(std::make_pair(before, after));
    HistoryEntry entry;
    entry.label = label;
    entry.doScript = "EditorOvergrowth.apply " + id + " after\n";
    entry.undoScript = "EditorOvergrowth.apply " + id + " before\n";
    m_history.record(entry);
    logLine(LogLevel::Info, "edit: %s", label.c_str());
    result = label;
    return true;
}

bool EditSession::overgrowthCommand(const std::string& action, const std::vector<std::string>& args, std::string& result)
{
    if (action == "apply")
    {
        const size_t id = static_cast<size_t>(std::strtoul(args[0].c_str(), 0, 10));
        if (id >= m_overgrowthEdits.size() || (args[1] != "before" && args[1] != "after"))
        {
            result = "no overgrowth edit with that id, or the state is not before or after";
            return false;
        }
        const OvergrowthScript script =
            OvergrowthScript::parse(args[1] == "after" ? m_overgrowthEdits[id].second : m_overgrowthEdits[id].first);
        if (!applyOvergrowthOrRestore(script, result))
            return false;
        m_overgrowth = script;
        result.clear();
        return true;
    }
    if (!m_editableTerrain.overgrowthAvailable(result))
        return false;
    OvergrowthScript script = overgrowth();
    if (action == "info")
    {
        result = script.render();
        return true;
    }
    // The edit would start from an empty script and so replace every material the level has.
    if (!m_overgrowthUnread.empty())
    {
        result = "Overgrowth.con cannot be read (" + m_overgrowthUnread + "): the overgrowth is not edited";
        return false;
    }
    if (action == "set")
    {
        if (!isNumber(args[1]) || !setValue(script.settings, args[0], args[1]))
        {
            result = "the overgrowth has no number '" + args[0] + "', or '" + args[1] + "' is none";
            return false;
        }
        return editOvergrowth(script, "Set the overgrowth's " + args[0] + " to " + args[1], result);
    }
    const int id = std::atoi(args[0].c_str());
    OvergrowthMaterial* const material = script.material(id);
    if (action == "addMaterial")
    {
        if (!validGrowthName(args[1], result))
            return false;
        if (id < 1 || id > kLastOvergrowthMaterial || material)
        {
            result = "a new overgrowth material needs a free number from 1 to " + std::to_string(kLastOvergrowthMaterial);
            return false;
        }
        for (size_t i = 0; i < script.materials.size(); ++i)
            if (_stricmp(script.materials[i].name.c_str(), args[1].c_str()) == 0)
            {
                result = "the overgrowth has a material named " + args[1] + " already";
                return false;
            }
        OvergrowthMaterial added;
        added.name = args[1];
        added.id = id;
        script.materials.push_back(added);
        if (!editOvergrowth(script, "Add the overgrowth material " + added.name, result))
            return false;
        if (!m_overgrowth.material(m_terrainBrush.overgrowthMaterial))
            m_terrainBrush.overgrowthMaterial = id;
        return true;
    }
    if (!material)
    {
        result = "no overgrowth material with that number";
        return false;
    }
    if (action == "removeMaterial")
    {
        const std::string label = "Remove the overgrowth material " + material->name;
        script.materials.erase(script.materials.begin() + (material - &script.materials[0]));
        return editOvergrowth(script, label, result);
    }
    OvergrowthType* type = 0;
    for (size_t i = 0; i < material->types.size() && !type; ++i)
        if (material->types[i].name == args[1])
            type = &material->types[i];
    if (action == "addType")
    {
        if (!validGrowthName(args[1], result) || !validGeometry(args[2], result))
            return false;
        if (type)
        {
            result = material->name + " has a type named " + args[1] + " already";
            return false;
        }
        OvergrowthType added;
        added.name = args[1];
        // The engine's defaults, which the retail editor leaves as they are: nothing grows until a density is set.
        static const char* const kValues[][2] = { { "density", "0" }, { "normalScale", "1" }, { "rotationScale", "0" },
                                                  { "minRadiusToSame", "0" }, { "minRadiusToOthers", "0" } };
        added.values.push_back(std::make_pair(std::string("geometry"), args[2]));
        for (size_t i = 0; i < sizeof(kValues) / sizeof(kValues[0]); ++i)
            added.values.push_back(std::make_pair(std::string(kValues[i][0]), std::string(kValues[i][1])));
        material->types.push_back(added);
        return editOvergrowth(script, "Add the overgrowth type " + added.name + " to " + material->name, result);
    }
    if (!type)
    {
        result = "no type '" + args[1] + "' in " + material->name;
        return false;
    }
    if (action == "removeType")
    {
        const std::string label = "Remove the overgrowth type " + type->name + " from " + material->name;
        material->types.erase(material->types.begin() + (type - &material->types[0]));
        return editOvergrowth(script, label, result);
    }
    const bool geometry = _stricmp(args[2].c_str(), "geometry") == 0;
    if (geometry ? !validGeometry(args[3], result) : !isNumber(args[3]))
    {
        if (!geometry)
            result = "'" + args[3] + "' is no number";
        return false;
    }
    if (!setValue(type->values, args[2], args[3]))
    {
        result = "an overgrowth type has no '" + args[2] + "'";
        return false;
    }
    return editOvergrowth(script, "Set " + args[2] + " of the overgrowth type " + type->name + " to " + args[3], result);
}

} // namespace bf2editor
