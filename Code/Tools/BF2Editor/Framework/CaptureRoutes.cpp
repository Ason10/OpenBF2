#include "Framework/EditorConfig.h"
#include "Framework/CaptureRoutes.h"

#include <algorithm>
#include <cstdlib>
#include <map>

namespace bf2editor
{

namespace
{

const int kAlwaysOrder = 99;

struct Members
{
    int              pick = 0;      // the last point's
    bool             mixed = false;
    std::vector<int> points;
};
typedef std::map<int, Members> OrderMap;

std::string routeName(int route)
{
    return route ? "route " + std::to_string(route) : std::string("the shared flags");
}

void addNote(CapturePlan& plan, const std::string& text, bool minor, const std::vector<int>& points)
{
    CaptureNote note;
    note.text = text;
    note.minor = minor;
    note.points = points;
    plan.notes.push_back(note);
}

CaptureRoute routeOf(int number, const OrderMap& shared, const OrderMap& own)
{
    OrderMap orders = own;
    orders.insert(shared.begin(), shared.end());    // the route's own points replace shared ones of the same order
    CaptureRoute route;
    route.number = number;
    for (OrderMap::const_iterator it = orders.begin(); it != orders.end(); ++it)
    {
        if (it->first == kAlwaysOrder)
            continue;
        const size_t count = it->second.points.size();
        const size_t pick = static_cast<size_t>(it->second.pick);
        CaptureGroup group;
        group.order = it->first;
        group.keep = pick == 0 || pick > count ? count : pick;
        group.shared = own.count(it->first) == 0;
        group.points = it->second.points;
        route.groups.push_back(group);
    }
    return route;
}

} // namespace

CaptureId parseCaptureId(int supplyGroupId)
{
    CaptureId id;
    if (supplyGroupId < 0)
        return id;
    std::string digits = std::to_string(supplyGroupId);
    if (digits.size() == 5)
        digits.insert(0, "0");
    const size_t length = digits.size() == 6 ? 2 : 1;
    int* const numbers[] = { &id.order, &id.pick, &id.route };
    for (size_t i = 0; i < 3 && i * length < digits.size(); ++i)
        *numbers[i] = std::atoi(digits.substr(i * length, length).c_str());
    return id;
}

CapturePlan planCaptureRoutes(const std::vector<CapturePoint>& points)
{
    CapturePlan plan;
    std::map<int, OrderMap> routes;
    std::vector<int> unordered;
    for (size_t i = 0; i < points.size(); ++i)
    {
        if (!points[i].capturable)
            continue;
        const int index = static_cast<int>(i);
        const CaptureId id = parseCaptureId(points[i].supplyGroupId);
        if (id.order < 1)
        {
            unordered.push_back(index);
            continue;
        }
        Members& members = routes[id.route][id.order];
        members.mixed = members.mixed || (!members.points.empty() && members.pick != id.pick);
        members.pick = id.pick;
        members.points.push_back(index);
        if (id.order == kAlwaysOrder)
            plan.always.push_back(index);
    }
    if (routes.empty())
        return plan;            // no point has an order: the level does not use routes

    for (size_t i = 0; i < unordered.size(); ++i)
        addNote(plan, points[unordered[i]].name + " can be taken but has no order, so the game leaves it out", false,
                std::vector<int>(1, unordered[i]));
    for (std::map<int, OrderMap>::const_iterator r = routes.begin(); r != routes.end(); ++r)
        for (OrderMap::const_iterator o = r->second.begin(); o != r->second.end(); ++o)
        {
            const std::string where = "order " + std::to_string(o->first) + " of " + routeName(r->first);
            if (o->second.mixed)
                addNote(plan, where + ": the flags have different pick numbers, only one of them counts", false, o->second.points);
            if (o->second.pick > static_cast<int>(o->second.points.size()))
                addNote(plan, where + ": the pick number is " + std::to_string(o->second.pick) + " but there are only "
                            + std::to_string(o->second.points.size()) + " flags", false, o->second.points);
        }

    const OrderMap shared = routes[0];
    routes.erase(0);
    if (routes.empty())
        routes[0];
    for (std::map<int, OrderMap>::const_iterator r = routes.begin(); r != routes.end(); ++r)
    {
        const CaptureRoute route = routeOf(r->first, shared, r->second);
        for (OrderMap::const_iterator s = shared.begin(); s != shared.end(); ++s)
        {
            const std::string order = std::to_string(s->first);
            if (r->second.count(s->first))
                addNote(plan, "order " + order + " is used by a shared flag and by " + routeName(r->first)
                            + ": the shared one is left out when that route is played", false, s->second.points);
            else if (r->first && s->second.points.size() > 1)
                addNote(plan, "order " + order + " has several shared flags and no flag in " + routeName(r->first)
                            + ": the game's script stops with an error when that route is played", false, s->second.points);
        }
        for (size_t i = 1; i < route.groups.size(); ++i)
            if (route.groups[i].order != route.groups[i - 1].order + 1)
                addNote(plan, routeName(r->first) + " goes from order " + std::to_string(route.groups[i - 1].order) + " to "
                            + std::to_string(route.groups[i].order) + "; the numbers between are not used", true,
                        route.groups[i].points);
        if (!route.groups.empty())
            plan.routes.push_back(route);
    }
    return plan;
}

} // namespace bf2editor
