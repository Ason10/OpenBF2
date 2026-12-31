// Undergrowth.dat: the undergrowth's materials and plant types with their baked meshes. The renderer reads them from
// here and not from Undergrowth.cfg while the file exists, so a changed plant value has to be written here as well.
// Only version 2, which every level has, is read.
#ifndef BF2EDITOR_FRAMEWORK_UNDERGROWTHDATA_H
#define BF2EDITOR_FRAMEWORK_UNDERGROWTHDATA_H

#include "Framework/EditorConfig.h"

#include <functional>
#include <string>
#include <vector>

namespace bf2editor
{

class UndergrowthConfig;
struct UndergrowthMaterial;
struct UndergrowthType;

class UndergrowthData
{
public:
    bool parse(const std::string& bytes, std::string& error);
    std::string render() const;
    bool loaded() const { return m_loaded; }

    // Where a texture lies on the atlas page, as fractions of the page; false when the atlas does not have it.
    struct AtlasRect
    {
        float u = 0.0f, v = 0.0f, width = 1.0f, height = 1.0f;
    };
    typedef std::function<bool(const std::string& texture, AtlasRect& rect)> FindTexture;
    // The text of a mesh's .obj file; false when there is none.
    typedef std::function<bool(const std::string& mesh, std::string& text)> ReadMesh;

    // Takes the materials, types and values of `config`. A type whose mesh and texture some type of the file has already
    // keeps that baked mesh; any other is baked from its .obj, or as two crossed quads without a mesh. A type with neither
    // a mesh nor a texture has no vertices and grows nothing. False with `error`, and nothing changed, when a texture is
    // not on the atlas or a mesh cannot be read.
    bool apply(const UndergrowthConfig& config, const FindTexture& findTexture, const ReadMesh& readMesh, std::string& error);

    // The textures `config` needs for a new baked mesh that the atlas does not have.
    std::vector<std::string> missingTextures(const UndergrowthConfig& config, const FindTexture& findTexture) const;
    // The baked meshes' texture coordinates moved from where the atlas had each texture to where it has it now.
    void moveTextures(const FindTexture& from, const FindTexture& to);

    // The first material or type of the file that `config` does not have, for a message: apply() would drop it. "" for none.
    std::string notIn(const UndergrowthConfig& config) const;
    // A texture the baked meshes are drawn with that the atlas does not have; "" when it has them all.
    std::string textureNotOn(const FindTexture& findTexture) const;

    // The texture a type is drawn with: without one of its own, the texture named as its mesh. "" with neither.
    static std::string textureOf(const UndergrowthType& type);

private:
    struct Type
    {
        std::string name;
        std::string mesh;
        std::string texture;
        float       size[2];
        float       randomSizeScale[2];
        float       slopeRange[2];
        float       density;
        float       variation;
        float       terrainColorScale;
        float       typeSwayScale;
        char        skew;
        std::string vertices;       // as in the file
        std::string indices;
        std::string materials;
    };
    struct Material
    {
        std::string       name;
        int               id;
        float             generalHeight;
        std::vector<Type> types;
    };

    const Type* baked(const UndergrowthMaterial& material, const UndergrowthType& type) const;
    static bool bakeMesh(Type& type, const std::string& text, const AtlasRect& rect, std::string& error);
    static void bakeCross(Type& type, const AtlasRect& rect);
    static void bakeVertices(Type& type);
    static void moveTexture(Type& type, const FindTexture& from, const FindTexture& to);

    std::vector<Material> m_materials;
    std::vector<Type>     m_baked;          // every mesh baked so far, for a type that comes back
    bool                  m_loaded = false;
};

} // namespace bf2editor

#endif // BF2EDITOR_FRAMEWORK_UNDERGROWTHDATA_H
