// Code/Tools/BF2Editor/Framework/UndergrowthData.cpp - see UndergrowthData.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "Framework/UndergrowthData.h"
#include "Framework/UndergrowthConfig.h"

#include <algorithm>
#include <cstring>

namespace bf2editor
{

namespace
{

const unsigned int kVersion = 2;

// A vertex of the file; the texture coordinates and the bytes between are left as they are.
const size_t kVertexSize = 24;
const size_t kVertexY = 4;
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

bool UndergrowthData::apply(const UndergrowthConfig& config, std::string& error)
{
    std::vector<Material> materials = m_materials;
    bool same = m_loaded && materials.size() == config.materials.size();
    for (size_t m = 0; same && m < materials.size(); ++m)
    {
        const UndergrowthMaterial& from = config.materials[m];
        Material& to = materials[m];
        same = sameName(to.name, from.name) && to.id == from.id && to.types.size() == from.types.size();
        to.generalHeight = from.generalHeight;
        for (size_t t = 0; same && t < to.types.size(); ++t)
        {
            const UndergrowthType& source = from.types[t];
            Type& type = to.types[t];
            same = sameName(type.name, source.name) && sameName(type.mesh, source.mesh) && sameName(type.texture, source.texture);
            const bool vertices = type.terrainColorScale != source.terrainColorScale || type.typeSwayScale != source.typeSwayScale;
            std::copy(source.randomSizeScale, source.randomSizeScale + 2, type.randomSizeScale);
            type.density = source.density;
            type.variation = source.variation;
            type.terrainColorScale = source.terrainColorScale;
            type.typeSwayScale = source.typeSwayScale;
            type.skew = source.skew ? 1 : 0;
            if (vertices)
                bakeVertices(type);
        }
    }
    if (!same)
    {
        error = "Undergrowth.dat holds other materials, types, meshes or textures than Undergrowth.cfg";
        return false;
    }
    m_materials.swap(materials);
    return true;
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
