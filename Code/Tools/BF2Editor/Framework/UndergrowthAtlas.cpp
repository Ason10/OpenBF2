// Code/Tools/BF2Editor/Framework/UndergrowthAtlas.cpp - see UndergrowthAtlas.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "Framework/UndergrowthAtlas.h"
#include "Framework/DdsImage.h"
#include "Framework/TextureEncode.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace bf2editor
{

namespace
{

const int kLargestSide = 2048;
const size_t kHeaderSize = 128;
const char kSourceFolder[] = "Content/Terrain/Undergrowth/";        // the names the retail editor wrote

struct Tile
{
    AtlasEntry            entry;
    std::vector<DdsImage> levels;           // decoded, down to the smallest with whole blocks
    std::vector<std::string> blocks;       // the same levels as DXT5
    int                   x = 0, y = 0;

    int width() const { return levels[0].width; }
    int height() const { return levels[0].height; }
};

unsigned readU32(const std::string& data, size_t at)
{
    unsigned value = 0;
    std::memcpy(&value, data.data() + at, 4);
    return value;
}

void writeU32(std::string& data, size_t at, unsigned value)
{
    std::memcpy(&data[at], &value, 4);
}

std::string textureName(const std::string& path)
{
    const std::string file = atlasFileName(path);
    return file.substr(0, file.find_last_of('.'));
}

bool powerOfTwo(int value)
{
    return value >= 4 && (value & (value - 1)) == 0;
}

bool readTile(const std::string& dds, Tile& tile, std::string& error)
{
    DdsImage top;
    if (!top.read(dds, error))
        return false;
    if (!powerOfTwo(top.width) || !powerOfTwo(top.height))
    {
        error = "its sides are not powers of two of at least 4";
        return false;
    }
    const std::string fourCC = dds.substr(84, 4);
    const size_t blockBytes = fourCC == "DXT1" ? 8 : fourCC == "DXT3" || fourCC == "DXT5" ? 16 : 0;
    // The levels a tile brings are the ones with whole blocks; the page makes the smaller ones from its own.
    size_t at = kHeaderSize;
    const unsigned levels = blockBytes ? std::max(1u, readU32(dds, 28)) : 1u;
    int width = top.width, height = top.height;
    for (unsigned i = 0; i < levels && width >= 4 && height >= 4; ++i, width /= 2, height /= 2)
    {
        const size_t size = static_cast<size_t>(width / 4) * (height / 4) * blockBytes;
        DdsImage level = top;
        if (i > 0)
        {
            std::string alone = dds.substr(0, kHeaderSize);
            if (at + size > dds.size())
                break;
            writeU32(alone, 12, static_cast<unsigned>(height));
            writeU32(alone, 16, static_cast<unsigned>(width));
            if (!level.read(alone + dds.substr(at, size), error))
                return false;
        }
        tile.levels.push_back(level);
        tile.blocks.push_back(fourCC == "DXT5" ? dds.substr(at, size) : encodeDxt5Level(level));
        at += size;
    }
    while (tile.levels.back().width > 4 && tile.levels.back().height > 4)
    {
        tile.levels.push_back(halveBox(tile.levels.back()));
        tile.blocks.push_back(encodeDxt5Level(tile.levels.back()));
    }
    return true;
}

// Each tile on a multiple of its own sides, so that its blocks stay whole on every level it brings. Large ones first.
bool place(std::vector<Tile*>& tiles, int width, int height)
{
    const int kCell = 4;
    const int columns = width / kCell, rows = height / kCell;
    std::vector<char> taken(static_cast<size_t>(columns) * rows, 0);
    for (size_t i = 0; i < tiles.size(); ++i)
    {
        Tile& tile = *tiles[i];
        const int across = tile.width() / kCell, down = tile.height() / kCell;
        bool placed = false;
        for (int y = 0; !placed && y + down <= rows; y += down)
            for (int x = 0; !placed && x + across <= columns; x += across)
            {
                bool free = true;
                for (int r = 0; free && r < down; ++r)
                    for (int c = 0; free && c < across; ++c)
                        free = !taken[static_cast<size_t>(y + r) * columns + x + c];
                if (!free)
                    continue;
                for (int r = 0; r < down; ++r)
                    std::fill_n(taken.begin() + static_cast<size_t>(y + r) * columns + x, across, static_cast<char>(1));
                tile.x = x * kCell;
                tile.y = y * kCell;
                placed = true;
            }
        if (!placed)
            return false;
    }
    return true;
}

bool pack(std::vector<Tile*>& tiles, int& width, int& height)
{
    std::stable_sort(tiles.begin(), tiles.end(), [](const Tile* a, const Tile* b) {
        const int longA = std::max(a->width(), a->height()), longB = std::max(b->width(), b->height());
        return longA != longB ? longA > longB : a->width() * a->height() > b->width() * b->height();
    });
    for (int area = 16; area <= kLargestSide * kLargestSide; area *= 2)
        for (height = 4; height <= kLargestSide; height *= 2)
        {
            width = area / height;
            // Wide rather than high, as the pages the levels have.
            if (width >= height && width <= kLargestSide && width <= 8 * height && place(tiles, width, height))
                return true;
        }
    return false;
}

std::string drawPage(const std::vector<Tile*>& tiles, int width, int height)
{
    DdsImage image;
    image.width = width;
    image.height = height;
    image.pixels.assign(static_cast<size_t>(width) * height, 0u);
    std::string data;
    int levels = 0;
    for (;; ++levels)
    {
        std::string blocks = encodeDxt5Level(image);
        const int blocksAcross = (image.width + 3) / 4;
        for (size_t i = 0; i < tiles.size(); ++i)
        {
            const Tile& tile = *tiles[i];
            if (static_cast<size_t>(levels) >= tile.levels.size())
                continue;
            const DdsImage& from = tile.levels[levels];
            const int x = tile.x >> levels, y = tile.y >> levels;
            for (int row = 0; row < from.height; ++row)
                std::copy_n(from.pixels.begin() + static_cast<size_t>(row) * from.width, from.width,
                            image.pixels.begin() + static_cast<size_t>(y + row) * image.width + x);
            const size_t rowBytes = static_cast<size_t>(from.width / 4) * 16;
            for (int row = 0; row < from.height / 4; ++row)
                blocks.replace((static_cast<size_t>(y / 4 + row) * blocksAcross + x / 4) * 16, rowBytes, tile.blocks[levels],
                               row * rowBytes, rowBytes);
        }
        data += blocks;
        if (image.width == 1 && image.height == 1)
            break;
        image = halveBox(image);
    }
    return dxt5Header(width, height, levels + 1) + data;
}

} // namespace

bool UndergrowthAtlas::parse(const std::string& index, const std::string& page, std::string& error)
{
    std::vector<AtlasEntry> entries;
    if (!parseAtlasIndex(index, entries, error))
        return false;
    m_entries.swap(entries);
    m_page = page;
    return true;
}

const AtlasEntry* UndergrowthAtlas::find(const std::string& name) const
{
    for (size_t i = 0; i < m_entries.size(); ++i)
        if (m_entries[i].page == 0 && _stricmp(textureName(m_entries[i].texture).c_str(), name.c_str()) == 0)
            return &m_entries[i];
    return 0;
}

bool UndergrowthAtlas::add(const std::string& name, const std::string& dds, std::string& error)
{
    std::vector<Tile> tiles(m_entries.size() + 1);
    for (size_t i = 0; i < m_entries.size(); ++i)
    {
        std::string cut;
        tiles[i].entry = m_entries[i];
        if (m_entries[i].page != 0)
        {
            error = "the undergrowth atlas has more than one page";
            return false;
        }
        if (!cutAtlasTexture(m_page, m_entries[i], cut, error) || !readTile(cut, tiles[i], error))
        {
            error = "the undergrowth atlas: " + m_entries[i].texture + ": " + error;
            return false;
        }
    }
    tiles.back().entry.texture = kSourceFolder + name + ".dds";
    if (!readTile(dds, tiles.back(), error))
    {
        error = name + ".dds: " + error;
        return false;
    }
    std::vector<Tile*> order;
    for (size_t i = 0; i < tiles.size(); ++i)
        order.push_back(&tiles[i]);
    int width = 0, height = 0;
    if (!pack(order, width, height))
    {
        error = "the undergrowth's textures do not fit on one page of 2048 by 2048 with " + name;
        return false;
    }
    m_page = drawPage(order, width, height);
    m_entries.clear();
    for (size_t i = 0; i < tiles.size(); ++i)
    {
        AtlasEntry entry = tiles[i].entry;
        entry.rect[0] = static_cast<float>(tiles[i].x) / width;
        entry.rect[1] = static_cast<float>(tiles[i].y) / height;
        entry.rect[2] = static_cast<float>(tiles[i].width()) / width;
        entry.rect[3] = static_cast<float>(tiles[i].height()) / height;
        m_entries.push_back(entry);
    }
    return true;
}

std::string UndergrowthAtlas::index(const std::string& levelPath, const std::string& pageFile) const
{
    std::string folder = levelPath;                 // Levels\<level>, as the shipped files spell it
    std::replace(folder.begin(), folder.end(), '/', '\\');
    std::string out = "# " + folder + "/UndergrowthAtlas.tai\r\n"
                      "# <filename>\t\t<atlas filename>, <atlas idx>, <woffset>, <hoffset>, <width>, <height>\r\n\r\n";
    for (size_t i = 0; i < m_entries.size(); ++i)
    {
        const AtlasEntry& entry = m_entries[i];
        char place[96];
        std::snprintf(place, sizeof(place), ", 0, %g, %g, %g, %g\r\n", entry.rect[0], entry.rect[1], entry.rect[2], entry.rect[3]);
        out += entry.texture + "\t\t" + folder + "/" + pageFile + place;
    }
    return out;
}

} // namespace bf2editor
