// Loads TerrainEditable from the editor branch of Terrain.con so height edits rebuild visible patches.
// [CHOSEN] Retains the compiled terrain because undergrowth holds a raw pointer to it.
// Stages terrain textures before init, which may write missing detail maps; opening leaves the level untouched.
// Unsupported far-tiling settings are reported. Requires the editor RendDX9 image.
#ifndef BF2EDITOR_APP_EDITABLETERRAIN_H
#define BF2EDITOR_APP_EDITABLETERRAIN_H

#include "Framework/EditorConfig.h"

#include "App/TerrainEditing.h"
#include "Framework/GroundPropertiesFile.h"
#include "Framework/OvergrowthScript.h"

#include <set>
#include <string>
#include <utility>
#include <vector>

namespace dice { namespace hfe { namespace geom { class ITerrainEditable; } } }
namespace dice { namespace hfe { namespace world { class IHeightmap; } } }

namespace bf2editor
{

class EditorLevel;
class RoadNetwork;

class EditableTerrain
{
public:
    // After the level loaded: Terrain.con's editor branch run against the renderer's TerrainEditable. False with
    // `report` saying why (the compiled terrain then stays).
    bool open(EditorLevel& level, std::string& report);
    bool active() const { return m_editable != 0; }
    dice::hfe::geom::ITerrainEditable* editable() const { return m_editable; }
    // The look: 0 colormap and lightmap, 1 grid, 2 topographic grid, 3 detail layers, 4 undergrowth overlay, 5 overgrowth,
    // 6 overgrowth shadow, 7 base pass, 8 the materials of the painted layers and roads, 9 the ground hemi map.
    bool setTechnique(int technique, std::string& error);
    int technique() const;
    // The Materialmap view shows the detail layers changed since the last call.
    void refreshMaterialView();
    // "TerrainEditable, patch size 128, technique 0, ..." or why there is none.
    std::string describe() const;
    // The staging folder the patch textures were read from (empty before open).
    const std::string& stagingRoot() const { return m_staging; }

    // Painting, as the retail TerrainEditor plugin's mode 7 did it: one
    // TerrainEditable call per tick - the detail layer (paintDetail), the colour (paintColor, or paintColorFromTexture
    // from the layer's colour texture), or both; the other button erases (detail with the negative amount, colour
    // always through the texture slot, as retail). amount = (int)(strength * 2.55). The renderer quarters `radius`
    // (TerrainEditable R2), which is why retail drew its cursor at a quarter of the brush.
    bool paint(const TerrainBrushSettings& brush, float x, float z, float radius, bool secondary, std::string& error);
    // Merge (retail TerrainEditor.MergeEditableAndStatic: commitDetailLayers / commitColorMapEdits) and Clear
    // (ClearEditable: revertDetailLayers / clearColorMapEdits), for the maps the paint mode names. The detail maps the
    // save writes hold unmerged strokes, so clearing them marks their patches changed again; the save commits colour
    // strokes into the colormap, which a later clear no longer reaches.
    bool mergeEdits(TerrainPaintMode mode, std::string& result);
    bool clearEdits(TerrainPaintMode mode, std::string& result);
    // The retail Terrain editor's imports: one TGA picture of the whole primary terrain, north at the top [CHOSEN], its
    // sides a multiple of the patch count. Detail layers (first = 0: layers 0 to 2 replaced; first = 3 to 5: that layer
    // added): blue, green and red hold the weights of the three layers. Colour: replaces the colormaps. `file` is a path
    // on disk; empty takes the level's own BaseDetailLayers.tga, DetailLayers345.tga or ColorMap.tga, as retail did. The
    // retail editor ran two external tools to cut the picture up; here it is cut in the staging folder.
    bool importDetailLayers(int first, const std::string& file, std::string& result);
    bool importColorMap(const std::string& file, std::string& result);
    // The primary terrain's detail maps (all six layers) or colormaps, kept as files in the staging folder so that an
    // import can be undone. Paint that was not merged is kept as merged paint.
    struct GroundMaps
    {
        bool                           detail = true;
        std::string                    folder;                 // empty: not kept yet
        std::set<std::pair<int, int> > painted;                // the patches painted since the last compile
        std::set<std::pair<int, int> > replaced;               // and those whose colormap an import replaced
        std::vector<bool>              covered;                // the squares detail strokes covered
        int                            compiles = 0;           // the compiles so far
    };
    bool keepMaps(GroundMaps& maps, std::string& error);
    bool restoreMaps(const GroundMaps& maps, std::string& error);
    // Painted since the open or the last saveMaps.
    bool painted() const { return m_painted; }

