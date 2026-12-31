// Code/Tools/BF2Editor/Framework/UndergrowthData.cpp - see UndergrowthData.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "Framework/UndergrowthData.h"
#include "Framework/UndergrowthConfig.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <sstream>

namespace bf2editor
{

namespace
{

const unsigned int kVersion = 2;

// A vertex of the file; the bytes named here are the ones the editor writes.
const size_t kVertexSize = 24;
const size_t kVertexY = 4;
const size_t kVertexCoordinates = 12;
const size_t kVertexColorScale = 17;
const size_t kVertexSway = 20;

class Reader
{
public:
    explicit Reader(const std::string& bytes) : m_bytes(bytes), m_at(0), m_good(true) {}

    void read(void* out, size_t size)
    {
        if (!has(size))
            return;
        std::memcpy(out, m_bytes.data() + m_at, size);
        m_at += size;
    }
    unsigned int count()
    {
        unsigned int value = 0;
        read(&value, sizeof(value));
        return m_good ? value : 0;
    }
    // A count, then that many items of `itemSize` bytes.
    std::string block(size_t itemSize)
    {
        const size_t items = count();
        if (items > m_bytes.size() || !has(items * itemSize))
        {
            m_good = false;
            return std::string();
        }
        const std::string out = m_bytes.substr(m_at, items * itemSize);
        m_at += out.size();
        return out;
    }
    bool good() const { return m_good; }
    bool atEnd() const { return m_at == m_bytes.size(); }

private:
    bool has(size_t size)
    {
        m_good = m_good && size <= m_bytes.size() - m_at;
        return m_good;
    }

