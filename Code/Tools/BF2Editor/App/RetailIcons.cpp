// Code/Tools/BF2Editor/App/RetailIcons.cpp - see RetailIcons.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/RetailIcons.h"

#include "App/TestHarness.h"
#include "Framework/EditorLog.h"

#include "imgui.h"

#include <windows.h>
#include <d3d9.h>

#include <cstdint>
#include <cstring>
#include <vector>

namespace bf2editor
{

namespace RetailIcons
{

namespace
{

const int kCell = 16;       // pixels

struct Source
{
    const char* file;       // from the game folder the editor runs in
    int         bitmap;     // its RT_BITMAP id
    int         mask;       // the bitmap that is dark where the picture is solid; 0: the first pixel is the background
};
// Strip's pictures, then Small's.
const Source kSources[] = {
    { "BF2Editor.exe", 144, 0 },
    { "bf2editor\\Plugin\\LevelEditor.dll", 109, 0 },
    { "bf2editor\\Plugin\\TerrainEditor.dll", 125, 0 },
    { "bf2editor\\Plugin\\Import.dll", 103, 0 },
    { "bf2editor\\Plugin\\ConsoleUI.dll", 103, 0 },
    { "BF2Editor.exe", 253, 254 },
    { "BF2Editor.exe", 251, 252 },
    { "BF2Editor.exe", 166, 165 },
    { "BF2Editor.exe", 154, 155 },
    { "BF2Editor.exe", 164, 163 },
    { "BF2Editor.exe", 152, 153 },
    { "BF2Editor.exe", 183, 182 },
};
const int kPictures = sizeof(kSources) / sizeof(kSources[0]);
const int kFirstSmall = 5;

struct Picture
{
    IDirect3DTexture9* texture = 0;
    int                width = 0;
    int                height = 0;
    bool               tried = false;
};
Picture g_pictures[kPictures];
IDirect3DDevice9* g_device = 0;

// A bitmap resource as rows of B, G, R, unused from the top; empty when it is missing.
std::vector<unsigned char> pixels(HMODULE module, int id, int& width, int& height)
{
    std::vector<unsigned char> found;
    const HBITMAP bitmap = static_cast<HBITMAP>(LoadImageA(module, MAKEINTRESOURCEA(id), IMAGE_BITMAP, 0, 0,
                                                           LR_CREATEDIBSECTION));
    BITMAP info;
    if (bitmap && GetObjectA(bitmap, sizeof(info), &info))
    {
        width = info.bmWidth;
        height = info.bmHeight;
        BITMAPINFO wanted = {};
        wanted.bmiHeader.biSize = sizeof(wanted.bmiHeader);
        wanted.bmiHeader.biWidth = width;
        wanted.bmiHeader.biHeight = -height;
        wanted.bmiHeader.biPlanes = 1;
        wanted.bmiHeader.biBitCount = 32;
        found.resize(static_cast<size_t>(width) * height * 4);
        const HDC screen = GetDC(0);
        if (!GetDIBits(screen, bitmap, 0, height, found.data(), &wanted, DIB_RGB_COLORS))
            found.clear();
        ReleaseDC(0, screen);
    }
    if (bitmap)
        DeleteObject(bitmap);
    return found;
}

void load(const Source& source, Picture& to)
{
    const HMODULE module = LoadLibraryExA(source.file, 0, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!module)
        return;
    int width = 0, height = 0, maskWidth = 0, maskHeight = 0;
    std::vector<unsigned char> image = pixels(module, source.bitmap, width, height);
    const std::vector<unsigned char> mask = source.mask ? pixels(module, source.mask, maskWidth, maskHeight)
                                                        : std::vector<unsigned char>();
    FreeLibrary(module);
    if (image.empty() || (source.mask && mask.size() != image.size()))
        return;
    const unsigned char key[3] = { image[0], image[1], image[2] };
    for (size_t i = 0; i < image.size(); i += 4)
        image[i + 3] = (source.mask ? mask[i] > 127 : std::memcmp(&image[i], key, 3) == 0) ? 0 : 255;
    D3DLOCKED_RECT locked;
    if (FAILED(g_device->CreateTexture(width, height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &to.texture, 0)))
        return;
    if (FAILED(to.texture->LockRect(0, &locked, 0, 0)))
    {
        to.texture->Release();
        to.texture = 0;
        return;
    }
    for (int y = 0; y < height; ++y)
        std::memcpy(static_cast<unsigned char*>(locked.pBits) + y * locked.Pitch, &image[static_cast<size_t>(y) * width * 4],
                    static_cast<size_t>(width) * 4);
    to.texture->UnlockRect(0);
    to.width = width;
    to.height = height;
}

const Picture& picture(int index)
{
    Picture& found = g_pictures[index];
    if (!found.tried && g_device)
    {
        found.tried = true;
        load(kSources[index], found);
        if (!found.texture)
            logLine(LogLevel::Info, "pictures: %s has no picture %d", kSources[index].file, kSources[index].bitmap);
    }
    return found;
}

const Picture& picture(Strip strip)
{
    return picture(static_cast<int>(strip));
}

const Picture& picture(Small icon)
{
    return picture(kFirstSmall + static_cast<int>(icon));
}

ImTextureRef reference(const Picture& from)
{
    return ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(from.texture)));
}

// A flat button until it is pressed in or under the pointer.
bool flatButton(const Picture& from, const char* label, bool active, ImVec2 size, ImVec2 corner, ImVec2 opposite)
{
    ImGui::PushStyleColor(ImGuiCol_Button, active ? ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive) : ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, active ? 1.0f : 0.0f);
    const bool clicked = from.texture ? ImGui::ImageButton(label, reference(from), size, corner, opposite)
                                      : ImGui::Button(label);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    noteTestItem(label);
    ImGui::SetItemTooltip("%s", label);
    return clicked;
}

} // namespace

void setDevice(IDirect3DDevice9* device)
{
    for (int i = 0; i < kPictures; ++i)
    {
        if (g_pictures[i].texture)
            g_pictures[i].texture->Release();
        g_pictures[i] = Picture();
    }
    g_device = device;
}

bool button(Strip strip, int cell, const char* label, bool active)
{
    const Picture& from = picture(strip);
    const float step = from.texture ? static_cast<float>(kCell) / from.width : 0.0f;
    return flatButton(from, label, active, ImVec2(kCell, kCell), ImVec2(cell * step, 0.0f), ImVec2((cell + 1) * step, 1.0f));
}

bool button(Small icon, const char* label)
{
    const Picture& from = picture(icon);
    return flatButton(from, label, false, ImVec2(static_cast<float>(from.width), static_cast<float>(from.height)),
                      ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f));
}

bool image(Strip strip, int cell, float size)
{
    const Picture& from = picture(strip);
    if (!from.texture)
        return false;
    const float step = static_cast<float>(kCell) / from.width;
    ImGui::Image(reference(from), ImVec2(size, size), ImVec2(cell * step, 0.0f), ImVec2((cell + 1) * step, 1.0f));
    return true;
}

void draw(Small icon, const ImVec2& at)
{
    const Picture& from = picture(icon);
    if (from.texture)
        ImGui::GetWindowDrawList()->AddImage(reference(from), at, ImVec2(at.x + from.width, at.y + from.height));
}

} // namespace RetailIcons

} // namespace bf2editor
