// Code/Tools/BF2Editor/App/VisibleShapes.h

// Which placed object the view shows under a ray: the triangles of the static and bundled meshes an object and its
// children draw, with holes where an alpha-tested texture is see-through. The meshes and those textures are read
// through the engine's file manager the first time a ray needs them, and kept. Editor-only code (D3).
#ifndef BF2EDITOR_APP_VISIBLESHAPES_H
#define BF2EDITOR_APP_VISIBLESHAPES_H

#include "Framework/EditorConfig.h"
#include "Framework/VisibleMesh.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace dice { namespace hfe { namespace world { class IObject; } } }

namespace bf2editor
{

class VisibleShapes : private VisibleMesh::ISurface
{
public:
    enum class Answer
    {
        NothingShown,   // the object draws no mesh this can read
        Miss,
        Hit
    };
    // The nearest point before `reach` where the ray (a unit direction) meets what the object draws.
    Answer meets(dice::hfe::world::IObject* object, const float origin[3], const float direction[3], float reach,
                 float& distance);

    // The bounds of the meshes the object draws, in its own space, as the renderer has them. False when it draws none,
    // or a mesh whose parts move with child objects (such a file holds no bounds of the whole).
    static bool bounds(dice::hfe::world::IObject* object, float minimum[3], float maximum[3]);

    // Whether the object is a compiled road, whose bounds span far more ground than the road covers.
    static bool isRoad(dice::hfe::world::IObject* object);

    // The instance flag behind Object.geometry.GenerateLightmapForThisInstance. Only a static mesh keeps one; false for
    // an object without.
    static bool lightmapFlag(dice::hfe::world::IObject* object, bool& on);

    // Which of its mesh's geometries (whole, wreck, ...) the object shows, of how many; false without a loaded mesh.
    // Only the view changes: no file keeps the number.
    static bool subGeometry(dice::hfe::world::IObject* object, int& shown, int& count);
    static void showSubGeometry(dice::hfe::world::IObject* object, int number);

    // Forgets what was read, for files that changed on disk.
    void clear();

private:
    // A texture's alpha, row by row; empty when the texture could not be read.
    struct AlphaMap
    {
        int                        width = 0;
        int                        height = 0;
        std::vector<unsigned char> alpha;
    };
    virtual bool shows(const VisibleMesh::Material& material, float u, float v);
    const VisibleMesh* mesh(const std::string& path, bool bundled);

    std::map<std::string, std::unique_ptr<VisibleMesh>> m_meshes;       // null: not readable
    std::map<std::string, AlphaMap>                     m_alphaMaps;
    std::string                                         m_meshPath;     // the mesh a ray is tested on
};

} // namespace bf2editor

#endif // BF2EDITOR_APP_VISIBLESHAPES_H
