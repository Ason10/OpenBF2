#ifndef BF2EDITOR_APP_CAPTUREROUTEVIEW_H
#define BF2EDITOR_APP_CAPTUREROUTEVIEW_H

#include "Framework/EditorConfig.h"

struct ImVec2;

namespace bf2editor
{

class EditSession;

// Draws the capture routes the overlay options ask for, under the panels: a line from each order to the next, the
// flags' orders, and more about the flag that is selected or under the cursor.
void drawCaptureRoutes(EditSession& session, const float viewProjection[16], const ImVec2& viewPos);

} // namespace bf2editor

#endif // BF2EDITOR_APP_CAPTUREROUTEVIEW_H
