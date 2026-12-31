// Code/Tools/BF2Editor/App/CollisionView.h
//
// Draws the collision meshes of the objects near the camera over the level, coloured by material (the original editor's
// Render > Toggle Draw Collision Meshes). Its engine draws them with DebugXMesh, which this renderer does not have, so
// the editor draws them itself on the renderer's device, inside renderFrame's scene. Editor-only code (D3).
#ifndef BF2EDITOR_APP_COLLISIONVIEW_H
#define BF2EDITOR_APP_COLLISIONVIEW_H

#include "Framework/EditorConfig.h"

#include "Math/Mat4.h"
#include "Math/Vec3.h"

#include <map>

struct IDirect3DDevice9;
struct IDirect3DVertexBuffer9;

namespace dice { namespace hfe {
namespace dx9rend { class IRenderView; }
namespace world { class CollisionMeshTemplate; class IObject; }
} }

namespace bf2editor
{

class CollisionView
{
public:
    explicit CollisionView(IDirect3DDevice9* device);
    ~CollisionView();

    // Before renderFrame: the layer the next frame draws (0 decal, 1 physic, 2 soldier, 3 AI; less than 0 draws none)
    // of the objects within `distance` metres of the camera, and the view it is drawn in.
    void arm(int layer, float distance, dice::hfe::dx9rend::IRenderView* view);
    // Inside the scene, after the world: draws once for each arm().
    void draw();

private:
    CollisionView(const CollisionView&);
    CollisionView& operator=(const CollisionView&);

    // One mesh's triangles, with the faces and vertices they were made of.
    struct Triangles
    {
        const void*             faces;
        const void*             vertices;
        unsigned                count;
        IDirect3DVertexBuffer9* buffer;
    };

    void setDrawState();
    void drawObject(dice::hfe::world::IObject* object);
    const Triangles& trianglesOf(const dice::hfe::world::CollisionMeshTemplate& mesh);
    void release();

    IDirect3DDevice9* m_device;
    int               m_layer;
    float             m_distance;
    bool              m_armed;
    dice::hfe::Mat4   m_worldToView;
    dice::hfe::Mat4   m_projection;
    dice::hfe::Vec3   m_centre;
    std::map<const dice::hfe::world::CollisionMeshTemplate*, Triangles> m_triangles;    // of m_layer
};

} // namespace bf2editor

#endif // BF2EDITOR_APP_COLLISIONVIEW_H
