// The heights a road's footprint gives the terrain samples under it, computed from the footprint's triangles.
// [CHOSEN, not recovered] Editor-only: the game flavours project the footprint through a render target instead.
#ifndef BF2_GEOM_ROADFOOTPRINTHEIGHTS_H
#define BF2_GEOM_ROADFOOTPRINTHEIGHTS_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <utility>
#include <vector>

namespace dice {
namespace hfe {

struct FootprintPoint
{
    float x;
    float y;
    float z;
};

// Terrain sample (x, z), in samples from the world's centre, to the footprint's height there in metres.
typedef std::map<std::pair<int, int>, float> FootprintHeights;

// The height at (x, z) of the plane through a triangle, and whether the point lies within the triangle seen from above.
// False for a triangle that is a line or a point from above.
inline bool footprintPlaneHeight(const FootprintPoint& a, const FootprintPoint& b, const FootprintPoint& c, double x,
                                 double z, double& height, bool& inside)
{
    const double area = (double(b.x) - a.x) * (double(c.z) - a.z) - (double(c.x) - a.x) * (double(b.z) - a.z);
    if (std::fabs(area) < 1e-9)
        return false;
    const double toB = ((x - a.x) * (double(c.z) - a.z) - (double(c.x) - a.x) * (z - a.z)) / area;
    const double toC = ((double(b.x) - a.x) * (z - a.z) - (x - a.x) * (double(b.z) - a.z)) / area;
    const double kEdge = -1e-6;
    inside = toB >= kEdge && toC >= kEdge && toB + toC <= 1.0 - kEdge;
    height = a.y + toB * (double(b.y) - a.y) + toC * (double(c.y) - a.y);
    return true;
}

// The samples of a terrain with `spacing` metres between samples that the footprint covers: every sample nearest to a
// whole-metre point within the footprint. A sample within the footprint takes the height exactly there. One just outside
// takes the nearest covering triangle's plane, kept within that triangle's lowest and highest corner. Where triangles
// overlap the later one counts. `indices` lists triangles by three; when it is empty the points are a triangle strip.
inline FootprintHeights roadFootprintHeights(const std::vector<FootprintPoint>& points, const std::vector<int>& indices,
                                             float spacing)
{
    FootprintHeights within;
    FootprintHeights beside;
    const size_t triangles = !indices.empty() ? indices.size() / 3 : points.size() < 3 ? 0 : points.size() - 2;
    for (size_t t = 0; t < triangles; ++t)
    {
        const FootprintPoint& a = points[indices.empty() ? t : static_cast<size_t>(indices[3 * t])];
        const FootprintPoint& b = points[indices.empty() ? t + 1 : static_cast<size_t>(indices[3 * t + 1])];
        const FootprintPoint& c = points[indices.empty() ? t + 2 : static_cast<size_t>(indices[3 * t + 2])];
        const double lowest = (std::min)(a.y, (std::min)(b.y, c.y));
        const double highest = (std::max)(a.y, (std::max)(b.y, c.y));
        // Visits the points at whole multiples of `step` metres within the triangle, with their height.
        const auto visit = [&](double step, FootprintHeights& heights, bool toNearestSample) {
            const int x0 = static_cast<int>(std::ceil((std::min)(a.x, (std::min)(b.x, c.x)) / step));
            const int x1 = static_cast<int>(std::floor((std::max)(a.x, (std::max)(b.x, c.x)) / step));
            const int z0 = static_cast<int>(std::ceil((std::min)(a.z, (std::min)(b.z, c.z)) / step));
            const int z1 = static_cast<int>(std::floor((std::max)(a.z, (std::max)(b.z, c.z)) / step));
            for (int z = z0; z <= z1; ++z)
            {
                for (int x = x0; x <= x1; ++x)
                {
                    double height = 0.0;
                    bool inside = false;
                    if (!footprintPlaneHeight(a, b, c, x * step, z * step, height, inside) || !inside)
                        continue;
                    std::pair<int, int> sample(x, z);
                    if (toNearestSample)
                    {
                        sample.first = static_cast<int>(std::floor(x * step / spacing + 0.5));
                        sample.second = static_cast<int>(std::floor(z * step / spacing + 0.5));
                        footprintPlaneHeight(a, b, c, sample.first * double(spacing), sample.second * double(spacing),
                                             height, inside);
                        height = (std::max)(lowest, (std::min)(highest, height));
                    }
                    heights[sample] = static_cast<float>(height);
                }
            }
        };
        visit(spacing, within, false);
        if (spacing != 1.0f)
            visit(1.0, beside, true);
    }
    within.insert(beside.begin(), beside.end());        // a sample within the footprint keeps its own height
    return within;
}

} // namespace hfe
} // namespace dice

#endif // BF2_GEOM_ROADFOOTPRINTHEIGHTS_H
