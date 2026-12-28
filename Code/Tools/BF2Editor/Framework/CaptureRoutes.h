// Capture order and routes of control points, from their supply group ids.
// [CHOSEN, not recovered] A Project Reality rule: that mod's conquest scripts read the id as order, pick and route.
#ifndef BF2EDITOR_FRAMEWORK_CAPTUREROUTES_H
#define BF2EDITOR_FRAMEWORK_CAPTUREROUTES_H

#include "Framework/EditorConfig.h"

#include <string>
#include <vector>

namespace bf2editor
{

struct CaptureId
{
    int order = 0;      // from team 1's main, 0 for none
    int pick = 0;       // how many points of the same order and route a round keeps, 0 for all
    int route = 0;      // 0 is part of every route
};

// One digit for each number, or two when the id has five or six digits. A negative id has no order.
CaptureId parseCaptureId(int supplyGroupId);

struct CapturePoint
{
    std::string name;
    int         supplyGroupId = -1;
    bool        capturable = true;      // without "unable to change team"
};

// The points of one order in one route. A round keeps `keep` of them.
struct CaptureGroup
{
    int              order = 0;
    size_t           keep = 0;
    bool             shared = false;
    std::vector<int> points;            // indices of the given points
};

struct CaptureRoute
{
    int                       number = 0;   // 0 when the points have no route of their own
    std::vector<CaptureGroup> groups;       // by order
};

struct CaptureNote
{
    std::string      text;
    bool             minor = false;         // the round plays as intended all the same
    std::vector<int> points;
};

struct CapturePlan
{
    std::vector<CaptureRoute> routes;       // by number
    std::vector<int>          always;       // points both teams can take at any time
    std::vector<CaptureNote>  notes;
};

CapturePlan planCaptureRoutes(const std::vector<CapturePoint>& points);

} // namespace bf2editor

#endif // BF2EDITOR_FRAMEWORK_CAPTUREROUTES_H
