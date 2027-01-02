// Code/Tools/BF2Editor/App/PictureFile.cpp - see PictureFile.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/PictureFile.h"

#include "Framework/DdsImage.h"
#include "Framework/TgaImage.h"

#include <windows.h>
#include <wincodec.h>

#include <cstdio>

namespace bf2editor
{

namespace
{

template <class T>
struct Held
{
    T* p = 0;
    ~Held() { if (p) p->Release(); }
};

bool readBytes(const std::string& path, std::string& bytes)
{
    std::FILE* const file = std::fopen(path.c_str(), "rb");
    if (!file)
        return false;
    bytes.clear();
    char block[65536];
    for (size_t got; (got = std::fread(block, 1, sizeof(block), file)) != 0;)
        bytes.append(block, got);
    const bool whole = !std::ferror(file);
    std::fclose(file);
    return whole;
}

bool decodeWithWindows(std::string& bytes, DdsImage& image)
{
    Held<IWICImagingFactory> factory;
    Held<IWICStream> stream;
    Held<IWICBitmapDecoder> decoder;
    Held<IWICBitmapFrameDecode> frame;
    Held<IWICBitmapSource> bgra;
    UINT width = 0, height = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, 0, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory,
                                reinterpret_cast<void**>(&factory.p)))
        || FAILED(factory.p->CreateStream(&stream.p))
        || FAILED(stream.p->InitializeFromMemory(reinterpret_cast<BYTE*>(&bytes[0]), static_cast<DWORD>(bytes.size())))
        || FAILED(factory.p->CreateDecoderFromStream(stream.p, 0, WICDecodeMetadataCacheOnDemand, &decoder.p))
        || FAILED(decoder.p->GetFrame(0, &frame.p))
        || FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA, frame.p, &bgra.p))
        || FAILED(bgra.p->GetSize(&width, &height)) || !width || !height || width > 8192 || height > 8192)
        return false;
    image.width = static_cast<int>(width);
    image.height = static_cast<int>(height);
    image.pixels.resize(width * height);
    return SUCCEEDED(bgra.p->CopyPixels(0, width * 4, width * height * 4, reinterpret_cast<BYTE*>(image.pixels.data())));
}

bool powerOfTwo(int side) { return side > 0 && (side & (side - 1)) == 0; }

} // namespace

bool readAsDds(const std::string& file, std::string& dds, std::string& error)
{
    std::string bytes;
    if (!readBytes(file, bytes) || bytes.empty())
    {
        error = "cannot read " + file;
        return false;
    }
    if (bytes.compare(0, 4, "DDS ") == 0)
    {
        dds.swap(bytes);
        return true;
    }
    DdsImage image;
    const size_t dot = file.rfind('.');
    if (dot != std::string::npos && _stricmp(file.c_str() + dot, ".tga") == 0)
    {
        if (!readTga(bytes, image, error))
            return false;
    }
    else
    {
        const HRESULT com = CoInitializeEx(0, COINIT_APARTMENTTHREADED);
        const bool read = decodeWithWindows(bytes, image);
        if (SUCCEEDED(com))
            CoUninitialize();
        if (!read)
        {
            error = file + " is not a picture the editor can read (dds, tga, bmp, gif, jpg, png, tif)";
            return false;
        }
    }
    if (!powerOfTwo(image.width) || !powerOfTwo(image.height))
    {
        error = file + " is " + std::to_string(image.width) + " x " + std::to_string(image.height)
              + ": a texture's sides must be powers of two (256, 512, 1024, ...)";
        return false;
    }
    dds = image.write();
    return true;
}

} // namespace bf2editor
