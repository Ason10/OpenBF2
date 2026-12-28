// The capture routes overlay: which control points of the shown layer belong to which route, and what is wrong with them.
#include "Framework/EditorConfig.h"
#include "App/EditSession.h"

#include "App/LevelDocument.h"
#include "Framework/EditorLog.h"

#include "Game/Objects/IObject.h"
#include "Game/Objects/IObjectTemplate.h"
#include "Scene/Object/ObjectManager.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>

namespace bf2editor
{

namespace
{

int valueOf(const std::vector<LevelObjectFile::TemplateLine>& lines, const char* key, int none)
{
    for (size_t i = 0; i < lines.size(); ++i)
        if (lines[i].key == key)
            return std::atoi(lines[i].value.c_str());
    return none;
}

std::string lowered(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

} // namespace

// The points of the largest game mode and size with an ordered control point, of those `only` takes (0: of all), and
// in `title` the layer that orders them with that mode and size. Empty when there is none.
std::vector<EditSession::SupplyPoint> EditSession::largestOrderedMode(const std::vector<SupplyPoint>& points,
                                                                      const GameplayLayer* only, std::string& title) const
{
    const GameplayFilters& filters = m_layerModel.filters();
    int largest = -1;
    std::vector<SupplyPoint> chosen;
    for (size_t m = 0; m < filters.modes.size(); ++m)
        for (size_t p = 0; p < filters.players.size(); ++p)
        {
            const int size = std::atoi(filters.players[p].c_str());
            if (size <= largest || (only && !only->takes(filters.modes[m], filters.players[p])))
                continue;
            std::vector<SupplyPoint> taken;
            const SupplyPoint* ordered = 0;
            for (size_t i = 0; i < points.size(); ++i)
            {
                const GameplayLayer* const own = m_layerModel.layer(points[i].layer);
                if (own && !own->takes(filters.modes[m], filters.players[p]))
                    continue;
                taken.push_back(points[i]);
                if (!ordered && parseCaptureId(points[i].group).order > 0)
                    ordered = &points[i];
            }
            if (!ordered)
                continue;
            largest = size;
            const GameplayLayer* const own = m_layerModel.layer(ordered->layer);
            title = (own ? own->name + ", " : std::string()) + filters.modes[m] + " " + filters.players[p];
            chosen.swap(taken);
        }
    return chosen;
}

const EditSession::CaptureOverlay& EditSession::captureOverlay()
{
    using namespace dice::hfe::world;
    const size_t objects = objectManager ? objectManager->getAllObjectsFromGrid().size() : 0;
    if (m_captureCached && m_captureRevision == m_history.revision() && m_captureObjects == objects
        && m_captureVisibility == m_visibilityRevision && m_captureLayer == m_layerModel.activeLayer)
        return m_capture;

    // Every layer's control points are in the view at once and each game mode has its own, so one mode and size is
    // shown, whichever the level was opened in: of those the active layer takes when it is visible, else of every
    // visible layer's, the largest with an ordered control point.
    std::vector<SupplyPoint> all;
    CaptureOverlay overlay;
    const std::vector<SupplyPoint> supply = supplyPoints();
    for (size_t i = 0; i < supply.size(); ++i)
        if (!isLayerHidden(supply[i].layer))
            all.push_back(supply[i]);
    std::string layer;
    if (m_layerModel.active())
    {
        const GameplayLayer* active = m_layerModel.layer(m_layerModel.activeLayer);
        if (active && isLayerHidden(active->id))
            active = 0;
        std::vector<SupplyPoint> chosen = largestOrderedMode(all, active, layer);
        if (chosen.empty() && active)
            chosen = largestOrderedMode(all, 0, layer);
        all.swap(chosen);
    }

    // By template: the loaded game mode can place a point elsewhere than its record, which then has no object.
    std::map<std::string, int> connected;
    std::vector<OverlayLink> links;
    std::vector<OverlayCircle> circles;
    overlayGeometry(links, circles);
    for (size_t i = 0; i < links.size(); ++i)
        if (links[i].kind == 0)
            if (IObject* const point = object(links[i].to))
                ++connected[lowered(point->getTemplate()->getName())];
    int unplaced = 0;
    overlay.layer = layer;
    std::vector<CapturePoint> points;
    for (size_t i = 0; i < all.size(); ++i)
    {
        size_t file = 0;
        std::string className;
        std::vector<LevelObjectFile::TemplateLine> lines;
        if (m_document->templateFile(all[i].name, file, className))
            lines = m_document->templateLines(file, all[i].name);
        CapturePoint point;
        point.name = all[i].name;
        point.supplyGroupId = all[i].group;
        point.capturable = valueOf(lines, "unabletochangeteam", 0) != 1;
        points.push_back(point);
        overlay.objects.push_back(all[i].object);
        overlay.places.push_back(all[i].position);
        unplaced += all[i].object ? 0 : 1;
        const int team = valueOf(lines, "team", 0);
        if (point.capturable || team < 1 || team > 2)
            continue;
        int& main = overlay.mains[team - 1];
        if (main < 0 || connected[lowered(all[i].name)] > connected[lowered(all[static_cast<size_t>(main)].name)])
            main = static_cast<int>(i);
    }
    overlay.plan = planCaptureRoutes(points);
    m_capture = overlay;
    m_captureCached = true;
    m_captureRevision = m_history.revision();
    m_captureObjects = objects;
    m_captureVisibility = m_visibilityRevision;
    m_captureLayer = m_layerModel.activeLayer;

    // The Output lists each finding once, not again after every edit.
    std::string report = std::to_string(unplaced);
    for (size_t i = 0; i < overlay.plan.notes.size(); ++i)
        report += overlay.plan.notes[i].text + "\n";
    if (report != m_captureReport)
    {
        m_captureReport = report;
        if (unplaced > 0)
            logLine(LogLevel::Info, "capture routes: %d flags stand elsewhere in the loaded game mode; the lines follow the editor's file", unplaced);
        for (size_t i = 0; i < overlay.plan.notes.size(); ++i)
            logLine(overlay.plan.notes[i].minor ? LogLevel::Info : LogLevel::Warning, "capture routes%s: %s",
                    layer.empty() ? "" : (" (" + layer + ")").c_str(), overlay.plan.notes[i].text.c_str());
        if (overlay.plan.notes.empty() && !overlay.plan.routes.empty())
            logLine(LogLevel::Info, "capture routes: nothing to remark");
    }
    return m_capture;
}

const CaptureRoute* EditSession::shownCaptureRoute()
{
    const std::vector<CaptureRoute>& routes = captureOverlay().plan.routes;
    for (size_t i = 0; i < routes.size(); ++i)
        if (routes[i].number == m_overlays.captureRoute)
            return &routes[i];
    return routes.empty() ? 0 : &routes[0];
}

int EditSession::nextCaptureRoute()
{
    const std::vector<CaptureRoute>& routes = captureOverlay().plan.routes;
    const CaptureRoute* const shown = shownCaptureRoute();
    return shown ? routes[(static_cast<size_t>(shown - &routes[0]) + 1) % routes.size()].number : 0;
}

} // namespace bf2editor
