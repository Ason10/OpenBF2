// The list the original editor's Resources and TweakerBar panels share: framed rows with a green strip of plus and
// minus boxes on the left, a picture and a name to a row, dotted lines from a row to the rows under it, and in the
// TweakerBar a second column for values. [CHOSEN, not recovered] Editor-only code.
#ifndef BF2EDITOR_APP_CLASSICLIST_H
#define BF2EDITOR_APP_CLASSICLIST_H

#include "Framework/EditorConfig.h"

#include "App/RetailIcons.h"

#include <string>
#include <vector>

namespace bf2editor
{

class ClassicList
{
public:
    // The list fills what is left of the panel. `values` adds the second column. Always followed by end().
    void begin(const char* id, bool values);
    void end();

    // A row with rows under it; those are wanted, and close() after them, when true. `id` is the row's own among its
    // siblings. The outermost rows are the bold ones. Its box or a double click opens and closes it; without `filled`
    // neither does.
    bool branch(const char* id, const std::string& label, RetailIcons::Small icon, bool selected = false,
                bool filled = true, bool openAtFirst = false);
    void close();
    // The next branch opens, whatever it was.
    void openNext() { m_openNext = true; }

    // A row with nothing under it; true when it was clicked.
    bool leaf(const char* id, const std::string& label, RetailIcons::Small icon, bool selected = false);

    // Scrolls just far enough to show the last row.
    void scrollHere();
    // Scrolls the last row to the top, as far as the rows below it allow.
    void scrollToTop();

    // Whether the last row's name was clicked, and whether the row is an item (it is not while scrolled out of view).
    bool clicked() const { return m_clicked; }
    bool visible() const { return m_visible; }

    // Puts the next widget in the last row's value column; false when the row is scrolled out of view. After true,
    // endValue() goes on with the rows.
    bool value();
    void endValue();

private:
    void row(const char* id, const std::string& label, RetailIcons::Small icon, bool selected, bool box, bool& open);
    float iconX(size_t depth) const;

    float              m_left = 0.0f;
    float              m_right = 0.0f;
    float              m_split = 0.0f;      // where the value column starts; 0 without one
    float              m_top = 0.0f;        // the last row's
    float              m_next = 0.0f;       // the next row's top
    size_t             m_depth = 0;
    unsigned           m_marks = 0;         // where the marked row of a list with values is kept
    std::vector<float> m_lineFrom;          // by depth: where the dotted line to the next row starts
    bool               m_openNext = false;
    bool               m_clicked = false;
    bool               m_visible = false;
};

} // namespace bf2editor

#endif // BF2EDITOR_APP_CLASSICLIST_H
