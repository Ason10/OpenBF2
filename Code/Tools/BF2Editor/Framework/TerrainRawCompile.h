// Compiles the edited terrain into terraindata.raw (version 0x1A) the way the retail editor's terrain save writes it.
// Per patch: the header (grid place, the height range of its (patchSize + 1)^2 vertices, the bounding sphere of
// those points), the vertices (base-grid code, height in heightmap units, two geomorph deltas, packed normal) and the
// detail layers - a cell's two triangles where the layer's weight map is non-zero within two texels of the cell, a
// triangle dropped when all its corners lie more than 3 m under the sea level, and a seventh record with the triangles
// that touch the sea; each record's triangles in quadtree order with its LOD records. Then the surrounding sectors
// (heights and normals over the stepped side or corner grid as the game places them, the height range and bounding
// sphere of the full grid) and the culler (a quadtree over the map: squares, neighbours, height ranges, flags). The
// rest of the header, the terrain LOD block and the vertex format come from a template: the level's current file.
// With `heightBefore` everything the edits do not reach stays as the template has it [CHOSEN, not recovered: the retail
// save rebuilds the whole file].
// Engine-independent: heights come through a callback. Editor-only code.
#ifndef BF2EDITOR_FRAMEWORK_TERRAINRAWCOMPILE_H
#define BF2EDITOR_FRAMEWORK_TERRAINRAWCOMPILE_H

#include "Framework/EditorConfig.h"
#include "Framework/TerrainRawFile.h"

#include <functional>
#include <string>
#include <vector>

namespace bf2editor
{

struct TerrainCompileSource
{
    // The terrain height in world units at world (x, z): the level's heightmap cluster, which answers for the
    // primary map and for the surrounding heightmaps. As precise as the source has it: the retail editor's x87 code
    // keeps the cluster's height unrounded (a heightmap value times its vertical scale), and the geomorph deltas are
    // computed from that; everything else rounds it to a float.
    std::function<double(float x, float z)> height;
    // The sea level the deep-water rule and the water record compare with (the cluster's sea water level).
    float seaWaterLevel = 0.0f;
    // The vertical scales to write, and the unit of the heights written; 0 keeps the template's. `heightBefore` answers in
    // the template's.
    float primaryScaleY = 0.0f;
    float secondaryScaleY = 0.0f;
    // The primary heightmap's columns (patchCount * patchSize + 1); 0 takes that from the template.
    int heightmapSize = 0;
    // Patch p's (file order) weight map for layer 0..5: weightSize^2 bytes, texel (x, z) at x + weightSize * z;
    // null when the patch has no such map (no weight anywhere).
    std::function<const unsigned char*(int patch, int layer)> weights;
    int weightSize = 512;
    // The heights and the sea level before the edits, as `height` and `seaWaterLevel` answered then. When set, only what
    // they change is written over the template [CHOSEN, not recovered]: vertices, bounds, surrounding sectors and culler
    // nodes that come out the same keep the template's bytes and quadtree depth, and a cell that was not painted keeps its
    // ground - the weight maps are asked only for cells the template draws no ground in. A level's weight maps can hold
    // less ground than its compiled file. The painted cells are those of the patches `painted` names whose weights within
    // two texels differ from `weightsBefore`, which answers as `weights` did before the paint; without it, all of them. Its
    // answers hold until it is asked for another patch.
    std::function<double(float x, float z)> heightBefore;
    float seaWaterLevelBefore = 0.0f;
    std::function<bool(int patch)> painted;
    std::function<const unsigned char*(int patch, int layer)> weightsBefore;
    // The surrounding sectors to write, slots 0..7 in ascending order (the sectors whose heightmap exists).
    std::vector<int> ringSlots;
    // When set, the header's detail textures and far terrain values are replaced (the ground properties).
    bool replaceDetailTextures = false;
    std::vector<TerrainRawDetailTexture> detailTextures;
    bool replaceFar = false;
    float farSideTiling[2] = { 0.0f, 0.0f };
    float farTopTilingHi = 0.0f;
    float farTopTilingLow = 0.0f;
    float farYOffset = 0.0f;
};

// Builds `out` from `templ` and `source`. False with `error` when the template is not a grid the compile handles
// (patch size 128, a square patch grid) or a callback is missing.
bool compileTerrainRaw(const TerrainRawFile& templ, const TerrainCompileSource& source, TerrainRawFile& out,
                       std::string& error);

// Where a compiled terrain's primary heights differ from `height` (world units at world x, z) by more than `tolerance`
// metres. The map's last row and column are left out: the retail save stores them in a way of its own.
struct TerrainHeightGap
{
    size_t points = 0;
    size_t patches = 0;
    float  largest = 0.0f;
};
TerrainHeightGap compareTerrainHeights(const TerrainRawFile& file, const std::function<double(float x, float z)>& height,
                                       float tolerance);

struct DdsImage;
// The squares of 8 by 8 texels in which a game detail map's weights are not those of the editor detail map it is made from
// (halved), by more than its compression explains; `game` null counts the painted squares.
size_t countChangedPaint(const DdsImage& editor, const DdsImage* game);

// The cells `before` draws ground in and `after` leaves empty, without those wholly more than 3 m under `seaLevel`, which the
// compile never draws: a whole compile leaves a cell empty where no detail map has weight.
size_t countEmptiedCells(const TerrainRawFile& before, const TerrainRawFile& after, float seaLevel);

// One patch layer's records from its triangles (indices into the (patchSize + 1)^2 vertices, in the writer's scan
// order: cells row by row, per cell (a, b, c) then (c, b, d)): the triangles reordered into the quadtree (each node's
// triangles that fit a child quadrant moved to the front, children recursing down to squares of patchSize / 8
// cells, or of `leaf` when given) and the LOD records in level order from the root, six words each, `recordCount` of them.
void orderLayerTriangles(std::vector<unsigned short>& indices, int patchSize, int recordCount,
                         std::vector<unsigned>& lodWords, int leaf = 0);

// The normal packing of a vertex: 0xFF000000 | x << 16 | y << 8 | z, each component as (int)(c * 127) + 127.
unsigned packTerrainNormal(float x, float y, float z);

} // namespace bf2editor

#endif // BF2EDITOR_FRAMEWORK_TERRAINRAWCOMPILE_H
