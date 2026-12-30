// Code/Tools/BF2Editor/Framework/TextureEncode.cpp - see TextureEncode.h. Editor-only code.
#include "Framework/EditorConfig.h"
#include "Framework/TextureEncode.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace bf2editor
{

namespace
{

const unsigned kDxt1 = 0x31545844;
const unsigned kDxt5 = 0x35545844;

void putU32(std::string& out, unsigned value)
{
    out.append(reinterpret_cast<const char*>(&value), 4);
}

// nvdxt's header: the linear size always set, the mip count and the complex caps only with a chain.
std::string ddsHeader(int width, int height, unsigned fourCC, unsigned linearSize, int mipLevels)
{
    std::string out("DDS ");
    putU32(out, 124);
    putU32(out, 0x1007u | 0x80000u | (mipLevels ? 0x20000u : 0u));
    putU32(out, static_cast<unsigned>(height));
    putU32(out, static_cast<unsigned>(width));
    putU32(out, linearSize);
    putU32(out, 0);                                     // depth
    putU32(out, static_cast<unsigned>(mipLevels));
    for (int i = 0; i < 11; ++i)
        putU32(out, 0);
    putU32(out, 32);
    putU32(out, fourCC ? 0x4u : 0x40u);
    putU32(out, fourCC);
    putU32(out, fourCC ? 0u : 16u);
    putU32(out, fourCC ? 0u : 0xF800u);
    putU32(out, fourCC ? 0u : 0x07E0u);
    putU32(out, fourCC ? 0u : 0x001Fu);
    putU32(out, 0);
    putU32(out, mipLevels ? 0x401008u : 0x1000u);
    for (int i = 0; i < 4; ++i)
        putU32(out, 0);
    return out;
}

int clampInt(int value, int low, int high)
{
    return value < low ? low : (value > high ? high : value);
}

unsigned short pack565(const float c[3])
{
    const int r = clampInt(static_cast<int>(c[0] * 31.0f / 255.0f + 0.5f), 0, 31);
    const int g = clampInt(static_cast<int>(c[1] * 63.0f / 255.0f + 0.5f), 0, 63);
    const int b = clampInt(static_cast<int>(c[2] * 31.0f / 255.0f + 0.5f), 0, 31);
    return static_cast<unsigned short>((r << 11) | (g << 5) | b);
}

// The 8-bit channels a decoder expands a 565 colour to.
void expand565(unsigned short c, float out[3])
{
    const int r = (c >> 11) & 31;
    const int g = (c >> 5) & 63;
    const int b = c & 31;
    out[0] = static_cast<float>((r << 3) | (r >> 2));
    out[1] = static_cast<float>((g << 2) | (g >> 4));
    out[2] = static_cast<float>((b << 3) | (b >> 2));
}

// The four-colour palette of endpoints c0 > c1 and each texel's nearest entry; returns the squared error.
float fitIndices(const float px[16][3], unsigned short c0, unsigned short c1, unsigned char indices[16])
{
    float palette[4][3];
    expand565(c0, palette[0]);
    expand565(c1, palette[1]);
    for (int k = 0; k < 3; ++k)
    {
        palette[2][k] = (2.0f * palette[0][k] + palette[1][k]) / 3.0f;
        palette[3][k] = (palette[0][k] + 2.0f * palette[1][k]) / 3.0f;
    }
    float error = 0.0f;
    for (int i = 0; i < 16; ++i)
    {
        float best = 1e30f;
        for (int e = 0; e < 4; ++e)
        {
            float d = 0.0f;
            for (int k = 0; k < 3; ++k)
            {
                const float t = px[i][k] - palette[e][k];
                d += t * t;
            }
            if (d < best)
            {
                best = d;
                indices[i] = static_cast<unsigned char>(e);
            }
        }
        error += best;
    }
    return error;
}

// Endpoints that best reproduce the texels for the given indices (least squares, four-colour weights).
bool refineEndpoints(const float px[16][3], const unsigned char indices[16], float a[3], float b[3])
{
    static const float kWeight[4] = { 1.0f, 0.0f, 2.0f / 3.0f, 1.0f / 3.0f };
    float aa = 0.0f, ab = 0.0f, bb = 0.0f;
    float ap[3] = { 0.0f, 0.0f, 0.0f }, bp[3] = { 0.0f, 0.0f, 0.0f };
    for (int i = 0; i < 16; ++i)
    {
        const float w = kWeight[indices[i]];
        const float v = 1.0f - w;
        aa += w * w;
        ab += w * v;
        bb += v * v;
        for (int k = 0; k < 3; ++k)
        {
            ap[k] += w * px[i][k];
            bp[k] += v * px[i][k];
        }
    }
    const float determinant = aa * bb - ab * ab;
    if (std::fabs(determinant) < 1e-6f)
        return false;
    for (int k = 0; k < 3; ++k)
    {
        a[k] = (ap[k] * bb - bp[k] * ab) / determinant;
        b[k] = (bp[k] * aa - ap[k] * ab) / determinant;
    }
    return true;
}

void storeBlock(unsigned short c0, unsigned short c1, const unsigned char indices[16], unsigned char out[8])
{
    unsigned bits = 0;
    for (int i = 0; i < 16; ++i)
        bits |= static_cast<unsigned>(indices[i] & 3) << (2 * i);
    std::memcpy(out, &c0, 2);
    std::memcpy(out + 2, &c1, 2);
    std::memcpy(out + 4, &bits, 4);
}

// One 4 x 4 block of texels (0xAARRGGBB, rows top to bottom) as DXT1 colour.
void encodeBlock(const unsigned texels[16], unsigned char out[8])
{
    float px[16][3];
    float mean[3] = { 0.0f, 0.0f, 0.0f };
    for (int i = 0; i < 16; ++i)
    {
        px[i][0] = static_cast<float>((texels[i] >> 16) & 0xFF);
        px[i][1] = static_cast<float>((texels[i] >> 8) & 0xFF);
        px[i][2] = static_cast<float>(texels[i] & 0xFF);
        for (int k = 0; k < 3; ++k)
            mean[k] += px[i][k];
    }
    for (int k = 0; k < 3; ++k)
        mean[k] /= 16.0f;

    // The principal axis of the block's colours (power iteration on the covariance).
    float cov[3][3] = { { 0.0f } };
    for (int i = 0; i < 16; ++i)
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                cov[r][c] += (px[i][r] - mean[r]) * (px[i][c] - mean[c]);
    float axis[3] = { 1.0f, 1.0f, 1.0f };
    for (int iteration = 0; iteration < 8; ++iteration)
    {
        float next[3];
        for (int r = 0; r < 3; ++r)
            next[r] = cov[r][0] * axis[0] + cov[r][1] * axis[1] + cov[r][2] * axis[2];
        const float length = std::sqrt(next[0] * next[0] + next[1] * next[1] + next[2] * next[2]);
        if (length < 1e-6f)
            break;
        for (int r = 0; r < 3; ++r)
            axis[r] = next[r] / length;
    }
    float low = 0.0f, high = 0.0f;
    for (int i = 0; i < 16; ++i)
    {
        const float t = (px[i][0] - mean[0]) * axis[0] + (px[i][1] - mean[1]) * axis[1] + (px[i][2] - mean[2]) * axis[2];
        low = t < low ? t : low;
        high = t > high ? t : high;
    }
    float a[3], b[3];
    for (int k = 0; k < 3; ++k)
    {
        a[k] = mean[k] + axis[k] * high;
        b[k] = mean[k] + axis[k] * low;
    }

    unsigned short bestC0 = 0, bestC1 = 0;
    unsigned char bestIndices[16] = { 0 };
    float bestError = 1e30f;
    for (int pass = 0; pass < 3; ++pass)
    {
        unsigned short c0 = pack565(a);
        unsigned short c1 = pack565(b);
        if (c0 < c1)
        {
            const unsigned short t = c0;
            c0 = c1;
            c1 = t;
        }
        unsigned char indices[16];
        float error;
        if (c0 == c1)
        {
            // One colour: three-colour mode would make index 3 transparent, so every texel takes index 0.
            std::memset(indices, 0, sizeof(indices));
            float colour[3];
            expand565(c0, colour);
            error = 0.0f;
            for (int i = 0; i < 16; ++i)
                for (int k = 0; k < 3; ++k)
                    error += (px[i][k] - colour[k]) * (px[i][k] - colour[k]);
        }
        else
        {
            error = fitIndices(px, c0, c1, indices);
        }
        if (error < bestError)
        {
            bestError = error;
            bestC0 = c0;
            bestC1 = c1;
            std::memcpy(bestIndices, indices, sizeof(indices));
        }
        // The next pass takes the endpoints that best fit these indices: a for index 0, b for index 1.
        if (c0 == c1 || !refineEndpoints(px, indices, a, b))
            break;
    }
    storeBlock(bestC0, bestC1, bestIndices, out);
}

// The alpha half of a DXT5 block: the block's range in eight even steps.
void encodeAlpha(const unsigned texels[16], unsigned char out[8])
{
    int low = 255, high = 0;
    for (int i = 0; i < 16; ++i)
    {
        const int a = static_cast<int>(texels[i] >> 24);
        low = a < low ? a : low;
        high = a > high ? a : high;
    }
    static const unsigned kIndexOfStep[8] = { 1, 7, 6, 5, 4, 3, 2, 0 };
    unsigned long long bits = 0;
    for (int i = 0; i < 16 && high > low; ++i)
    {
        const int above = static_cast<int>(texels[i] >> 24) - low;
        const int step = (above * 7 * 2 + (high - low)) / (2 * (high - low));
        bits |= static_cast<unsigned long long>(kIndexOfStep[step]) << (3 * i);
    }
    out[0] = static_cast<unsigned char>(high);
    out[1] = static_cast<unsigned char>(low);
    for (int i = 0; i < 6; ++i)
        out[2 + i] = static_cast<unsigned char>(bits >> (8 * i));
}

std::string encodeLevel(const DdsImage& image, bool alpha)
{
    const int blocksX = (image.width + 3) / 4;
    const int blocksY = (image.height + 3) / 4;
    const size_t blockBytes = alpha ? 16 : 8;
    std::string out(static_cast<size_t>(blocksX) * blocksY * blockBytes, '\0');
    for (int by = 0; by < blocksY; ++by)
    {
        for (int bx = 0; bx < blocksX; ++bx)
        {
            unsigned texels[16];
            for (int y = 0; y < 4; ++y)
            {
                const int sy = by * 4 + y < image.height ? by * 4 + y : image.height - 1;
                for (int x = 0; x < 4; ++x)
                {
                    const int sx = bx * 4 + x < image.width ? bx * 4 + x : image.width - 1;
                    texels[y * 4 + x] = image.pixels[static_cast<size_t>(sy) * image.width + sx];
                }
            }
            unsigned char* const block =
                reinterpret_cast<unsigned char*>(&out[(static_cast<size_t>(by) * blocksX + bx) * blockBytes]);
            if (alpha)
                encodeAlpha(texels, block);
            encodeBlock(texels, block + blockBytes - 8);
        }
    }
    return out;
}

} // namespace

DdsImage halveBox(const DdsImage& image)
{
    DdsImage out;
    out.width = image.width > 1 ? image.width / 2 : 1;
    out.height = image.height > 1 ? image.height / 2 : 1;
    out.pixels.resize(static_cast<size_t>(out.width) * out.height);
    for (int y = 0; y < out.height; ++y)
    {
        for (int x = 0; x < out.width; ++x)
        {
            const int x0 = image.width > 1 ? 2 * x : 0;
            const int y0 = image.height > 1 ? 2 * y : 0;
            const int x1 = image.width > 1 ? x0 + 1 : x0;
            const int y1 = image.height > 1 ? y0 + 1 : y0;
            const unsigned t[4] = { image.pixels[static_cast<size_t>(y0) * image.width + x0],
                                    image.pixels[static_cast<size_t>(y0) * image.width + x1],
                                    image.pixels[static_cast<size_t>(y1) * image.width + x0],
                                    image.pixels[static_cast<size_t>(y1) * image.width + x1] };
            unsigned value = 0;
            for (int shift = 0; shift < 32; shift += 8)
            {
                unsigned sum = 0;
                for (int k = 0; k < 4; ++k)
                    sum += (t[k] >> shift) & 0xFF;
                value |= ((sum + 2) / 4) << shift;
            }
            out.pixels[static_cast<size_t>(y) * out.width + x] = value;
        }
    }
    return out;
}

std::string encodeDxt1(const DdsImage& image, bool mipmaps)
{
    int levels = 1;
    if (mipmaps)
        for (int w = image.width, h = image.height; w > 1 || h > 1; w = w > 1 ? w / 2 : 1, h = h > 1 ? h / 2 : 1)
            ++levels;
    std::string out = ddsHeader(image.width, image.height, kDxt1,
                                static_cast<unsigned>(((image.width + 3) / 4) * ((image.height + 3) / 4) * 8),
                                mipmaps ? levels : 0);
    DdsImage level = image;
    for (int i = 0; i < levels; ++i)
    {
        out += encodeLevel(level, false);
        if (i + 1 < levels)
            level = halveBox(level);
    }
    return out;
}

std::string encodeDxt5Level(const DdsImage& image)
{
    return encodeLevel(image, true);
}

std::string dxt5Header(int width, int height, int levels)
{
    return ddsHeader(width, height, kDxt5, static_cast<unsigned>(((width + 3) / 4) * ((height + 3) / 4) * 16), levels);
}

std::string encodeR5G6B5(const DdsImage& image)
{
    std::string out = ddsHeader(image.width, image.height, 0, static_cast<unsigned>(image.width * image.height * 2), 0);
    out.reserve(out.size() + image.pixels.size() * 2);
    for (size_t i = 0; i < image.pixels.size(); ++i)
    {
        const unsigned p = image.pixels[i];
        const float c[3] = { static_cast<float>((p >> 16) & 0xFF), static_cast<float>((p >> 8) & 0xFF),
                             static_cast<float>(p & 0xFF) };
        const unsigned short v = pack565(c);
        out.append(reinterpret_cast<const char*>(&v), 2);
    }
    return out;
}

DdsImage paintBesideRoads(const DdsImage& game, const DdsImage& before, const DdsImage& after)
{
    const int kCompressionNoise = 16;       // DXT1 moves a channel this far without a road there
    DdsImage out = game;
    for (size_t i = 0; i < out.pixels.size(); ++i)
    {
        if (((before.pixels[i] ^ after.pixels[i]) & 0x00FFFFFFu) == 0)
            continue;
        bool road = false;
        for (int shift = 0; shift < 24; shift += 8)
            road = road || std::abs(static_cast<int>((game.pixels[i] >> shift) & 255)
                                    - static_cast<int>((before.pixels[i] >> shift) & 255)) > kCompressionNoise;
        if (!road)
            out.pixels[i] = after.pixels[i];
    }
    return out;
}

std::string encodeChanged(const std::string& file, const DdsImage& picture, const std::vector<char>& changed,
                          const std::function<std::string(const DdsImage&)>& encode)
{
    const size_t kHeader = 128;
    DdsImage game;
    std::string error;
    if (!game.read(file, error) || game.width != picture.width || game.height != picture.height
        || changed.size() != picture.pixels.size())
        return encode(picture);
    for (size_t i = 0; i < game.pixels.size(); ++i)
        if (changed[i])
            game.pixels[i] = picture.pixels[i];
    const std::string painted = encode(game);
    // The mip count and the pixel format.
    if (painted.size() != file.size() || file.compare(28, 4, painted, 28, 4) != 0 || file.compare(76, 32, painted, 76, 32) != 0)
        return painted;

    const bool blocks = file.compare(84, 4, "DXT1") == 0;
    const int side = blocks ? 4 : 1;
    const size_t bytes = blocks ? 8 : 2;
    std::string out = file;
    // A block of mip `level` covers the texels whose place shifted by the level lies in it.
    size_t at = kHeader;
    for (int level = 0; at < out.size(); ++level)
    {
        const int width = std::max(1, game.width >> level), height = std::max(1, game.height >> level);
        const int across = (width + side - 1) / side, down = (height + side - 1) / side;
        std::vector<char> touched(static_cast<size_t>(across) * down, 0);
        for (int y = 0; y < game.height; ++y)
            for (int x = 0; x < game.width; ++x)
                if (changed[static_cast<size_t>(y) * game.width + x])
                    touched[static_cast<size_t>(std::min(y >> level, height - 1) / side) * across
                            + std::min(x >> level, width - 1) / side] = 1;
        for (size_t block = 0; block < touched.size(); ++block, at += bytes)
            if (touched[block])
                out.replace(at, bytes, painted, at, bytes);
    }
    return out;
}

std::string encodePaint(const std::string& file, const DdsImage& before, const DdsImage& after,
                        const std::function<std::string(const DdsImage&)>& encode)
{
    if (before.pixels.size() != after.pixels.size())
        return encode(after);
    std::vector<char> changed(after.pixels.size());
    for (size_t i = 0; i < changed.size(); ++i)
        changed[i] = ((before.pixels[i] ^ after.pixels[i]) & 0x00FFFFFFu) != 0;
    return encodeChanged(file, after, changed, encode);
}

void markCircle(std::vector<char>& texels, int size, float x, float z, float radius)
{
    const float reach = radius + 1.0f;
    const int x0 = std::max(0, static_cast<int>(std::floor(x - reach)));
    const int x1 = std::min(size - 1, static_cast<int>(std::ceil(x + reach)));
    const int z0 = std::max(0, static_cast<int>(std::floor(z - reach)));
    const int z1 = std::min(size - 1, static_cast<int>(std::ceil(z + reach)));
    for (int row = z0; row <= z1; ++row)
    {
        for (int column = x0; column <= x1; ++column)
        {
            const float dx = static_cast<float>(column) + 0.5f - x, dz = static_cast<float>(row) + 0.5f - z;
            if (dx * dx + dz * dz <= reach * reach)
                texels[static_cast<size_t>(row) * size + column] = 1;
        }
    }
}

} // namespace bf2editor
