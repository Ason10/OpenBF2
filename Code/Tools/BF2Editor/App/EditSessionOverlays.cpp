// Session-local viewport overlays for gameplay objects, connections, radii, sound ranges and supply lines.
// ViewportTools draws the selected overlays.
#include "Framework/EditorConfig.h"
#include "App/EditSession.h"

#include "App/LevelDocument.h"

#include "Core/Ids.h"
#include "Game/Objects/IObject.h"
#include "Game/Objects/IObjectSpawner.h"
#include "Game/Objects/IObjectTemplate.h"
#include "Scene/Object/ObjectManager.h"

#include <cstdio>
#include <cstdlib>
#include <map>

namespace bf2editor
{

namespace
{

struct OverlayFlag
{
    const char* name;
    bool EditSession::OverlayOptions::*flag;
};

const OverlayFlag kFlags[] = {
    { "controlPoints", &EditSession::OverlayOptions::controlPoints },
    { "spawnPoints", &EditSession::OverlayOptions::spawnPoints },
    { "spawners", &EditSession::OverlayOptions::spawners },
    { "ambient", &EditSession::OverlayOptions::ambient },
    { "connections", &EditSession::OverlayOptions::connections },
    { "controlPointRadius", &EditSession::OverlayOptions::controlPointRadius },
    { "seaLevel", &EditSession::OverlayOptions::seaLevel },
    { "boundingSpheres", &EditSession::OverlayOptions::boundingSpheres },
    { "lightSources", &EditSession::OverlayOptions::lightSources },
    { "soundReachOnGround", &EditSession::OverlayOptions::soundReachOnGround },
    { "selectionBoxes", &EditSession::OverlayOptions::selectionBoxes },
    { "hoverBox", &EditSession::OverlayOptions::hoverBox },
};

struct OverlayChoice
{
    const char* name;
    int EditSession::OverlayOptions::*value;
    std::vector<std::string> values;
};

const std::vector<OverlayChoice>& choices()
{
    static const std::vector<OverlayChoice> all = {
        { "supplyLines", &EditSession::OverlayOptions::supplyLines, { "off", "both teams'", "team 1's", "team 2's" } },
        { "soundMarkers", &EditSession::OverlayOptions::soundMarkers, { "off", "small", "medium", "large" } },
        { "soundReach", &EditSession::OverlayOptions::soundReach, { "none", "the selected sound's", "every sound's" } },
    };
    return all;
}

} // namespace

EditSession::OverlayOptions::OverlayOptions()
    : controlPoints(true)
    , spawnPoints(true)
    , spawners(true)
    , ambient(true)
    , connections(false)
    , controlPointRadius(false)
    , seaLevel(false)
    , boundingSpheres(false)
    , lightSources(false)
    , soundReachOnGround(false)
    , selectionBoxes(true)
    , hoverBox(false)
    , supplyLines(0)
    , soundMarkers(1)
    , soundReach(1)
{
}

bool EditSession::markerShown(MarkerKind kind) const
{
    if (!m_markersShown)
        return false;
    switch (kind)
    {
    case MarkerControlPoint: return m_overlays.controlPoints;
    case MarkerSpawnPoint:   return m_overlays.spawnPoints;
    case MarkerSpawner:      return m_overlays.spawners;
    case MarkerTrigger:
    case MarkerEffectArea:   return m_overlays.ambient;
    default:                 return false;
    }
}

bool EditSession::setOverlay(const std::string& name, const std::string& value, std::string& result)
{
    char* end = 0;
    const long number = std::strtol(value.c_str(), &end, 10);
    const bool integer = !value.empty() && end && *end == 0;
    for (size_t i = 0; i < sizeof(kFlags) / sizeof(kFlags[0]); ++i)
    {
        if (_stricmp(kFlags[i].name, name.c_str()) != 0)
            continue;
        if (!integer || (number != 0 && number != 1))
        {
            result = "overlay " + name + " is 0 or 1";
            return false;
        }
        m_overlays.*kFlags[i].flag = number != 0;
        result = std::string("overlay ") + kFlags[i].name + (number ? " on" : " off");
        return true;
    }
    for (size_t i = 0; i < choices().size(); ++i)
    {
        const OverlayChoice& choice = choices()[i];
        if (_stricmp(choice.name, name.c_str()) != 0)
            continue;
        if (!integer || number < 0 || number >= static_cast<long>(choice.values.size()))
        {
            result = std::string(choice.name) + " is one of";
            for (size_t v = 0; v < choice.values.size(); ++v)
                result += (v ? ", " : " ") + std::to_string(v) + " (" + choice.values[v] + ")";
            return false;
        }
        m_overlays.*choice.value = static_cast<int>(number);
        result = std::string("overlay ") + choice.name + ": " + choice.values[static_cast<size_t>(number)];
        return true;
    }
    if (_stricmp(name.c_str(), "captureRoutes") == 0)
    {
        if (!integer || number < 0 || number > 2)
        {
            result = "captureRoutes is 0 (off), 1 (one route) or 2 (every route)";
            return false;
        }
        static const char* const shown[] = { "off", "one route", "every route" };
        m_overlays.captureRoutes = static_cast<int>(number);
        result = std::string("capture routes: ") + shown[number];
        return true;
    }
    if (_stricmp(name.c_str(), "captureRoute") == 0)
    {
        if (!integer || number < 0)
        {
            result = "captureRoute is a route's number";
            return false;
        }
        m_overlays.captureRoute = static_cast<int>(number);
        result = "overlay captureRoute " + std::to_string(number);
        return true;
    }
    result = "no overlay '" + name + "' (EditorView.overlays lists them)";
    return false;
}

std::string EditSession::overlayList() const
{
    std::string text;
    for (size_t i = 0; i < sizeof(kFlags) / sizeof(kFlags[0]); ++i)
        text += std::string(i ? ", " : "") + kFlags[i].name + ((m_overlays.*kFlags[i].flag) ? " 1" : " 0");
    for (size_t i = 0; i < choices().size(); ++i)
        text += std::string(", ") + choices()[i].name + " " + std::to_string(m_overlays.*choices()[i].value);
    return text;
    char numbers[96];
    std::snprintf(numbers, sizeof(numbers), ", captureRoutes %d, soundMarkers %d, soundReach %d", m_overlays.captureRoutes,
                  m_overlays.soundMarkers, m_overlays.soundReach);
    return text + numbers;
}

void EditSession::overlayGeometry(std::vector<OverlayLink>& links, std::vector<OverlayCircle>& circles)
{
    using namespace dice::hfe::world;
    links.clear();
    circles.clear();
    if (!objectManager || !m_document)
        return;
    const std::map<unsigned int, IObject*>& roots = objectManager->getAllObjectsFromGrid();
    if (!m_overlayCached || m_overlayRevision != m_history.revision() || m_overlayCount != roots.size()
        || m_overlayVisibility != m_visibilityRevision)
    {
        m_overlayLinks.clear();
        m_overlayCircles.clear();
        // A template's value of a line, from the level file that defines it (cached for this pass).
        std::map<std::string, std::map<std::string, std::string> > values;
        struct Lookup
        {
            static const std::string& of(LevelDocument& document,
                                         std::map<std::string, std::map<std::string, std::string> >& values,
                                         const std::string& templateName, const std::string& key)
            {
                std::map<std::string, std::map<std::string, std::string> >::iterator found = values.find(templateName);
                if (found == values.end())
                {
                    std::map<std::string, std::string>& lines = values[templateName];
                    for (size_t f = 0; f < document.fileCount(); ++f)
                    {
                        const std::vector<LevelObjectFile::TemplateLine> t = document.templateLines(f, templateName);
                        for (size_t l = 0; l < t.size(); ++l)
                            lines[t[l].key] = t[l].value;
                    }
                    found = values.find(templateName);
                }
                static const std::string none;
                const std::map<std::string, std::string>::const_iterator line = found->second.find(key);
                return line == found->second.end() ? none : line->second;
            }
        };
        // controlPointId -> its objects with their layers: every layer's objects are in the view, and each game mode
        // numbers its own control points, so an id joins only objects whose layers meet (layersMeet). Objects of a
        // hidden layer are left out.
        struct Placed
        {
            unsigned object;
            int      layer;
        };
        std::map<int, std::vector<Placed> > pointsById;
        std::vector<std::pair<Placed, int> > linked;
        for (std::map<unsigned int, IObject*>::const_iterator it = roots.begin(); it != roots.end(); ++it)
        {
            IObject* o = it->second;
            const IObjectTemplate* t = o ? o->getTemplate() : 0;
            if (!t)
                continue;
            const int layer = static_cast<int>(o->getLayer());
            if (isLayerHidden(layer))
                continue;
            const Placed placed = { it->first, layer };
            const unsigned classId = t->getClassID();
            if (classId == CID_ControlPointTemplate)
            {
                const std::string& id = Lookup::of(*m_document, values, t->getName(), "controlpointid");
                const std::string& radius = Lookup::of(*m_document, values, t->getName(), "radius");
                if (!id.empty())
                    pointsById[std::atoi(id.c_str())].push_back(placed);
                OverlayCircle circle;
                circle.id = it->first;
                circle.radius = radius.empty() ? 0.0f : static_cast<float>(std::atof(radius.c_str()));
                if (circle.radius > 0.0f)
                    m_overlayCircles.push_back(circle);
                continue;
            }
            IObjectSpawner* spawner = static_cast<IObjectSpawner*>(o->queryInterface(IID_IObjectSpawner));
            if (spawner)
            {
                linked.push_back(std::make_pair(placed, spawner->getControlPointId()));
                continue;
            }
            if (classId == dice::hfe::CID_SpawnPointTemplate)
            {
                const std::string& id = Lookup::of(*m_document, values, t->getName(), "setcontrolpointid");
                if (!id.empty())
                    linked.push_back(std::make_pair(placed, std::atoi(id.c_str())));
            }
        }
        // A spawn point or spawner to each control point of its id whose layer meets its own (one on the Default layer
        // is in every game mode's file, so it may join several).
        for (size_t i = 0; i < linked.size(); ++i)
        {
            const std::map<int, std::vector<Placed> >::const_iterator points = pointsById.find(linked[i].second);
            if (points == pointsById.end())
                continue;
            for (size_t k = 0; k < points->second.size(); ++k)
            {
                if (!layersMeet(linked[i].first.layer, points->second[k].layer))
                    continue;
                OverlayLink link;
                link.from = linked[i].first.object;
                link.to = points->second[k].object;
                m_overlayLinks.push_back(link);
            }
        }
        // Supply groups (E15): the members of one group joined in a chain, and each control point's lines to the
        // members of the groups its teams need.
        // Within a group, each member joins the member before it whose layer meets its own.
        const std::vector<SupplyPoint> supply = supplyPoints();
        std::map<int, std::vector<Placed> > members;
        for (size_t i = 0; i < supply.size(); ++i)
            if (supply[i].group >= 0 && supply[i].object && !isLayerHidden(supply[i].layer))
            {
                const Placed placed = { supply[i].object, supply[i].layer };
                members[supply[i].group].push_back(placed);
            }
        for (std::map<int, std::vector<Placed> >::const_iterator g = members.begin(); g != members.end(); ++g)
            for (size_t i = 1; i < g->second.size(); ++i)
                for (size_t k = i; k-- > 0;)
                    if (layersMeet(g->second[i].layer, g->second[k].layer))
                    {
                        OverlayLink link;
                        link.from = g->second[k].object;
                        link.to = g->second[i].object;
                        link.kind = 1;
                        m_overlayLinks.push_back(link);
                        break;
                    }
        for (size_t i = 0; i < supply.size(); ++i)
            for (int team = 0; team < 2 && supply[i].object && !isLayerHidden(supply[i].layer); ++team)
                for (size_t k = 0; k < supply[i].needs[team].size(); ++k)
                {
                    const std::map<int, std::vector<Placed> >::const_iterator g = members.find(supply[i].needs[team][k]);
                    if (g == members.end())
                        continue;
                    for (size_t m = 0; m < g->second.size(); ++m)
                    {
                        if (g->second[m].object == supply[i].object || !layersMeet(supply[i].layer, g->second[m].layer))
                            continue;
                        OverlayLink link;
                        link.from = supply[i].object;
                        link.to = g->second[m].object;
                        link.kind = 2 + team;
                        m_overlayLinks.push_back(link);
                    }
                }
        m_overlayCached = true;
        m_overlayRevision = m_history.revision();
        m_overlayCount = roots.size();
        m_overlayVisibility = m_visibilityRevision;
    }
    links = m_overlayLinks;
    circles = m_overlayCircles;
}

} // namespace bf2editor