    // The texture drawn over the distant ground (retail's Set Low Detail Texture): a DDS file on disk, shown at once and
    // saved as the level's lowdetailtexture.dds. Each gets a number for showLowDetailTexture; 0 is the level's own.
    bool setLowDetailTexture(const std::string& file, std::string& result);
    bool showLowDetailTexture(int number, std::string& error);
    int  shownLowDetailTexture() const { return m_lowDetailShown; }
    // The chosen file's bytes until the level is saved; empty without a change, and when the level is to have none again.
    const std::string& lowDetailTexture() const { return m_lowDetailTexture; }
    bool lowDetailTextureChanged() const { return m_lowDetailShown != m_lowDetailSaved; }
    void markLowDetailTextureSaved() { m_lowDetailTexture.clear(); m_lowDetailSaved = m_lowDetailShown; }

    // The level's overgrowth (retail mode 9), through the renderer's Overgrowth rows: whether there is one to paint
    // (its rows answer only while the level has one, and its maps exist once its post-load ran with a path), its
    // materials as "name id" pairs, and one paint tick - Overgrowth.paintMaterial or paintShadowmap at world x, z with
    // a radius in metres; the other button erases (material 0, or shadow 0 [CHOSEN]: retail erased the material map
    // in either mode). A tick that repeats the previous command is not sent again (as retail). Not undoable: the maps
    // live in the renderer (as retail).
    bool overgrowthAvailable(std::string& why) const;
    static std::vector<std::pair<std::string, int> > materialPairs(const std::string& list);
    std::vector<std::pair<std::string, int> > overgrowthMaterials() const;
    bool paintOvergrowth(const TerrainBrushSettings& brush, float x, float z, float radius, bool secondary,
                         std::string& error);
    bool overgrowthPainted() const { return m_overgrowthPainted; }
    // Regenerates the overgrowth's plants from its maps (Overgrowth.generateAll with the editor generator on). The
    // renderer's writes, the maps it reads back and the atlas it builds go to the staging folder, so the level's own
    // files are unchanged; the atlas sources the level's OvergrowthAtlas.tai lists are staged first. Returns false
    // with `result` saying why.
    bool generateOvergrowth(std::string& result);
    // Regenerates and saves the overgrowth into the staging folder (generateAll, then Overgrowth.save, so the collision
    // script holds the regenerated plants) and lists the staged files to copy into the level as {staged path, path
    // relative to the level folder}: the data files always, the atlas only when the overgrowth's types changed.
    bool saveOvergrowth(std::vector<std::pair<std::string, std::string> >& files, std::string& result);
    void markOvergrowthSaved() { m_overgrowthPainted = false; }
    // Gives the renderer these settings, materials and types in place of its own, with an atlas of their textures, and
    // grows the plants again from the maps as they are painted. Writes to the staging folder only.
    bool applyOvergrowth(const OvergrowthScript& script, std::string& result);

    // Terrain lightmaps (the retail Compile > Generate Lightmaps, its terrain part): the renderer's generator traces
    // the primary patches and/or the ring patches (`lightmapGeneration.traceTerrain` after `terrain.drawPrimaryLightmaps`
    // / `drawSurroundingLightmaps`, the 2006 editor's bindings, which the editor's renderer binds) into the staging
    // folder the patches read their textures from, and the patches reload them. The two switches also gate the
    // terrain's draw, so they are put back after (retail left them as set). The generator's settings are the caller's.
    // `files` lists the lightmaps written, as {staged path, path relative to the level folder}.
    bool traceLightmaps(bool primary, bool surrounding, std::vector<std::pair<std::string, std::string> >& files,
                        std::string& result);

    // The painted maps written by the renderer into the staging folder (save flag 2: the editor detail maps; +0x18:
    // the edited colormaps); `files` gets each staged file under the level's Editor folder as {staged path, path
    // relative to the level folder}. Flag 2 also rebuilds the primary heightmap's material grid from the layers'
    // materials, which a stock level's layers lack (retail's save zeroed Karkand's): the grid is put back as it was, and
    // takes the changed materials of painted ground once the files are written (markMapsSaved) [CHOSEN].
    bool saveMaps(RoadNetwork& roads, std::vector<std::pair<std::string, std::string> >& files, std::string& error);
    void markMapsSaved();

