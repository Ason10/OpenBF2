// The one page the undergrowth's textures are drawn from (UndergrowthAtlas0.dds and UndergrowthAtlas.tai): textures cut
// out of the page they are on, new ones added, and all packed on a new DXT5 page with mip levels. Engine-free.
#ifndef BF2EDITOR_FRAMEWORK_UNDERGROWTHATLAS_H
#define BF2EDITOR_FRAMEWORK_UNDERGROWTHATLAS_H

#include "Framework/EditorConfig.h"
#include "Framework/LightmapAtlas.h"

#include <string>
#include <vector>

namespace bf2editor
{

class UndergrowthAtlas
{
public:
    // The index and the page it names, as a level has them.
    bool parse(const std::string& index, const std::string& page, std::string& error);
    // Adds a texture from its DDS bytes and packs the page again, so every rectangle can change. The page is as small as
    // the textures allow. False with `error`, and nothing changed, for a texture whose sides are no powers of two from 4
    // texels, or when the page would be larger than the game's 2048 by 2048.
    bool add(const std::string& name, const std::string& dds, std::string& error);

    // The entry of a texture, named without its folder and extension, in any case; 0 when the page does not have it.
    const AtlasEntry* find(const std::string& name) const;
    const std::string& page() const { return m_page; }
    // The .tai text for a level at `levelPath` ("Levels/<name>") whose page has the file name `pageFile`.
    std::string index(const std::string& levelPath, const std::string& pageFile) const;

private:
    std::vector<AtlasEntry> m_entries;
    std::string             m_page;
};

} // namespace bf2editor

#endif // BF2EDITOR_FRAMEWORK_UNDERGROWTHATLAS_H
