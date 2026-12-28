// Overgrowth.con, the level's overgrowth settings and its materials with their types.
#ifndef BF2EDITOR_FRAMEWORK_OVERGROWTHSCRIPT_H
#define BF2EDITOR_FRAMEWORK_OVERGROWTHSCRIPT_H

#include "Framework/EditorConfig.h"

#include <string>
#include <utility>
#include <vector>

namespace bf2editor
{

// Settings by their name in the script, without "Overgrowth." or "OvergrowthType.".
typedef std::vector<std::pair<std::string, std::string> > OvergrowthValues;

struct OvergrowthType
{
    std::string      name;
    OvergrowthValues values;
};

struct OvergrowthMaterial
{
    std::string                 name;
    int                         id = 0;     // the material map's value for it
    std::vector<OvergrowthType> types;
};

struct OvergrowthScript
{
    OvergrowthValues                settings;
    std::vector<OvergrowthMaterial> materials;

    // Lines it does not know are left out.
    static OvergrowthScript parse(const std::string& text);
    // The script with the materials made active as the game needs it; parse reads it back the same.
    std::string render() const;
    const OvergrowthMaterial* material(int id) const;
    OvergrowthMaterial* material(int id);
};

// The value of `name`, in any case; "" when it is not set.
std::string overgrowthValue(const OvergrowthValues& values, const std::string& name);

} // namespace bf2editor

#endif // BF2EDITOR_FRAMEWORK_OVERGROWTHSCRIPT_H