    // The compiled terrain written into the staging folder under Levels/<level>/: terraindata.raw (Framework/
    // TerrainRawCompile: the level's file as the template, the heights and the sea level from the heightmap cluster, the
    // weights from the staged editor detail maps - saveMaps writes the painted ones -, the surrounding sectors whose
    // heightmap the cluster holds, the ground properties' layers and far terrain), and the game textures of the patches
    // painted since the last compile (Framework/TextureEncode): their detail maps from the editor detail maps, their
    // colormaps drawn from above by the renderer with their roads, and their low-detail maps from the editor detail maps
    // and the layers' low-detail types (Framework/TerrainLowDetail) - every patch's when a type changed since the level's maps were
    // built, none while the types are unknown. `files` gets each as {staged path, path relative to the level folder}.
    // Only what was edited since `saved` was marked saved changes in terraindata.raw, and only the painted places change in
    // a painted patch's textures. `warning` names the colormaps that were kept without the change.
    // `unused`: a new level's second detail maps no layer needs, by their path relative to the level folder, while they are
    // still the default ones it was made with; its first terrain save takes them away, as the retail editor's does.
    // The level's own files are not changed. False with `result` saying why.
    bool compileTerrain(const TerrainEditing& saved, RoadNetwork& roads,
                        std::vector<std::pair<std::string, std::string> >& files,
                        std::vector<std::string>& unused, std::string& result, std::string& warning);
    // The game's colormaps of the painted patches and of those under a changed road (RoadNetwork::changedRoadAreas), as the
    // retail save made them: each patch drawn from above from its editor colormap with the roads on it, built final. The
    // editor colormaps stay without roads. In a patch with a road the editor cannot draw (compiled, without an editable
    // road) the new paint goes into the level's own colormap beside the road; when that cannot be done it is kept, and
    // `warning` says so [CHOSEN, not recovered]. A patch without an editor colormap keeps the game's (retail). `first`: a
    // new level's first save, all patches whole. `files` as compileTerrain's.
    bool compileColormaps(RoadNetwork& roads, bool first, std::vector<std::pair<std::string, std::string> >& files,
                          std::string& result, std::string& warning);
    // While set, compileTerrain makes every patch again, as the retail save does, in place of what the edits reach. A patch
    // without an editor map of its own keeps its game textures: they are all there is to make them from. Until markCompiled.
    void setCompileAll(bool all) { m_compileAll = all; }
    bool compileAll() const { return m_compileAll; }
    // Compares the heightmap and the painted detail maps the level was opened with against the ground the game draws, for a
    // level another program changed. Logs both; answers what to tell the user, which is the heights only.
    std::string groundOutOfStep() const;
    // After the compiled files were copied into the level: the painted patches start over, and the level's low-detail
    // maps hold the current types.
    void markCompiled();

    // The ring of surrounding patches the renderer draws around the primary tile (retail's Show / Hide on the sector
    // grid: createSurroundingPatch / removeSurroundingPatch; the view only). x, z: the sector, -1..1, not 0, 0.
    bool setSectorShown(int x, int z, bool shown, std::string& result);
    bool sectorShown(int x, int z) const;

    // Ground properties (Editor/GroundProperties.con, the retail TerrainEditor plugin's file): read at open, else seeded
    // from the compiled terrain's layers (Framework/TerrainRawLayers; no stock level ships the file), and applied to
    // the renderer's six layer records (App/TerrainLayerRecords). A seeded level is not changed until a setting is.
    // When no layer has a low-detail type (the compiled file holds none), the types are recovered from the level's
    // compiled detail and low-detail maps [added].
    const GroundProperties& ground() const { return m_ground; }
    const std::string& groundSource() const { return m_groundSource; }
    bool groundChanged() const { return !(m_ground.layers == m_groundSaved.layers && m_ground.misc == m_groundSaved.misc); }
    void markGroundSaved() { m_groundSaved = m_ground; }
    // One setting of a layer (0..5) or of the terrain (`layer` -1), applied to the renderer; `result` says what was not.
    bool setGround(int layer, const std::string& name, const std::string& value, std::string& result);
    // A layer taken out of the file (undoing its creation); the renderer's record keeps its settings.
    bool removeGroundLayer(int layer, std::string& result);

private:
    // Cuts the picture into one texture of `size` per patch, where the renderer's import looks for them; `target` is the
    // path to give it. Answers the patches per side, 0 with `error`.
    int stageTiles(const std::string& file, const std::string& levelFile, int size, std::string& target,
                   std::string& error) const;
    // The base name of the game's colormaps; empty without one.
    std::string colormapBaseName() const;
    // The primary heightmap's sides in patches; 0 with `error` when it does not divide.
    int patchesPerSide(std::string& error) const;
    void loadGround(const std::string& levelPath, const std::vector<std::string>& lines);
    // The layers' low-detail types recovered from the level's game detail and low-detail maps (patchCount per side)
    // when they explain them closely; true when they were taken.
    bool recoverLowDetailTypes(unsigned patchCount);
    // Layer l's low-detail type in the ground properties, 0 without the layer.
    int lowDetailType(int layer) const;

