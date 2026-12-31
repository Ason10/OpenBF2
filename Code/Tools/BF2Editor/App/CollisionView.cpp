// Code/Tools/BF2Editor/App/CollisionView.cpp - see CollisionView.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/CollisionView.h"

#include "Game/Objects/ObjectLayoutAccess.h"
#include "Physics/CollisionMeshTemplate.h"
#include "Physics/ICollisionMesh.h"
#include "RendMisc/IRenderView.h"
#include "Scene/Object/ObjectManager.h"
#include "Scene/Object/ObjectPredicator.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include <d3d9.h>

using namespace dice::hfe;
using namespace dice::hfe::world;

namespace bf2editor
{

namespace
{

const float kDrawDistance = 200.0f;                 // CollisionManager's own
const unsigned int kDrawnObjects = 0x01000100u;     // the objects CollisionManager::drawDebugCollisionMeshes asks for
const int kGeometry = 0;                            // the whole object, not its wreck

struct Vertex
{
    Vec3     position;
    D3DCOLOR color;
};
const DWORD kVertexFormat = D3DFVF_XYZ | D3DFVF_DIFFUSE;

// The engine's colours of a debug mesh, by material (Physics/CollisionMeshTemplate.cpp, collisionDebugColors).
const float kMaterialColors[10][3] = {
    { .66f, .66f, .185f }, { .185f, .66f, .185f }, { .185f, .185f, .66f }, { .185f, .66f, .66f },
    { .66f, .185f, .185f }, { .66f, .66f, .66f }, { .66f, .185f, .66f }, { .185f, .185f, .185f },
    { 1.f, 1.f, 1.f }, { 0.f, 0.f, 0.f }
};

Vec3 minus(const Vec3& a, const Vec3& b)
{
    const Vec3 result = { a.x - b.x, a.y - b.y, a.z - b.z };
    return result;
}

// [CHOSEN, not recovered] The material's colour, lighter on the faces turned to a fixed light, so that a mesh of one
// material still shows its shape. The corners go clockwise seen from outside.
D3DCOLOR faceColor(int material, const Vec3& a, const Vec3& b, const Vec3& c)
{
    const Vec3 u = minus(b, a), v = minus(c, a);
    const Vec3 normal = { v.y * u.z - v.z * u.y, v.z * u.x - v.x * u.z, v.x * u.y - v.y * u.x };
    const float length = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
    const float towards = length > 0.0f ? (-0.4f * normal.x + 0.8f * normal.y + 0.4f * normal.z) / length : 0.0f;
    const float light = 0.8f + 0.5f * towards;
    const float* const color = kMaterialColors[material % 10];
    int channels[3];
    for (int i = 0; i < 3; ++i)
        channels[i] = static_cast<int>(255.0f * (std::min)(1.0f, (color[i] + 0.1f) * light));
    return D3DCOLOR_ARGB(204, channels[0], channels[1], channels[2]);
}

} // namespace

CollisionView::CollisionView(IDirect3DDevice9* device)
    : m_device(device)
    , m_layer(-1)
    , m_armed(false)
    , m_worldToView()
    , m_projection()
    , m_centre()
{
}

CollisionView::~CollisionView()
{
    release();
}

void CollisionView::release()
{
    for (auto it = m_triangles.begin(); it != m_triangles.end(); ++it)
        if (it->second.buffer)
            it->second.buffer->Release();
    m_triangles.clear();
}

void CollisionView::arm(int layer, dx9rend::IRenderView* view)
{
    if (layer != m_layer)
        release();
    m_layer = layer;
    m_armed = layer >= 0 && view;
    if (!m_armed)
        return;
    const Mat4& camera = *view->getViewMatrixPtr();
    m_centre.x = camera.m[12];
    m_centre.y = camera.m[13];
    m_centre.z = camera.m[14];
    m_worldToView = *view->getInverseViewMatrixPtr();
    m_projection = *view->getProjectionMatrixPtr();
}

void CollisionView::draw()
{
    if (!m_armed)
        return;
    m_armed = false;
    if (!m_device || !objectManager)
        return;
    IDirect3DStateBlock9* state = 0;
    if (FAILED(m_device->CreateStateBlock(D3DSBT_ALL, &state)) || !state)
        return;
    D3DMATRIX transforms[3];        // the state block leaves these out
    const D3DTRANSFORMSTATETYPE kinds[3] = { D3DTS_WORLD, D3DTS_VIEW, D3DTS_PROJECTION };
    for (int i = 0; i < 3; ++i)
        m_device->GetTransform(kinds[i], &transforms[i]);

    setDrawState();
    ObjectFlagPredicator drawn(kDrawnObjects);
    std::vector<IObject*> objects;
    objectManager->getObjectsFromGrid(m_centre, kDrawDistance, objects, &drawn);
    for (size_t i = 0; i < objects.size(); ++i)
        drawObject(objects[i]);

    for (int i = 0; i < 3; ++i)
        m_device->SetTransform(kinds[i], &transforms[i]);
    state->Apply();
    state->Release();
}

void CollisionView::setDrawState()
{
    m_device->SetTransform(D3DTS_VIEW, reinterpret_cast<const D3DMATRIX*>(m_worldToView.m));
    m_device->SetTransform(D3DTS_PROJECTION, reinterpret_cast<const D3DMATRIX*>(m_projection.m));
    m_device->SetVertexShader(0);
    m_device->SetPixelShader(0);
    m_device->SetFVF(kVertexFormat);
    m_device->SetTexture(0, 0);
    const struct { D3DRENDERSTATETYPE state; DWORD value; } states[] = {
        { D3DRS_LIGHTING, FALSE }, { D3DRS_FOGENABLE, FALSE }, { D3DRS_CULLMODE, D3DCULL_NONE },
        { D3DRS_ZENABLE, TRUE }, { D3DRS_ZWRITEENABLE, TRUE }, { D3DRS_ZFUNC, D3DCMP_LESSEQUAL },
        { D3DRS_ALPHABLENDENABLE, TRUE }, { D3DRS_BLENDOP, D3DBLENDOP_ADD },
        { D3DRS_SRCBLEND, D3DBLEND_SRCALPHA }, { D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA },
        { D3DRS_SEPARATEALPHABLENDENABLE, FALSE }, { D3DRS_ALPHATESTENABLE, FALSE },
        { D3DRS_STENCILENABLE, FALSE }, { D3DRS_SCISSORTESTENABLE, FALSE }, { D3DRS_CLIPPLANEENABLE, 0 },
        { D3DRS_SRGBWRITEENABLE, FALSE }, { D3DRS_COLORWRITEENABLE, 7 }, { D3DRS_SLOPESCALEDEPTHBIAS, 0 },
        { D3DRS_TEXTUREFACTOR, 0xFF808080 }         // the lines' share of the colour
    };
    for (size_t i = 0; i < sizeof(states) / sizeof(states[0]); ++i)
        m_device->SetRenderState(states[i].state, states[i].value);
    m_device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    m_device->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_TFACTOR);
    m_device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    m_device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
    m_device->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    m_device->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
}

