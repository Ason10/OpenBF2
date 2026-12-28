// [CHOSEN, not recovered] The original editor has no such overlay.
#include "Framework/EditorConfig.h"
#include "App/CaptureRouteView.h"

#include "App/EditSession.h"
#include "App/ImGuiHost.h"
#include "App/ShortcutKeys.h"

#include "Game/Objects/IObject.h"

#include "imgui.h"

#include <cfloat>
#include <cmath>
#include <set>
#include <string>
#include <vector>

namespace bf2editor
{

namespace
{

using dice::hfe::Mat4;
using dice::hfe::Vec3;
using dice::hfe::world::IObject;

const float kLift = 3.0f;           // metres over the flags' feet
const float kLaneWidth = 3.0f;      // pixels between routes that share a stretch
const float kHoverPixels = 14.0f;
const float kNearest = 0.05f;       // of the clip distance

struct Clip
{
    float x, y, w;
};

class View
{
public:
    View(const float viewProjection[16], ImDrawList* list)
        : m_matrix(viewProjection), m_size(ImGui::GetIO().DisplaySize), m_list(list) {}

    bool point(const Vec3& p, ImVec2& out) const
    {
        const Clip c = clip(p);
        if (c.w < kNearest)
            return false;
        out = pixel(c);
        return true;
    }

    // The part of a-b before the camera, moved sideways by `lane` pixels.
    void line(const Vec3& a, const Vec3& b, ImU32 colour, float width, float lane) const
    {
        Clip p = clip(a), q = clip(b);
        if (p.w < kNearest && q.w < kNearest)
            return;
        if (p.w < kNearest)
            p = cut(p, q);
        else if (q.w < kNearest)
            q = cut(q, p);
        ImVec2 s = pixel(p), t = pixel(q);
        const float dx = t.x - s.x, dy = t.y - s.y, length = std::sqrt(dx * dx + dy * dy);
        if (length < 1.0f)
            return;
        const ImVec2 side(-dy / length * lane, dx / length * lane);
        s = ImVec2(s.x + side.x, s.y + side.y);
        t = ImVec2(t.x + side.x, t.y + side.y);
        m_list->AddLine(s, t, IM_COL32(0, 0, 0, 110), width + 1.5f);
        m_list->AddLine(s, t, colour, width);
    }

    void text(const ImVec2& at, ImU32 colour, const std::string& words) const
    {
        m_list->AddText(ImVec2(at.x + 1.0f, at.y + 1.0f), IM_COL32(0, 0, 0, 200), words.c_str());
        m_list->AddText(at, colour, words.c_str());
    }

    ImDrawList* list() const { return m_list; }

private:
    Clip clip(const Vec3& p) const
    {
        const float* m = m_matrix;
        const Clip c = { p.x * m[0] + p.y * m[4] + p.z * m[8] + m[12], p.x * m[1] + p.y * m[5] + p.z * m[9] + m[13],
                         p.x * m[3] + p.y * m[7] + p.z * m[11] + m[15] };
        return c;
    }
    static Clip cut(const Clip& behind, const Clip& before)
    {
        const float t = (kNearest - behind.w) / (before.w - behind.w);
        const Clip c = { behind.x + (before.x - behind.x) * t, behind.y + (before.y - behind.y) * t, kNearest };
        return c;
    }
    ImVec2 pixel(const Clip& c) const
    {
        return ImVec2((c.x / c.w * 0.5f + 0.5f) * m_size.x, (0.5f - c.y / c.w * 0.5f) * m_size.y);
    }

    const float* m_matrix;
    ImVec2       m_size;
    ImDrawList*  m_list;
};

// Hues away from the yellow of the spawners' lines and the red, blue and white of the supply lines.
ImU32 routeColour(size_t index)
{
    static const float kHues[] = { 0.36f, 0.86f, 0.49f, 0.08f, 0.75f, 0.25f };
    const size_t count = sizeof(kHues) / sizeof(kHues[0]);
    float r, g, b;
    ImGui::ColorConvertHSVtoRGB(kHues[index % count], 0.75f, index % (2 * count) < count ? 1.0f : 0.65f, r, g, b);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(r, g, b, 0.9f));
}

bool among(const std::vector<int>& points, int point)
{
    for (size_t i = 0; i < points.size(); ++i)
        if (points[i] == point)
            return true;
    return false;
}

} // namespace

