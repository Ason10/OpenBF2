// Code/Tools/BF2Editor/Framework/VisibleMesh.cpp - see VisibleMesh.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "Framework/VisibleMesh.h"

#include <cstdint>
#include <cstring>

namespace bf2editor
{

namespace
{

// Reads the file in order; past its end every read gives zero and `failed` stays set.
class Cursor
{
public:
    explicit Cursor(const std::string& bytes) : m_bytes(bytes), m_at(0), m_failed(false) {}

    const char* take(size_t count, size_t size = 1)
    {
        const std::uint64_t length = static_cast<std::uint64_t>(count) * size;
        if (m_failed || length > m_bytes.size() - m_at)
        {
            m_failed = true;
            return 0;
        }
        const char* at = m_bytes.data() + m_at;
        m_at += static_cast<size_t>(length);
        return at;
    }
    unsigned number()
    {
        unsigned value = 0;
        if (const char* at = take(4))
            std::memcpy(&value, at, 4);
        return value;
    }
    std::string text()
    {
        const unsigned length = number();
        const char* at = take(length);
        return at ? std::string(at, length) : std::string();
    }
    bool failed() const { return m_failed; }

private:
    const std::string& m_bytes;
    size_t             m_at;
    bool               m_failed;
};

// D3DVERTEXELEMENT9, as the file holds it.
struct VertexElement
{
    std::uint16_t stream;
    std::uint16_t offset;
    std::uint8_t  type;
    std::uint8_t  method;
    std::uint8_t  usage;
    std::uint8_t  usageIndex;
};
static_assert(sizeof(VertexElement) == 8, "a vertex element is 8 bytes in the file");

const std::uint8_t kFloat2 = 1, kFloat3 = 2;                            // D3DDECLTYPE
const std::uint8_t kPosition = 0, kBlendIndices = 2, kTexcoord = 5;     // D3DDECLUSAGE
const unsigned     kTriangleList = 4;                                   // D3DPT_TRIANGLELIST
const unsigned     kAlphaTest = 2;                                      // the material's alpha mode

float dot(const float a[3], const float b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

void cross(const float a[3], const float b[3], float out[3])
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

} // namespace

bool VisibleMesh::read(const std::string& bytes, bool bundled, std::string& error)
{
    m_geoms.clear();
    Cursor file(bytes);
    const unsigned head = file.number();
    const unsigned version = file.number();
    if (file.failed() || version < 3)
    {
        error = "not a mesh of version 3 or later";
        return false;
    }
    file.take(13);

    std::vector<unsigned> lodCounts;
    for (unsigned left = file.number(); left > 0 && !file.failed(); --left)
        lodCounts.push_back(file.number());

    int position = -1, partIndex = -1, uv[2] = { -1, -1 };
    for (unsigned left = file.number(); left > 0 && !file.failed(); --left)
    {
        VertexElement element = VertexElement();
        if (const char* at = file.take(sizeof(element)))
            std::memcpy(&element, at, sizeof(element));
        if (element.stream != 0)
            continue;
        if (element.usage == kPosition && element.type == kFloat3)
            position = element.offset;
        else if (element.usage == kBlendIndices)
            partIndex = element.offset;
        else if (element.usage == kTexcoord && element.type == kFloat2 && element.usageIndex < 2)
            uv[element.usageIndex] = element.offset;
    }
    const unsigned primitiveType = file.number();
    const unsigned stride = file.number();
    const unsigned vertexCount = file.number();
    const char* vertices = file.take(vertexCount, stride);
    const unsigned indexCount = file.number();
    const char* indices = file.take(indexCount, 2);
    file.number();
    if (file.failed() || primitiveType != kTriangleList || position < 0 || position + 12u > stride
        || (partIndex >= 0 && partIndex + 4u > stride) || (uv[0] >= 0 && uv[0] + 8u > stride)
        || (uv[1] >= 0 && uv[1] + 8u > stride))
    {
        error = file.failed() ? "the mesh ends early" : "not a triangle list with positions";
        return false;
    }

    for (size_t geom = 0; geom < lodCounts.size(); ++geom)
        for (unsigned lod = 0; lod < lodCounts[geom] && !file.failed(); ++lod)
        {
            file.take(head || version >= 10 ? 24 : 36);                 // the LOD's bounds
            const unsigned nodesOrParts = file.number();
            if (!bundled)
                file.take(nodesOrParts, 64);
        }

    std::vector<Geom> geoms(lodCounts.size());
    for (size_t g = 0; g < geoms.size(); ++g)
    {
        for (unsigned lod = 0; lod < lodCounts[g] && !file.failed(); ++lod)
        {
            unsigned count = file.number();
            for (unsigned m = 0; m < count && !file.failed(); ++m)
            {
                const unsigned alphaMode = bundled && version < 5 ? (m == 1 ? 1u : 0u) : file.number();
                file.text();                                            // the effect file
                const std::string technique = file.text();
                std::vector<std::string> maps;
                for (unsigned left = file.number(); left > 0 && !file.failed(); --left)
                    maps.push_back(file.text());
                const unsigned firstVertex = file.number();
                const unsigned firstIndex = file.number();
                const unsigned used = file.number();
                file.take(12);                                          // the vertex count and two unread numbers
                if (!bundled && version >= 11)
                    file.take(24);
                if (lod != 0 || file.failed())
                    continue;

                Material material;
                material.alphaTested = alphaMode == kAlphaTest && !maps.empty();
                // A static mesh with a detail map takes its alpha from there, through the second texture coordinates
                // (RaShaderSTM.fx); every other mesh from its first map.
                const bool detail = !bundled && maps.size() > 1 && technique.find("Detail") != std::string::npos;
                if (material.alphaTested)
                    material.alphaMap = maps[detail ? 1 : 0];
                material.maps = maps;
                const int uvOffset = uv[detail ? 1 : 0];
                if (uvOffset < 0)
                    material.alphaTested = false;
                geoms[g].materials.push_back(material);

                for (unsigned i = 0; i + 2 < used; i += 3)
                {
                    Triangle triangle = Triangle();
                    triangle.material = static_cast<unsigned>(geoms[g].materials.size() - 1);
                    for (int corner = 0; corner < 3; ++corner)
                    {
                        const std::uint64_t at = static_cast<std::uint64_t>(firstIndex) + i + corner;
                        std::uint16_t index = 0;
                        if (at < indexCount)
                            std::memcpy(&index, indices + at * 2, 2);
                        const std::uint64_t vertex = static_cast<std::uint64_t>(firstVertex) + index;
                        if (at >= indexCount || vertex >= vertexCount)
                        {
                            error = "a triangle lies outside the mesh's vertices";
                            return false;
                        }
                        const char* v = vertices + static_cast<size_t>(vertex) * stride;
                        std::memcpy(triangle.corners[corner], v + position, 12);
                        if (uvOffset >= 0)
                            std::memcpy(triangle.uvs[corner], v + uvOffset, 8);
                        if (bundled && partIndex >= 0 && corner == 0)
                            triangle.part = static_cast<unsigned char>(v[partIndex]);
                    }
                    geoms[g].triangles.push_back(triangle);
                }
            }
        }
    }
    if (file.failed())
    {
        error = "the mesh ends early";
        return false;
    }
    m_geoms.swap(geoms);
    return true;
}

bool VisibleMesh::meets(size_t geom, const std::vector<Ray>& rays, ISurface& surface, float reach, float& distance) const
{
    if (geom >= m_geoms.size() || rays.empty())
        return false;
    const Geom& shown = m_geoms[geom];
    float nearest = reach;
    bool found = false;
    for (size_t i = 0; i < shown.triangles.size(); ++i)
    {
        const Triangle& triangle = shown.triangles[i];
        const Ray& ray = rays[triangle.part < rays.size() ? triangle.part : 0];
        float edge1[3], edge2[3], from[3], p[3], q[3];
        for (int k = 0; k < 3; ++k)
        {
            edge1[k] = triangle.corners[1][k] - triangle.corners[0][k];
            edge2[k] = triangle.corners[2][k] - triangle.corners[0][k];
            from[k] = ray.origin[k] - triangle.corners[0][k];
        }
        cross(ray.direction, edge2, p);
        const float determinant = dot(edge1, p);                        // positive from the front
        const Material& material = shown.materials[triangle.material];
        if (determinant == 0.0f || (determinant < 0.0f && !material.alphaTested))
            continue;
        const float scale = 1.0f / determinant;
        const float u = dot(from, p) * scale;
        if (u < 0.0f || u > 1.0f)
            continue;
        cross(from, edge1, q);
        const float v = dot(ray.direction, q) * scale;
        if (v < 0.0f || u + v > 1.0f)
            continue;
        const float t = dot(edge2, q) * scale;
        if (t <= 0.0f || t >= nearest)
            continue;
        if (material.alphaTested)
        {
            const float w = 1.0f - u - v;
            if (!surface.shows(material, triangle.uvs[0][0] * w + triangle.uvs[1][0] * u + triangle.uvs[2][0] * v,
                               triangle.uvs[0][1] * w + triangle.uvs[1][1] * u + triangle.uvs[2][1] * v))
                continue;
        }
        nearest = t;
        found = true;
    }
    if (found)
        distance = nearest;
    return found;
}

} // namespace bf2editor