    const std::string& m_bytes;
    size_t             m_at;
    bool               m_good;
};

void append(std::string& out, const void* data, size_t size)
{
    out.append(static_cast<const char*>(data), size);
}

void appendCount(std::string& out, size_t count)
{
    const unsigned int value = static_cast<unsigned int>(count);
    append(out, &value, sizeof(value));
}

void appendBlock(std::string& out, const std::string& bytes, size_t itemSize)
{
    appendCount(out, bytes.size() / itemSize);
    out += bytes;
}

// A vertex of the file without its two baked values; the atlas coordinates are in 1/32767 of the page.
std::string vertexBytes(const float position[3], float u, float v)
{
    std::string out;
    append(out, position, 12);
    const short coordinates[2] = { static_cast<short>(u * 32767.0f), static_cast<short>(v * 32767.0f) };
    append(out, coordinates, 4);
    out.resize(kVertexSize, '\0');
    return out;
}

bool sameName(const std::string& a, const std::string& b)
{
    return _stricmp(a.c_str(), b.c_str()) == 0;
}

} // namespace

bool UndergrowthData::parse(const std::string& bytes, std::string& error)
{
    m_materials.clear();
    m_loaded = false;
    Reader in(bytes);
    const unsigned int version = in.count();
    if (version != kVersion)
    {
        error = "Undergrowth.dat has version " + std::to_string(version) + ", not " + std::to_string(kVersion);
        return false;
    }
    std::vector<Material> materials;
    const unsigned int materialCount = in.count();
    for (unsigned int m = 0; m < materialCount && in.good(); ++m)
    {
        Material material;
        material.name = in.block(1);
        in.read(&material.id, 4);
        in.read(&material.generalHeight, 4);
        const unsigned int typeCount = in.count();
        for (unsigned int t = 0; t < typeCount && in.good(); ++t)
        {
            Type type;
            type.name = in.block(1);
            type.mesh = in.block(1);
            type.texture = in.block(1);
            in.read(type.size, 8);
            in.read(type.randomSizeScale, 8);
            in.read(type.slopeRange, 8);
            in.read(&type.density, 4);
            in.read(&type.variation, 4);
            in.read(&type.terrainColorScale, 4);
            in.read(&type.typeSwayScale, 4);
            in.read(&type.skew, 1);
            type.vertices = in.block(kVertexSize);
            type.indices = in.block(2);
            type.materials = in.block(4);
            material.types.push_back(type);
        }
        materials.push_back(material);
    }
    if (!in.good() || !in.atEnd())
    {
        error = "Undergrowth.dat does not end where its records do";
        return false;
    }
    m_materials.swap(materials);
    m_baked.clear();
    for (size_t m = 0; m < m_materials.size(); ++m)
        m_baked.insert(m_baked.end(), m_materials[m].types.begin(), m_materials[m].types.end());
    m_loaded = true;
    return true;
}

std::string UndergrowthData::render() const
{
    std::string out;
    appendCount(out, kVersion);
    appendCount(out, m_materials.size());
    for (size_t m = 0; m < m_materials.size(); ++m)
    {
        const Material& material = m_materials[m];
        appendBlock(out, material.name, 1);
        append(out, &material.id, 4);
        append(out, &material.generalHeight, 4);
        appendCount(out, material.types.size());
        for (size_t t = 0; t < material.types.size(); ++t)
        {
            const Type& type = material.types[t];
            appendBlock(out, type.name, 1);
            appendBlock(out, type.mesh, 1);
            appendBlock(out, type.texture, 1);
            append(out, type.size, 8);
            append(out, type.randomSizeScale, 8);
            append(out, type.slopeRange, 8);
            append(out, &type.density, 4);
            append(out, &type.variation, 4);
            append(out, &type.terrainColorScale, 4);
            append(out, &type.typeSwayScale, 4);
            append(out, &type.skew, 1);
            appendBlock(out, type.vertices, kVertexSize);
            appendBlock(out, type.indices, 2);
            appendBlock(out, type.materials, 4);
        }
    }
    return out;
}

std::string UndergrowthData::textureOf(const UndergrowthType& type)
{
    return type.texture.empty() ? type.mesh : type.texture;
}

// The type of the file with the same mesh and texture: the one of the same material and name before any other.
const UndergrowthData::Type* UndergrowthData::baked(const UndergrowthMaterial& material, const UndergrowthType& type) const
{
    const auto same = [&](const Type& have) { return sameName(have.mesh, type.mesh) && sameName(have.texture, type.texture); };
    const auto sameSize = [&](const Type& have) {
        return !type.mesh.empty() || (have.size[0] == type.crossSize[0] && have.size[1] == type.crossSize[1]);
    };
    for (size_t m = 0; m < m_materials.size(); ++m)
        for (size_t t = 0; m_materials[m].id == material.id && t < m_materials[m].types.size(); ++t)
            if (sameName(m_materials[m].types[t].name, type.name) && same(m_materials[m].types[t])
                && sameSize(m_materials[m].types[t]))
                return &m_materials[m].types[t];
    for (size_t i = 0; i < m_baked.size(); ++i)
        if (same(m_baked[i]) && sameSize(m_baked[i]))
            return &m_baked[i];
    return 0;
}

bool UndergrowthData::apply(const UndergrowthConfig& config, const FindTexture& findTexture, const ReadMesh& readMesh,
                            std::string& error)
{
    if (!m_loaded)
    {
        error = "the level has no readable Undergrowth.dat";
        return false;
    }
    std::vector<Material> materials;
    std::vector<Type> added;
    for (size_t m = 0; m < config.materials.size(); ++m)
    {
        const UndergrowthMaterial& from = config.materials[m];
        Material to;
        to.name = from.name;
        to.id = from.id;
        to.generalHeight = from.generalHeight;
        for (size_t t = 0; t < from.types.size(); ++t)
        {
            const UndergrowthType& source = from.types[t];
            const Type* const have = baked(from, source);
            Type type = have ? *have : Type();
            type.name = source.name;
            type.mesh = source.mesh;
            type.texture = source.texture;
            if (!have)
            {
                const std::string texture = textureOf(source);
                AtlasRect rect;
                std::string text;
                std::copy(source.crossSize, source.crossSize + 2, type.size);
                type.slopeRange[1] = 1.0f;          // any slope
                if (!texture.empty() && !findTexture(texture, rect))
                {
                    error = "the undergrowth atlas has no texture " + texture + ", which the type " + source.name + " needs";
                    return false;
                }
                if (!source.mesh.empty() && !readMesh(source.mesh, text))
                {
                    error = "no mesh file " + source.mesh + ".obj for the type " + source.name;
                    return false;
                }
                if (!source.mesh.empty() && !bakeMesh(type, text, rect, error))
                    return false;
                if (source.mesh.empty() && !texture.empty())
                    bakeCross(type, rect);
            }
            const bool vertices = !have || type.terrainColorScale != source.terrainColorScale
                                  || type.typeSwayScale != source.typeSwayScale;
            std::copy(source.randomSizeScale, source.randomSizeScale + 2, type.randomSizeScale);
            type.density = source.density;
            type.variation = source.variation;
            type.terrainColorScale = source.terrainColorScale;
            type.typeSwayScale = source.typeSwayScale;
            type.skew = source.skew ? 1 : 0;
            if (vertices)
                bakeVertices(type);
            if (!have)
                added.push_back(type);
            to.types.push_back(type);
        }
        materials.push_back(to);
    }
    m_materials.swap(materials);
    m_baked.insert(m_baked.end(), added.begin(), added.end());
    return true;
}

std::vector<std::string> UndergrowthData::missingTextures(const UndergrowthConfig& config, const FindTexture& findTexture) const
{
    std::vector<std::string> missing;
    for (size_t m = 0; m < config.materials.size(); ++m)
        for (size_t t = 0; t < config.materials[m].types.size(); ++t)
        {
            const std::string texture = textureOf(config.materials[m].types[t]);
            AtlasRect rect;
            if (!texture.empty() && !baked(config.materials[m], config.materials[m].types[t]) && !findTexture(texture, rect)
                && std::find_if(missing.begin(), missing.end(), [&](const std::string& a) { return sameName(a, texture); })
                       == missing.end())
                missing.push_back(texture);
        }
    return missing;
}

std::string UndergrowthData::notIn(const UndergrowthConfig& config) const
{
    for (size_t m = 0; m < m_materials.size(); ++m)
    {
        const Material& material = m_materials[m];
        const auto found = std::find_if(config.materials.begin(), config.materials.end(),
                                        [&](const UndergrowthMaterial& a) { return a.id == material.id; });
        if (found == config.materials.end())
            return "the material " + material.name;
        for (size_t t = 0; t < material.types.size(); ++t)
            if (std::none_of(found->types.begin(), found->types.end(),
                             [&](const UndergrowthType& a) { return sameName(a.name, material.types[t].name); }))
                return "the type " + material.types[t].name + " of " + material.name;
    }
    return std::string();
}

std::string UndergrowthData::textureNotOn(const FindTexture& findTexture) const
{
    for (size_t i = 0; i < m_baked.size(); ++i)
    {
        const std::string& texture = m_baked[i].texture.empty() ? m_baked[i].mesh : m_baked[i].texture;
        AtlasRect rect;
        if (!m_baked[i].vertices.empty() && !findTexture(texture, rect))
            return texture;
    }
    return std::string();
}

void UndergrowthData::moveTextures(const FindTexture& from, const FindTexture& to)
{
    for (size_t m = 0; m < m_materials.size(); ++m)
        for (size_t t = 0; t < m_materials[m].types.size(); ++t)
            moveTexture(m_materials[m].types[t], from, to);
    for (size_t i = 0; i < m_baked.size(); ++i)
        moveTexture(m_baked[i], from, to);
}

void UndergrowthData::moveTexture(Type& type, const FindTexture& from, const FindTexture& to)
{
    const std::string& texture = type.texture.empty() ? type.mesh : type.texture;
    AtlasRect was, is;
    if (texture.empty() || !from(texture, was) || !to(texture, is))
        return;
    const float start[2] = { was.u, was.v }, size[2] = { was.width, was.height };
    const float newStart[2] = { is.u, is.v }, newSize[2] = { is.width, is.height };
    for (size_t at = kVertexCoordinates; at < type.vertices.size(); at += kVertexSize)
    {
        short coordinates[2];
        std::memcpy(coordinates, &type.vertices[at], 4);
        for (int k = 0; k < 2; ++k)
        {
            const float inside = (coordinates[k] / 32767.0f - start[k]) / size[k];
            coordinates[k] = static_cast<short>(std::lround((inside * newSize[k] + newStart[k]) * 32767.0f));
        }
        std::memcpy(&type.vertices[at], coordinates, 4);
    }
}

// The triangles of an .obj, as the renderer's own loader reads them: z turned round, v from the top, equal corners shared.
bool UndergrowthData::bakeMesh(Type& type, const std::string& text, const AtlasRect& rect, std::string& error)
{
    const size_t kMostVertices = 65535;                 // the indices are 16-bit
    std::vector<std::array<float, 3> > positions;
    std::vector<std::array<float, 2> > coordinates;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line))
    {
        std::replace(line.begin(), line.end(), '/', ' ');
        std::istringstream words(line);
        std::string kind;
        words >> kind;
        if (kind == "v")
        {
            std::array<float, 3> p = { { 0.0f, 0.0f, 0.0f } };
            words >> p[0] >> p[1] >> p[2];
            p[2] = -p[2];
            positions.push_back(p);
        }
        else if (kind == "vt")
        {
            std::array<float, 2> c = { { 0.0f, 0.0f } };
            words >> c[0] >> c[1];
            c[1] = 1.0f - c[1];
            coordinates.push_back(c);
        }
        else if (kind == "f")
        {
            for (int corner = 0; corner < 3; ++corner)
            {
                size_t position = 0, coordinate = 0, normal = 0;
                if (!(words >> position >> coordinate >> normal) || position < 1 || position > positions.size() || coordinate < 1
                    || coordinate > coordinates.size())
                {
                    error = "the mesh " + type.mesh + " has a face without a point, texture point and normal at each corner";
                    return false;
                }
                const std::array<float, 2>& c = coordinates[coordinate - 1];
                std::string vertex = vertexBytes(positions[position - 1].data(), c[0] * rect.width + rect.u,
                                                 c[1] * rect.height + rect.v);
                size_t index = 0;
                const size_t count = type.vertices.size() / kVertexSize;
                while (index < count && type.vertices.compare(index * kVertexSize, kVertexSize, vertex) != 0)
                    ++index;
                if (index == count)
                    type.vertices += vertex;
                if (index >= kMostVertices)
                {
                    error = "the mesh " + type.mesh + " has too many points";
                    return false;
                }
                const unsigned short stored = static_cast<unsigned short>(index);
                append(type.indices, &stored, sizeof(stored));
            }
        }
    }
    if (type.vertices.empty())
    {
        error = "the mesh " + type.mesh + " has no faces";
        return false;
    }
    return true;
}

