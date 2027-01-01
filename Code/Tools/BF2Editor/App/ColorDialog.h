// Code/Tools/BF2Editor/App/ColorDialog.h - Windows' own colour dialog for a colour the console writes as r/g/b.
// Editor-only code (D3).
#ifndef BF2EDITOR_APP_COLORDIALOG_H
#define BF2EDITOR_APP_COLORDIALOG_H

#include "Framework/EditorConfig.h"

#include <string>
#include <vector>

namespace bf2editor
{

// A colour as the dialog shows it, each part in 0..255, and what it is multiplied with: a light brighter than white keeps its
// brightness there. 1 when no part is above `scale`. The original starts at the next whole number instead
// [CHOSEN, not recovered]: this way the brightest part stays what it is when another colour is chosen.
struct DialogColor
{
    int   parts[3];
    float intensity;
};
DialogColor dialogColor(const std::vector<std::string>& parts, float scale);

// True when another colour was chosen, as text in `value`. A colour in 0..1 has its intensity in a field of the dialog.
bool chooseColor(void* owner, const std::vector<std::string>& parts, float scale, std::string& value);

} // namespace bf2editor

#endif // BF2EDITOR_APP_COLORDIALOG_H
