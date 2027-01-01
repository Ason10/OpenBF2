// Code/Tools/BF2Editor/App/VisibleShapes.cpp - see VisibleShapes.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/VisibleShapes.h"

#include "Framework/DdsImage.h"
#include "Framework/EditorLog.h"
#include "Framework/Matrix4.h"

#include "Core/Ids.h"
#include "Game/Objects/IObject.h"
#include "Geom/IGeometryTemplate.h"
#include "IO/File/FileManager.h"
#include "IO/Stream/IStream.h"
#include "../../RendDX9Abi/Vc71String.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

using dice::hfe::IBase;
using dice::hfe::Mat4;
using dice::hfe::geom::IGeometryTemplate;
using dice::hfe::world::IObject;

namespace bf2editor
{

namespace
{

// The renderer's geometry instance has no typed interface in this tree; these are the slots Geom/StaticMesh.cpp and
// Geom/BundledMesh.cpp both fill (Scene/Object/Object.cpp calls the first and third the same way).
template <typename Result>
Result callGeometry(IBase* geometry, unsigned slot)
{
    typedef Result (__thiscall* Function)(void*);
    return reinterpret_cast<Function>((*reinterpret_cast<void***>(geometry))[slot / 4])(geometry);
}
const unsigned kGetTemplate = 0x38, kGetLocalBounds = 0x40, kGetBoundingRadius = 0x44, kGetGeomIndex = 0x70,
               kSetGeomIndex = 0x6C, kGetGeomCount = 0x74, kGetLightmapFlag = 0xBC;

IGeometryTemplate* geometryTemplateOf(IBase* instance)
{
    return instance ? callGeometry<IGeometryTemplate*>(instance, kGetTemplate) : 0;
}

IBase* geometryInstance(IObject* object)
{
    return object->queryComponent(dice::hfe::geom::IID_IGeometry, dice::hfe::geom::IID_IGeometry);
}

// The object's own static or bundled mesh, once the renderer has loaded it.
struct ShownGeometry
{
    IBase*             instance = 0;
    IGeometryTemplate* mesh = 0;
    bool               bundled = false;
};

ShownGeometry geometryOf(IObject* object)
{
    ShownGeometry shown;
    IBase* const instance = geometryInstance(object);
    IGeometryTemplate* const mesh = geometryTemplateOf(instance);
    if (!mesh || !mesh->isLoaded())
        return shown;
    const unsigned kind = mesh->getClassId();
    if (kind != dice::hfe::geom::CID_StaticMeshTemplate && kind != dice::hfe::geom::CID_BundledMeshTemplate)
        return shown;
    shown.instance = instance;
    shown.mesh = mesh;
    shown.bundled = kind == dice::hfe::geom::CID_BundledMeshTemplate;
    return shown;
}

// The selected LOD's box; false before the renderer selected one.
bool meshBounds(const ShownGeometry& shown, float minimum[3], float maximum[3])
{
    if (callGeometry<float>(shown.instance, kGetBoundingRadius) <= 0.01f)
        return false;
    const float* box = callGeometry<const float*>(shown.instance, kGetLocalBounds);     // MeshBounds: min, max
    for (int i = 0; i < 3; ++i)
    {
        minimum[i] = box[i];
        maximum[i] = box[3 + i];
    }
    return true;
}

// A mesh to test and where it stands: parts 1 and up of a bundled mesh move with child objects.
struct Piece
{
    ShownGeometry            shown;
    std::vector<const Mat4*> parts;
};

void collectPieces(IObject* object, size_t inherited, std::vector<Piece>& pieces)
{
    if ((object->getFlags() & IObject::OFIsVisible) == 0)
        return;
    const ShownGeometry shown = geometryOf(object);
    if (shown.instance)
    {
        inherited = pieces.size();
        Piece piece;
        piece.shown = shown;
        piece.parts.push_back(&object->getAbsoluteTransformation());
        pieces.push_back(piece);
    }
    else if (inherited < pieces.size() && object->getGeometryPart() > 0)
    {
        const size_t part = static_cast<size_t>(object->getGeometryPart());
        std::vector<const Mat4*>& parts = pieces[inherited].parts;
        if (parts.size() <= part)
            parts.resize(part + 1, parts[0]);
        parts[part] = &object->getAbsoluteTransformation();
    }
    for (IObject* child = object->getChild(); child; child = child->getSibling())
        collectPieces(child, inherited, pieces);
}

bool localRay(const Mat4& m, const float origin[3], const float direction[3], VisibleMesh::Ray& ray)
{
    float inverse[16];
    if (!matrixInvertAffine(m.m, inverse))
        return false;
    for (int i = 0; i < 3; ++i)
    {
        ray.origin[i] = origin[0] * inverse[i] + origin[1] * inverse[4 + i] + origin[2] * inverse[8 + i] + inverse[12 + i];
        ray.direction[i] = direction[0] * inverse[i] + direction[1] * inverse[4 + i] + direction[2] * inverse[8 + i];
    }
    return true;
}

// Whether the ray passes the box before `reach`; a start inside counts.
bool passesBox(const VisibleMesh::Ray& ray, const float minimum[3], const float maximum[3], float reach)
{
    float enter = 0.0f, leave = reach;
    for (int i = 0; i < 3; ++i)
    {
        if (std::fabs(ray.direction[i]) < 1e-12f)
        {
            if (ray.origin[i] < minimum[i] || ray.origin[i] > maximum[i])
                return false;
            continue;
        }
        const float a = (minimum[i] - ray.origin[i]) / ray.direction[i];
        const float b = (maximum[i] - ray.origin[i]) / ray.direction[i];
        enter = std::max(enter, std::min(a, b));
        leave = std::min(leave, std::max(a, b));
    }
    return enter <= leave;
}

bool readFile(const std::string& path, std::string& bytes)
{
    using namespace dice::hfe;
    if (!io::fileManager || !io::fileManager->fileExists(path))
        return false;
    io::IStream* stream = io::fileManager->open(path, io::FILEMODE_READ, static_cast<io::FileAccess>(0), 0);
    if (!stream)
        return false;
    char buffer[65536];
    while (const unsigned got = stream->read(buffer, sizeof(buffer)))
        bytes.append(buffer, got);
    stream->release();
    return true;
}

} // namespace

const VisibleMesh* VisibleShapes::mesh(const std::string& path, bool bundled)
{
    const std::map<std::string, std::unique_ptr<VisibleMesh>>::iterator known = m_meshes.find(path);
    if (known != m_meshes.end())
        return known->second.get();
    std::unique_ptr<VisibleMesh>& made = m_meshes[path];
    std::string bytes, error = "the file could not be read";
    std::unique_ptr<VisibleMesh> read(new VisibleMesh);
    if (readFile(path, bytes) && read->read(bytes, bundled, error))
        made.swap(read);
    else
        logLine(LogLevel::Warning, "pick: %s: %s; the object is picked by its collision mesh", path.c_str(), error.c_str());
    return made.get();
}

bool VisibleShapes::shows(const VisibleMesh::Material& material, float u, float v)
{
    std::string path = material.alphaMap;
    std::replace(path.begin(), path.end(), '\\', '/');
    if (path.find('/') == std::string::npos)
        path = m_meshPath.substr(0, m_meshPath.rfind("Meshes/")) + "Textures/" + path;
    std::map<std::string, AlphaMap>::iterator known = m_alphaMaps.find(path);
    if (known == m_alphaMaps.end())
    {
        known = m_alphaMaps.insert(std::make_pair(path, AlphaMap())).first;
        std::string bytes, error;
        DdsImage image;
        if (readFile(path, bytes) && image.read(bytes, error))
        {
            AlphaMap& map = known->second;
            map.width = image.width;
            map.height = image.height;
            map.alpha.resize(image.pixels.size());
            for (size_t i = 0; i < image.pixels.size(); ++i)
                map.alpha[i] = static_cast<unsigned char>(image.pixels[i] >> 24);
        }
    }
    const AlphaMap& map = known->second;
    if (map.alpha.empty())
        return true;
    const int x = std::min(static_cast<int>((u - std::floor(u)) * map.width), map.width - 1);
    const int y = std::min(static_cast<int>((v - std::floor(v)) * map.height), map.height - 1);
    // The shaders' limits: 127, and half of it for leaves, whose alpha RaShaderLeaf.fx doubles. The renderer takes a
    // mesh for leaves by the same folder name (Geom/StaticMeshTemplate.cpp).
    const int limit = m_meshPath.find("vegitation") != std::string::npos ? 63 : 127;
    return map.alpha[static_cast<size_t>(y) * map.width + x] > limit;
}

VisibleShapes::Answer VisibleShapes::meets(IObject* object, const float origin[3], const float direction[3], float reach,
                                           float& distance)
{
    std::vector<Piece> pieces;
    collectPieces(object, static_cast<size_t>(-1), pieces);
    Answer answer = Answer::NothingShown;
    for (size_t i = 0; i < pieces.size(); ++i)
    {
        const Piece& piece = pieces[i];
        std::vector<VisibleMesh::Ray> rays(piece.parts.size());
        bool placed = true;
        for (size_t part = 0; part < rays.size(); ++part)
            placed = localRay(*piece.parts[part], origin, direction, rays[part]) && placed;
        if (!placed)
            continue;
        float minimum[3], maximum[3];
        const bool bounded = rays.size() == 1 && meshBounds(piece.shown, minimum, maximum);
        if (bounded && !passesBox(rays[0], minimum, maximum, reach))
        {
            if (answer == Answer::NothingShown)
                answer = Answer::Miss;
            continue;
        }
        m_meshPath = std::string(piece.shown.mesh->getPath().c_str()) + "Meshes/" + piece.shown.mesh->getName().c_str()
                   + (piece.shown.bundled ? ".bundledMesh" : ".staticMesh");
        const VisibleMesh* shape = mesh(m_meshPath, piece.shown.bundled);
        if (!shape)
            continue;
        if (answer == Answer::NothingShown)
            answer = Answer::Miss;
        float t = 0.0f;
        if (shape->meets(static_cast<size_t>(callGeometry<int>(piece.shown.instance, kGetGeomIndex)), rays, *this, reach, t))
        {
            answer = Answer::Hit;
            distance = reach = t;
        }
    }
    return answer;
}

bool VisibleShapes::bounds(IObject* object, float minimum[3], float maximum[3])
{
    std::vector<Piece> pieces;
    collectPieces(object, static_cast<size_t>(-1), pieces);
    float toObject[16];
    if (pieces.empty() || !matrixInvertAffine(object->getAbsoluteTransformation().m, toObject))
        return false;
    for (int i = 0; i < 3; ++i)
    {
        minimum[i] = FLT_MAX;
        maximum[i] = -FLT_MAX;
    }
    for (size_t p = 0; p < pieces.size(); ++p)
    {
        float lo[3], hi[3];
        if (pieces[p].parts.size() != 1 || !meshBounds(pieces[p].shown, lo, hi))
            return false;
        float m[16];
        matrixMultiply(pieces[p].parts[0]->m, toObject, m);
        for (int corner = 0; corner < 8; ++corner)
        {
            const float at[3] = { (corner & 1) ? hi[0] : lo[0], (corner & 2) ? hi[1] : lo[1], (corner & 4) ? hi[2] : lo[2] };
            for (int i = 0; i < 3; ++i)
            {
                const float value = at[0] * m[i] + at[1] * m[4 + i] + at[2] * m[8 + i] + m[12 + i];
                minimum[i] = std::min(minimum[i], value);
                maximum[i] = std::max(maximum[i], value);
            }
        }
    }
    return true;
}

bool VisibleShapes::isRoad(IObject* object)
{
    IGeometryTemplate* const geometry = geometryTemplateOf(geometryInstance(object));
    return geometry && geometry->getClassId() == dice::hfe::geom::CID_RoadCompiledTemplate;
}

bool VisibleShapes::lightmapFlag(IObject* object, bool& on)
{
    IBase* const instance = geometryInstance(object);
    IGeometryTemplate* const geometry = geometryTemplateOf(instance);
    const bool keeps = geometry && geometry->getClassId() == dice::hfe::geom::CID_StaticMeshTemplate;
    on = keeps && callGeometry<bool>(instance, kGetLightmapFlag);
    return keeps;
}

bool VisibleShapes::subGeometry(IObject* object, int& shown, int& count)
{
    const ShownGeometry geometry = geometryOf(object);
    if (!geometry.instance)
        return false;
    shown = callGeometry<int>(geometry.instance, kGetGeomIndex);
    count = callGeometry<int>(geometry.instance, kGetGeomCount);
    return true;
}

void VisibleShapes::showSubGeometry(IObject* object, int number)
{
    int shown = 0, count = 0;
    if (!subGeometry(object, shown, count) || count < 1)
        return;
    IBase* const geometry = geometryInstance(object);
    typedef void (__thiscall* Function)(void*, int);
    reinterpret_cast<Function>((*reinterpret_cast<void***>(geometry))[kSetGeomIndex / 4])(
        geometry, std::max(0, std::min(number, count - 1)));
}

void VisibleShapes::clear()
{
    m_meshes.clear();
    m_alphaMaps.clear();
}

} // namespace bf2editor
