// Code/Tools/BF2Editor/App/ColorDialog.cpp - see ColorDialog.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/ColorDialog.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace bf2editor
{

namespace
{

enum { IntensityField = 0x4B1 };

// Adds the intensity's field under the dialog's buttons, and reads it when OK is pressed.
UINT_PTR CALLBACK intensityHook(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_INITDIALOG)
    {
        float* const intensity = reinterpret_cast<float*>(reinterpret_cast<CHOOSECOLORA*>(lParam)->lCustData);
        SetPropA(dialog, "intensity", intensity);
        RECT window, client, unit = { 0, 0, 4, 8 };
        GetWindowRect(dialog, &window);
        GetClientRect(dialog, &client);
        MapDialogRect(dialog, &unit);
        const int line = unit.bottom * 2, left = unit.right, top = client.bottom + unit.bottom / 4;
        SetWindowPos(dialog, 0, 0, 0, window.right - window.left, window.bottom - window.top + line, SWP_NOMOVE | SWP_NOZORDER);
        char text[32];
        std::snprintf(text, sizeof(text), "%.4g", *intensity);
        const HWND label = CreateWindowExA(0, "STATIC", "Intensity:", WS_CHILD | WS_VISIBLE, left, top + unit.bottom / 4,
                                           unit.right * 10, unit.bottom, dialog, 0, 0, 0);
        const HWND field = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                           left + unit.right * 10, top, unit.right * 12, unit.bottom * 3 / 2, dialog,
                                           reinterpret_cast<HMENU>(static_cast<INT_PTR>(IntensityField)), 0, 0);
        const LRESULT font = SendMessageA(dialog, WM_GETFONT, 0, 0);
        SendMessageA(label, WM_SETFONT, font, 0);
        SendMessageA(field, WM_SETFONT, font, 0);
    }
    else if (message == WM_COMMAND && LOWORD(wParam) == IDOK)
    {
        char text[32] = "";
        GetDlgItemTextA(dialog, IntensityField, text, sizeof(text));
        char* end = 0;
        const float typed = std::strtof(text, &end);
        if (end == text || *end != 0 || !(typed > 0.0f && typed < 1000.0f))
        {
            MessageBeep(MB_ICONWARNING);
            SetFocus(GetDlgItem(dialog, IntensityField));
            return 1;
        }
        // Its text rounds: one that was not typed in stays exact.
        char before[32];
        float& intensity = *static_cast<float*>(GetPropA(dialog, "intensity"));
        std::snprintf(before, sizeof(before), "%.4g", intensity);
        if (std::string(before) != text)
            intensity = typed;
    }
    else if (message == WM_DESTROY)
        RemovePropA(dialog, "intensity");
    return 0;
}

} // namespace

DialogColor dialogColor(const std::vector<std::string>& parts, float scale)
{
    float values[3] = { 0.0f, 0.0f, 0.0f };
    DialogColor color = { { 0, 0, 0 }, 1.0f };
    for (size_t i = 0; i < 3 && i < parts.size(); ++i)
    {
        values[i] = static_cast<float>(std::atof(parts[i].c_str())) / scale;
        color.intensity = std::max(color.intensity, values[i]);
    }
    for (int i = 0; i < 3; ++i)
        color.parts[i] = std::max(static_cast<int>(values[i] / color.intensity * 255.0f + 0.5f), 0);
    return color;
}

bool chooseColor(void* owner, const std::vector<std::string>& parts, float scale, std::string& value)
{
    static COLORREF custom[16] = {};
    const DialogColor before = dialogColor(parts, scale);
    float intensity = before.intensity;
    CHOOSECOLORA dialog = {};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = static_cast<HWND>(owner);
    dialog.rgbResult = RGB(before.parts[0], before.parts[1], before.parts[2]);
    dialog.lpCustColors = custom;
    dialog.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (scale == 1.0f)
    {
        dialog.Flags |= CC_ENABLEHOOK;
        dialog.lCustData = reinterpret_cast<LPARAM>(&intensity);
        dialog.lpfnHook = intensityHook;
    }
    const COLORREF shown = dialog.rgbResult;
    if (!ChooseColorA(&dialog) || (dialog.rgbResult == shown && intensity == before.intensity))
        return false;
    const float part = scale * intensity / 255.0f;
    char text[96];
    std::snprintf(text, sizeof(text), "%.4g/%.4g/%.4g", GetRValue(dialog.rgbResult) * part,
                  GetGValue(dialog.rgbResult) * part, GetBValue(dialog.rgbResult) * part);
    value = text;
    return true;
}

} // namespace bf2editor
