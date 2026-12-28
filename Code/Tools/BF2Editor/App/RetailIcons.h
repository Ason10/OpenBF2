// Pictures for the original editor's layout, read at run time from the retail editor's own files in the user's install
// (BF2Editor.exe and its plugins). Nothing of them is kept in this repository; without the files a button shows its
// name and a list row has no picture. Editor-only code.
#ifndef BF2EDITOR_APP_RETAILICONS_H
#define BF2EDITOR_APP_RETAILICONS_H

#include "Framework/EditorConfig.h"

struct IDirect3DDevice9;
struct ImVec2;

namespace bf2editor
{

namespace RetailIcons
{

// The retail toolbar strips. Each is a row of 16x16 cells.
enum class Strip
{
    Main,       // blank, new, load, save, save all
    Level,      // select, move, rotate, paint, measure, road, combat area
    Terrain,    // modify, smooth, level, platform, random, texture, undergrowth, overgrowth
    Import,     // two import buttons
    Console     // three blanks, run, clear
};

// The single pictures of the lists.
enum class Small
{
    Mod,
    Editor,
    Dot,
    Folder,
    Documents,
    Document,
    Add
};

// The device the pictures are made on (EditorApp, once the renderer is up); 0 releases them.
void setDevice(IDirect3DDevice9* device);

// A toolbar button for one cell, or for `label` when the strip is missing; pressed in while `active`. True when clicked.
bool button(Strip strip, int cell, const char* label, bool active);
bool button(Small icon, const char* label);

// The cell alone, `size` pixels square. False, with nothing drawn, when the strip is missing.
bool image(Strip strip, int cell, float size);

// The picture at its own size in the current window, its corner at `at` on the screen. No item of its own.
void draw(Small icon, const ImVec2& at);

} // namespace RetailIcons

} // namespace bf2editor

#endif // BF2EDITOR_APP_RETAILICONS_H
