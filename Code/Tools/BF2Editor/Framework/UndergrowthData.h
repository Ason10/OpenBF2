// Undergrowth.dat: the undergrowth's materials and plant types with their baked meshes. The renderer reads them from
// here and not from Undergrowth.cfg while the file exists, so a changed plant value has to be written here as well.
// Only version 2, which every level has, is read.
#ifndef BF2EDITOR_FRAMEWORK_UNDERGROWTHDATA_H
#define BF2EDITOR_FRAMEWORK_UNDERGROWTHDATA_H

#include "Framework/EditorConfig.h"

#include <string>
#include <vector>

namespace bf2editor
{

class UndergrowthConfig;

class UndergrowthData
{
public:
    bool parse(const std::string& bytes, std::string& error);
    std::string render() const;
    bool loaded() const { return m_loaded; }

    // Takes the heights and plant values of `config`. False with `error`, and nothing changed, when the two do not hold
    // the same materials, types, meshes and textures: those need the meshes and the atlas made again.
    bool apply(const UndergrowthConfig& config, std::string& error);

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

    static void bakeVertices(Type& type);

    std::vector<Material> m_materials;
    bool                  m_loaded = false;
};

} // namespace bf2editor

#endif // BF2EDITOR_FRAMEWORK_UNDERGROWTHDATA_H