    dice::hfe::geom::ITerrainEditable* m_editable = 0;
    std::string                        m_staging;
    std::string                        m_level;
    std::vector<std::string>           m_notApplied;   // editor-branch lines the editor could not apply
    std::vector<std::string>           m_baseNames;    // the four texture base names, as Terrain.con gives them
    std::string                        m_lightmapBase; // the lightmap one
    std::string                        m_lowDetailTexture;      // the chosen file, not saved yet
    bool                               m_lowDetailOwn = false;  // the level had one when it was opened
    int                                m_lowDetailTextures = 0; // files chosen, each staged under its own name
    int                                m_lowDetailShown = 0;    // the number of the one shown
    int                                m_lowDetailSaved = 0;    // and of the one the level's folder holds
    bool                               m_painted = false;
    bool                               m_overgrowthPainted = false;
    std::string                        m_lastOvergrowthCommand;
    bool                               m_sectorShown[8] = {};   // by ring slot
    std::set<std::pair<int, int> >     m_detailPainted;         // the patches (grid x, z) a detail stroke reached
    std::set<std::pair<int, int> >     m_colorPainted;          // and a colour stroke
    struct PaintArea { float x, z, radius; };
    // Before the detail layers change for the first time since a save: the materials they give the ground.
    void keepLayerMaterials();
    // Adds the squares whose middle lies in the circle (metres) to those the detail strokes covered.
    void coverSquares(float x, float z, float radius);
    // For each square of the ground, whether a detail stroke, an import, Clear or an undo reached it.
    std::vector<char> detailSquares(int sizeX, int sizeZ) const;
    // saveMaps' material file: the changed materials of painted ground in a staged copy, when there are any. `held` is
    // what the heightmap had before the renderer rebuilt its materials.
    bool stageMaterials(RoadNetwork& roads, dice::hfe::world::IHeightmap* heightmap, const std::vector<unsigned char>& held,
                        const std::string& levelPath, const std::string& materialFile,
                        std::vector<std::pair<std::string, std::string> >& files, std::string& error);
    std::vector<unsigned char>         m_layerMaterials;        // what keepLayerMaterials found; empty without a change
    std::vector<unsigned char>         m_firstLayerMaterials;   // the same before the level's first change, kept over saves
    std::vector<unsigned char>         m_firstMaterials;        // and the level's own materials then
    std::vector<unsigned char>         m_savedMaterials;        // the heightmap's once saveMaps' files are written; empty without a change
    std::vector<PaintArea>             m_detailAreas;           // the ground the detail strokes reached
    std::vector<bool>                  m_covered;               // the squares detail strokes covered since the open; empty without any
    std::vector<bool>                  m_mergedCovered;         // the same at the last merge (Clear goes back to it)
    std::vector<bool>                  m_savedCovered;          // and at the last save
    std::set<std::pair<int, int> >     m_detailReplaced;        // the patches whose whole detail layers changed
    std::vector<PaintArea>             m_colorAreas;            // the ground those colour strokes reached
    std::set<std::pair<int, int> >     m_colorReplaced;         // the patches whose whole colormap changed (an import)
    std::set<std::pair<int, int> >     m_materialStale;         // the patches whose Materialmap view is older than their layers
    std::set<std::pair<int, int> >     m_detailUnmerged;        // detail strokes not merged yet (Clear reverts them)
    int                                m_keptMaps = 0;          // GroundMaps folders made
    int                                m_compiles = 0;          // markCompiled calls
    bool                               m_compileAll = false;
    int                                m_editorColormaps = 0;   // patches given an editor colormap at open (paintable)
    GroundProperties                   m_ground;
    GroundProperties                   m_groundSaved;
    std::string                        m_groundSource;
    bool                               m_lowDetailTypesKnown = false;   // read from the file, recovered, or set
    int                                m_compiledLowDetailTypes[6] = {}; // the types the level's low-detail maps hold
};

} // namespace bf2editor

#endif // BF2EDITOR_APP_EDITABLETERRAIN_H