// The object's mesh and its parts', as CollisionManager::drawDebugCollisionMeshRecursive goes through them.
void CollisionView::drawObject(IObject* object)
{
    const ICollisionMesh* const mesh = static_cast<ICollisionMesh*>(object_detail::LayoutAccess::collisionMesh(object));
    const CollisionMeshTemplate* const shape = mesh ? mesh->getTemplate() : 0;
    if (shape && shape->isGeomValid(kGeometry) && shape->isLodValid(kGeometry, m_layer))
    {
        const Triangles& triangles = trianglesOf(*shape);
        if (triangles.buffer)
        {
            m_device->SetTransform(D3DTS_WORLD,
                                   reinterpret_cast<const D3DMATRIX*>(object->getAbsoluteTransformation().m));
            m_device->SetStreamSource(0, triangles.buffer, 0, sizeof(Vertex));
            // The faces, then their edges, in front of the object's own surface.
            for (int lines = 0; lines < 2; ++lines)
            {
                const float bias = lines ? -0.00002f : -0.00001f;
                DWORD biasBits;
                std::memcpy(&biasBits, &bias, sizeof(biasBits));
                m_device->SetRenderState(D3DRS_DEPTHBIAS, biasBits);
                m_device->SetRenderState(D3DRS_FILLMODE, lines ? D3DFILL_WIREFRAME : D3DFILL_SOLID);
                m_device->SetTextureStageState(0, D3DTSS_COLOROP, lines ? D3DTOP_MODULATE : D3DTOP_SELECTARG1);
                m_device->DrawPrimitive(D3DPT_TRIANGLELIST, 0, triangles.count);
            }
        }
    }
    for (IObject* child = object->getChild(); child; child = child->getSibling())
        drawObject(child);
}

const CollisionView::Triangles& CollisionView::trianglesOf(const CollisionMeshTemplate& mesh)
{
    const CollisionFace* const faces = mesh.getFaceVector(kGeometry, m_layer);
    const Vec3* const vertices = mesh.getVertexVector(kGeometry, m_layer);
    const unsigned count = faces && vertices ? static_cast<unsigned>(mesh.getFaceCount(kGeometry, m_layer)) : 0;
    const Triangles none = { 0, 0, 0, 0 };
    Triangles& triangles = m_triangles.insert(std::make_pair(&mesh, none)).first->second;
    if (triangles.faces == faces && triangles.vertices == vertices && triangles.count == count)
        return triangles;
    // New, or loaded again since.
    if (triangles.buffer)
        triangles.buffer->Release();
    triangles = none;
    triangles.faces = faces;
    triangles.vertices = vertices;
    triangles.count = count;
    void* data = 0;
    if (count == 0
        || FAILED(m_device->CreateVertexBuffer(count * 3 * sizeof(Vertex), D3DUSAGE_WRITEONLY, kVertexFormat,
                                               D3DPOOL_MANAGED, &triangles.buffer, 0)))
        return triangles;
    if (FAILED(triangles.buffer->Lock(0, 0, &data, 0)))
    {
        triangles.buffer->Release();
        triangles.buffer = 0;
        return triangles;
    }
    Vertex* out = static_cast<Vertex*>(data);
    for (unsigned i = 0; i < count; ++i)
    {
        const unsigned short corners[3] = { static_cast<unsigned short>(faces[i].v0),
                                            static_cast<unsigned short>(faces[i].v1),
                                            static_cast<unsigned short>(faces[i].v2) };
        const D3DCOLOR color = faceColor(faces[i].material, vertices[corners[0]], vertices[corners[1]],
                                         vertices[corners[2]]);
        for (int corner = 0; corner < 3; ++corner, ++out)
        {
            out->position = vertices[corners[corner]];
            out->color = color;
        }
    }
    triangles.buffer->Unlock();
    return triangles;
}

} // namespace bf2editor
