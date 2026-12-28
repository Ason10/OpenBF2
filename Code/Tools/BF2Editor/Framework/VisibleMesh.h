// Code/Tools/BF2Editor/Framework/VisibleMesh.h

// The triangles of a .staticmesh or .bundledmesh as the view shows them, for picking: each geom's most detailed LOD,
// read from the file (the renderer keeps its copy in write-only buffers). The layout is the one Geom/MeshTemplate.cpp,
// StaticMeshTemplate.cpp and BundledMeshTemplate.cpp read. Engine-free (checked in bf2_editor_checks). Editor-only
// code (D3).
#ifndef BF2EDITOR_FRAMEWORK_VISIBLEMESH_H
#define BF2EDITOR_FRAMEWORK_VISIBLEMESH_H

#include "Framework/EditorConfig.h"

#include <string>
#include <vector>

namespace bf2editor
{

class VisibleMesh
{
public:
    struct Material
    {
        bool        alphaTested = false;    // drawn with holes where the texture's alpha is low
        std::string alphaMap;               // that texture, as the file names it
        std::vector<std::string> maps;      // every texture
    };
    struct Triangle
    {
        float    corners[3][3];
        float    uvs[3][2];                 // in the material's alpha map
        unsigned material;
        unsigned part;                      // the bundled mesh's part it moves with (0 for a static mesh)
    };
    struct Geom
    {
        std::vector<Material> materials;
        std::vector<Triangle> triangles;
    };
    // One part's ray in that part's space; `direction` need not be a unit vector.
    struct Ray
    {
        float origin[3];
        float direction[3];
    };
    // Whether the material shows at a texture position: asked of alpha-tested materials only.
    class ISurface
    {
    public:
        virtual ~ISurface() {}
        virtual bool shows(const Material& material, float u, float v) = 0;
    };

    // False with `error` for a file it cannot read; the mesh is then empty.
    bool read(const std::string& bytes, bool bundled, std::string& error);
    const std::vector<Geom>& geoms() const { return m_geoms; }

    // The nearest triangle of `geom` the ray meets before `reach`, in multiples of the direction. `rays` holds one ray
    // per part; triangles of further parts use the first. Opaque triangles count from their front only, as they are
    // drawn.
    bool meets(size_t geom, const std::vector<Ray>& rays, ISurface& surface, float reach, float& distance) const;

private:
    std::vector<Geom> m_geoms;
};

} // namespace bf2editor

#endif // BF2EDITOR_FRAMEWORK_VISIBLEMESH_H
