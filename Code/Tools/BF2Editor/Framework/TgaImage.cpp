// Code/Tools/BF2Editor/Framework/TgaImage.cpp - see TgaImage.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "Framework/TgaImage.h"

#include <algorithm>

namespace bf2editor
{

namespace
{

const size_t kHeaderSize = 18;
const int kMaxSide = 8192;

unsigned texelAt(const unsigned char* p, int bytesPerTexel)
{
    if (bytesPerTexel == 1)
        return 0xFF000000u | (p[0] * 0x010101u);
    return (bytesPerTexel == 4 ? static_cast<unsigned>(p[3]) << 24 : 0xFF000000u)
         | (static_cast<unsigned>(p[2]) << 16) | (static_cast<unsigned>(p[1]) << 8) | p[0];
}

} // namespace

bool readTga(const std::string& bytes, DdsImage& image, std::string& error)
{
    if (bytes.size() < kHeaderSize)
    {
        error = "not a TGA picture (too short)";
        return false;
    }
    const unsigned char* const data = reinterpret_cast<const unsigned char*>(bytes.data());
    const int type = data[2], bits = data[16];
    const bool packed = type == 10 || type == 11;
    const bool colour = (type == 2 || type == 10) && (bits == 24 || bits == 32);
    const bool grey = (type == 3 || type == 11) && bits == 8;
    if (data[1] != 0 || (!colour && !grey))
    {
        error = "the TGA picture must be 24- or 32-bit colour or 8-bit grey, without a palette";
        return false;
    }
    const int width = data[12] | (data[13] << 8);
    const int height = data[14] | (data[15] << 8);
    if (width < 1 || height < 1 || width > kMaxSide || height > kMaxSide)
    {
        error = "the TGA picture's sides must be 1 to " + std::to_string(kMaxSide);
        return false;
    }
    const bool topFirst = (data[17] & 0x20) != 0, rightFirst = (data[17] & 0x10) != 0;
    const size_t step = static_cast<size_t>(bits / 8);
    const size_t total = static_cast<size_t>(width) * height;
    size_t at = kHeaderSize + data[0];
    DdsImage read;
    read.width = width;
    read.height = height;
    read.pixels.resize(total);
    size_t done = 0;
    while (done < total)
    {
        size_t count = total - done;
        bool repeated = false;
        if (packed)
        {
            if (at >= bytes.size())
                break;
            repeated = (data[at] & 0x80) != 0;
            count = std::min(count, static_cast<size_t>(data[at] & 0x7F) + 1);
            ++at;
        }
        const size_t needed = repeated ? step : count * step;
        if (at > bytes.size() || bytes.size() - at < needed)
            break;
        for (size_t i = 0; i < count; ++i, ++done)
        {
            const int column = static_cast<int>(done % width), row = static_cast<int>(done / width);
            read.pixels[static_cast<size_t>(topFirst ? row : height - 1 - row) * width
                        + (rightFirst ? width - 1 - column : column)]
                = texelAt(data + at + (repeated ? 0 : i * step), static_cast<int>(step));
        }
        at += needed;
    }
    if (done < total)
    {
        error = "the TGA picture ends early";
        return false;
    }
    image.width = width;
    image.height = height;
    image.pixels.swap(read.pixels);
    return true;
}

DdsImage terrainTile(const DdsImage& image, int patches, int x, int z)
{
    DdsImage tile;
    tile.width = image.width / patches;
    tile.height = image.height / patches;
    tile.pixels.reserve(static_cast<size_t>(tile.width) * tile.height);
    for (int row = 0; row < tile.height; ++row)
    {
        const std::vector<unsigned>::const_iterator from =
            image.pixels.begin() + static_cast<size_t>(image.height - 1 - z * tile.height - row) * image.width
            + x * tile.width;
        tile.pixels.insert(tile.pixels.end(), from, from + tile.width);
    }
    return tile;
}

} // namespace bf2editor
