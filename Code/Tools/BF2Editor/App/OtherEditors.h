// Other running copies of this editor: two of them can save over each other. Each process announces itself, and the level
// folder it has open, with a named mutex that ends with the process. Editor-only code (D3).
#ifndef BF2EDITOR_APP_OTHEREDITORS_H
#define BF2EDITOR_APP_OTHEREDITORS_H

#include "Framework/EditorConfig.h"

#include <string>

namespace bf2editor
{

// This process runs the editor; with a folder, it has that level open.
void announceEditor(const std::string& levelFolder = std::string());
// Whether another process does. The one that started this one does not count: it is closing (a restart).
bool otherEditorRuns(const std::string& levelFolder = std::string());

} // namespace bf2editor

#endif // BF2EDITOR_APP_OTHEREDITORS_H
