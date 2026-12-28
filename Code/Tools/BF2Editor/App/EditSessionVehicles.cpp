// Code/Tools/BF2Editor/App/EditSessionVehicles.cpp

// EditSession's vehicles of object spawners: the list to choose from and the edits that set them.
// Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/EditSession.h"

#include "App/LevelDocument.h"
#include "Framework/EditorLog.h"

#include "Core/Ids.h"
#include "Game/Objects/Base/BundleTemplate.h"
#include "Game/Objects/IObjectTemplate.h"
#include "Scene/Object/ObjectTypes/Base/ObjectTemplateManager.h"

#include <algorithm>
#include <list>
#include <set>

namespace bf2editor
{

namespace
{

struct NoCase
{
    bool operator()(const std::string& a, const std::string& b) const { return _stricmp(a.c_str(), b.c_str()) < 0; }
};

std::string teamKey(int team)
{
    return "setobjecttemplate " + std::to_string(team + 1);
}

} // namespace

// [CHOSEN, not recovered]: the original offered the pairs of the mod's ObjectSpawnerDef.con only.
std::vector<std::string> EditSession::vehicleTemplates()
{
    using namespace dice::hfe::world;
    std::vector<std::string> vehicles;
    std::list<IObjectTemplate*>* const all = objectTemplateManager ? objectTemplateManager->getGlobalTemplateList() : 0;
    if (!all)
        return vehicles;
    // A seat or a turret is a PlayerControlObject as well, but a child of the vehicle.
    std::set<std::string, NoCase> children;
    for (std::list<IObjectTemplate*>::const_iterator it = all->begin(); it != all->end(); ++it)
    {
        IBundleTemplate* const bundle = *it ? static_cast<IBundleTemplate*>((*it)->queryInterface(IID_IBundleTemplate)) : 0;
        for (int i = 0; bundle && i < bundle->getNoTemplates(); ++i)
            children.insert(bundle->getTemplate(i));
    }
    for (std::list<IObjectTemplate*>::const_iterator it = all->begin(); it != all->end(); ++it)
        if (*it && (*it)->getClassID() == CID_PlayerControlObjectTemplate && !children.count((*it)->getName()))
            vehicles.push_back((*it)->getName());
    std::sort(vehicles.begin(), vehicles.end(), NoCase());
    return vehicles;
}

bool EditSession::spawnerVehicles(const std::string& spawner, std::string vehicles[2]) const
{
    size_t file = 0;
    std::string className;
    if (!m_document || !m_document->templateFile(spawner, file, className) || _stricmp(className.c_str(), "ObjectSpawner") != 0)
        return false;
    const std::vector<LevelObjectFile::TemplateLine> lines = m_document->templateLines(file, spawner);
    for (int team = 0; team < 2; ++team)
    {
        vehicles[team].clear();
        for (size_t l = 0; l < lines.size(); ++l)
        {
            const size_t blank = lines[l].value.find_first_of(" \t");
            if (lines[l].key == teamKey(team) && blank != std::string::npos)
                vehicles[team] = lines[l].value.substr(lines[l].value.find_first_not_of(" \t", blank));
        }
    }
    return true;
}

bool EditSession::validVehicles(const std::string vehicles[2], std::string& error)
{
    for (int team = 0; team < 2; ++team)
        if (!vehicles[team].empty() && !dice::hfe::world::objectTemplateManager->getTemplate(vehicles[team]))
        {
            error = "no template named '" + vehicles[team] + "' for a spawner to make";
            return false;
        }
    return true;
}

bool EditSession::setSpawnerVehicles(const std::string& spawner, const std::string vehicles[2], std::string& result)
{
    std::string now[2];
    if (!spawnerVehicles(spawner, now))
    {
        result = "'" + spawner + "' is no object spawner template of the level's files";
        return false;
    }
    if (!validVehicles(vehicles, result))
        return false;
    HistoryEntry entry;
    entry.label = "Spawner " + spawner + ":";
    for (int team = 0; team < 2; ++team)
    {
        if (vehicles[team].empty() || _stricmp(vehicles[team].c_str(), now[team].c_str()) == 0)
            continue;
        const std::string number = std::to_string(team + 1);
        const std::string apply = "EditorTemplate.apply " + spawner + " setObjectTemplate \"" + number + " ";
        entry.doScript += apply + vehicles[team] + "\"\n";
        entry.undoScript = (now[team].empty() ? "EditorTemplate.remove " + spawner + " \"" + teamKey(team) + "\"\n"
                                              : apply + now[team] + "\"\n") + entry.undoScript;
        entry.label += " team " + number + " " + vehicles[team];
    }
    if (entry.doScript.empty())
    {
        result = spawner + " has those vehicles already";
        return true;
    }
    if (!m_history.execute(entry, result))
        return false;
    logLine(LogLevel::Info, "edit: %s", entry.label.c_str());
    result = entry.label;
    return true;
}

bool EditSession::createSpawner(const std::string& name, const std::string vehicles[2], const dice::hfe::Vec3& position,
                                std::string& result)
{
    if (!validVehicles(vehicles, result))
        return false;
    std::vector<std::pair<std::string, std::string> > lines;
    for (int team = 0; team < 2; ++team)
        if (!vehicles[team].empty())
            lines.push_back(std::make_pair(std::string("setObjectTemplate"), std::to_string(team + 1) + " " + vehicles[team]));
    return makeLevelObject("ObjectSpawner", name, std::string(), position, result, lines);
}

} // namespace bf2editor