// Two upright quads across each other, the type's size wide and high.
void UndergrowthData::bakeCross(Type& type, const AtlasRect& rect)
{
    static const unsigned short kIndices[12] = { 0, 1, 3, 1, 2, 3, 4, 5, 7, 5, 6, 7 };
    static const float kCorners[4][2] = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } };
    for (int quad = 0; quad < 2; ++quad)
        for (int i = 0; i < 4; ++i)
        {
            const float across = (kCorners[i][0] - 0.5f) * type.size[0];
            const float position[3] = { quad ? 0.0f : across, kCorners[i][1] * type.size[1], quad ? across : 0.0f };
            type.vertices += vertexBytes(position, rect.u + kCorners[i][0] * rect.width,
                                         rect.v + (1.0f - kCorners[i][1]) * rect.height);
        }
    append(type.indices, kIndices, sizeof(kIndices));
}

// The two values the renderer's loader keeps in the vertices: the terrain colour's share, and a sway that grows from none
// at the foot of the plant to the type's at its top.
void UndergrowthData::bakeVertices(Type& type)
{
    const size_t count = type.vertices.size() / kVertexSize;
    float low = 0.0f, high = 0.0f;
    for (size_t i = 0; i < count; ++i)
    {
        float y = 0.0f;
        std::memcpy(&y, &type.vertices[i * kVertexSize + kVertexY], 4);
        low = i ? std::min(low, y) : y;
        high = i ? std::max(high, y) : y;
    }
    const char colorScale = static_cast<char>(static_cast<unsigned char>(static_cast<int>((1.0f - type.terrainColorScale) * 255.0f)));
    for (size_t i = 0; i < count; ++i)
    {
        char* const vertex = &type.vertices[i * kVertexSize];
        float y = 0.0f;
        std::memcpy(&y, vertex + kVertexY, 4);
        const float sway = high > low ? (y - low) / (high - low) * type.typeSwayScale : 0.0f;
        vertex[kVertexColorScale] = colorScale;
        std::memcpy(vertex + kVertexSway, &sway, 4);
    }
}

} // namespace bf2editor