void drawCaptureRoutes(EditSession& session, const float viewProjection[16], const ImVec2& viewPos)
{
    const EditSession::OverlayOptions& options = session.overlays();
    if (options.captureRoutes == 0)
        return;
    const EditSession::CaptureOverlay& overlay = session.captureOverlay();
    const std::vector<CaptureRoute>& routes = overlay.plan.routes;
    const View view(viewProjection, ImGui::GetBackgroundDrawList());
    const ImU32 white = IM_COL32(240, 240, 240, 255);
    const ImVec2 corner(viewPos.x + 10.0f, viewPos.y + 8.0f);
    if (routes.empty())
    {
        view.text(corner, white, "Capture routes: no visible layer has flags with an order");
        return;
    }

    std::vector<Vec3> at(overlay.objects.size());
    for (size_t i = 0; i < at.size(); ++i)
    {
        if (!overlay.objects[i])
        {
            at[i].x = overlay.places[i][0];
            at[i].y = overlay.places[i][1] + kLift;
            at[i].z = overlay.places[i][2];
            continue;
        }
        IObject* const object = EditSession::object(overlay.objects[i]);
        if (!object)
            return;             // deleted this frame; the next one reads the level again
        const Mat4& m = object->getAbsoluteTransformation();
        at[i].x = m.m[12];
        at[i].y = m.m[13] + kLift;
        at[i].z = m.m[14];
    }

    const bool all = options.captureRoutes == 2;
    const CaptureRoute* const one = session.shownCaptureRoute();
    std::set<int> shown(overlay.plan.always.begin(), overlay.plan.always.end());
    for (size_t r = 0; r < routes.size(); ++r)
    {
        const CaptureRoute& route = routes[r];
        if (!all && &route != one)
            continue;
        const ImU32 colour = routeColour(r);
        const float lane = all ? (static_cast<float>(r) - static_cast<float>(routes.size() - 1) * 0.5f) * kLaneWidth : 0.0f;
        std::vector<Vec3> stops;
        for (size_t g = 0; g < route.groups.size(); ++g)
        {
            const std::vector<int>& points = route.groups[g].points;
            Vec3 middle;
            middle.x = middle.y = middle.z = 0.0f;
            for (size_t i = 0; i < points.size(); ++i)
            {
                const Vec3& p = at[static_cast<size_t>(points[i])];
                middle.x += p.x / static_cast<float>(points.size());
                middle.y += p.y / static_cast<float>(points.size());
                middle.z += p.z / static_cast<float>(points.size());
                shown.insert(points[i]);
            }
            for (size_t i = 0; points.size() > 1 && i < points.size(); ++i)
                view.line(middle, at[static_cast<size_t>(points[i])], (colour & 0x00FFFFFFu) | (110u << IM_COL32_A_SHIFT), 1.0f, lane);
            stops.push_back(middle);
        }
        if (overlay.mains[0] >= 0)
            stops.insert(stops.begin(), at[static_cast<size_t>(overlay.mains[0])]);
        if (overlay.mains[1] >= 0)
            stops.push_back(at[static_cast<size_t>(overlay.mains[1])]);
        for (size_t i = 1; i < stops.size(); ++i)
            view.line(stops[i - 1], stops[i], colour, 1.5f, lane);
    }

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    int hovered = -1;
    float best = kHoverPixels;
    for (std::set<int>::const_iterator it = shown.begin(); it != shown.end(); ++it)
    {
        ImVec2 p;
        if (pointerOverUi() || !view.point(at[static_cast<size_t>(*it)], p))
            continue;
        const float dx = p.x - mouse.x, dy = p.y - mouse.y, d = std::sqrt(dx * dx + dy * dy);
        if (d < best)
        {
            best = d;
            hovered = *it;
        }
    }
    for (std::set<int>::const_iterator it = shown.begin(); it != shown.end(); ++it)
    {
        const int point = *it;
        ImVec2 p;
        if (!view.point(at[static_cast<size_t>(point)], p))
            continue;
        const bool detail = point == hovered || session.selection().contains(overlay.objects[static_cast<size_t>(point)]);
        std::string label, cluster;
        ImU32 colour = white;
        bool shared = among(overlay.plan.always, point);
        if (shared)
            label = "always";
        for (size_t r = 0; r < routes.size(); ++r)
            for (size_t g = 0; g < routes[r].groups.size(); ++g)
            {
                const CaptureGroup& group = routes[r].groups[g];
                if (!among(group.points, point))
                    continue;
                shared = group.shared;
                colour = shared ? white : routeColour(r);
                label = std::to_string(group.order);
                if (!shared)
                    label += " R" + std::to_string(routes[r].number);
                if (group.keep < group.points.size())
                    cluster = std::to_string(group.keep) + " of " + std::to_string(group.points.size()) + " is played";
            }
        if (shared)
            view.list()->AddCircle(p, 6.0f, white, 20, 1.5f);
        else
            view.list()->AddCircleFilled(p, 3.5f, colour, 12);
        ImVec2 line(p.x + 9.0f, p.y - 7.0f);
        view.text(line, colour, label);
        if (!detail)
            continue;
        const float step = ImGui::GetTextLineHeight();
        if (!cluster.empty())
            view.text(ImVec2(line.x, line.y += step), colour, cluster);
        for (size_t n = 0; n < overlay.plan.notes.size(); ++n)
            if (among(overlay.plan.notes[n].points, point))
                view.text(ImVec2(line.x, line.y += step), overlay.plan.notes[n].minor ? white : IM_COL32(255, 190, 90, 255),
                          overlay.plan.notes[n].text);
    }

    const std::string layer = overlay.layer.empty() ? std::string() : " (" + overlay.layer + ")";
    if (all)
    {
        view.text(corner, white, "Capture routes" + layer);
        for (size_t r = 0; r < routes.size(); ++r)
            view.text(ImVec2(corner.x, corner.y + ImGui::GetTextLineHeight() * static_cast<float>(r + 1)), routeColour(r),
                      routes[r].number ? "Route " + std::to_string(routes[r].number) : std::string("One order for everyone"));
        return;
    }
    const size_t index = static_cast<size_t>(one - &routes[0]);
    std::string title = one->number ? "Capture route " + std::to_string(one->number) : std::string("Capture order");
    title += layer;
    const std::string key = shortcuts().display("view.nextCaptureRoute");
    if (routes.size() > 1)
        title += ", " + std::to_string(index + 1) + " of " + std::to_string(routes.size()) + (key.empty() ? "" : ". Next: " + key);
    view.text(corner, routeColour(index), title);
}

} // namespace bf2editor
