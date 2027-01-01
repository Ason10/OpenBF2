// Code/Tools/BF2Editor/App/ClassicList.cpp - see ClassicList.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/ClassicList.h"

#include "App/ClassicLayout.h"
#include "App/TestHarness.h"

#include "imgui.h"
#include "imgui_internal.h"     // GetCurrentWindow

#include <algorithm>
#include <cmath>

namespace bf2editor
{

namespace
{

const float kStrip = 17.0f;         // the plus and minus boxes' strip
const float kRow = 21.0f;
const float kTopRow = 25.0f;
const float kIcon = 14.0f;
const float kIndent = 14.0f;

const ImU32 kLine = IM_COL32(51, 51, 53, 255);
const ImU32 kStripColour = IM_COL32(169, 192, 172, 255);
const ImU32 kRowColour = IM_COL32(238, 238, 242, 255);
const ImU32 kTopColour = IM_COL32(222, 222, 224, 255);
const ImU32 kSelectedColour = IM_COL32(186, 183, 191, 255);

// `text` cut to `room` pixels, "..." at its end; `cut` tells whether it was.
std::string fitted(const std::string& text, float room, bool& cut)
{
    cut = ImGui::CalcTextSize(text.c_str()).x > room;
    if (!cut)
        return text;
    size_t length = text.size();
    while (length > 0 && ImGui::CalcTextSize((text.substr(0, length) + "...").c_str()).x > room)
        --length;
    return text.substr(0, length) + "...";
}

void dot(float x, float y)
{
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x, y), ImVec2(x + 1.0f, y + 1.0f), kLine);
}

// A dotted line down to `to`. The dots start afresh in every row, one of which has its top at `rowTop`, and none is right
// above or below the line between two rows: edge smoothing in the graphics driver smears such a dot along the line.
void dottedDown(float x, float from, float to, float rowTop)
{
    const ImDrawList* const list = ImGui::GetWindowDrawList();
    const float stop = std::min(to, list->GetClipRectMax().y);
    for (float y = std::max(from, list->GetClipRectMin().y); y < stop; y += 1.0f)
    {
        const int past = static_cast<int>(y - rowTop) % static_cast<int>(kRow);
        const int down = past < 0 ? past + static_cast<int>(kRow) : past;
        if (down != 0 && down % 2 == 0)
            dot(x, y);
    }
}

} // namespace

void ClassicList::begin(const char* id, bool values)
{
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32_WHITE);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(1.0f, 1.0f));
    ImGui::BeginChild(id, ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float top = ImGui::GetWindowPos().y, height = ImGui::GetWindowHeight();
    m_left = start.x;
    m_right = start.x + ImGui::GetContentRegionAvail().x;
    m_next = start.y;
    m_depth = 0;
    m_lineFrom.assign(1, start.y);
    m_split = 0.0f;
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(m_left, top), ImVec2(m_left + kStrip - 1.0f, top + height), kStripColour);
    ImGui::GetWindowDrawList()->AddLine(ImVec2(m_left + kStrip - 1.0f, top), ImVec2(m_left + kStrip - 1.0f, top + height), kLine);
    m_marks = ImGui::GetID("marked");
    if (!values)
        return;
    // The line between the columns, which drags. Before the rows, so that it is the one under the pointer.
    float* const share = ImGui::GetStateStorage()->GetFloatRef(ImGui::GetID("split"), 0.5f);
    m_split = std::floor(m_left + (m_right - m_left) * *share);
    // It covers the window whatever the scroll position, so it must not count as content: the list would never end.
    ImVec2& contentEnd = ImGui::GetCurrentWindow()->DC.CursorMaxPos;
    const ImVec2 kept = contentEnd;
    ImGui::SetCursorScreenPos(ImVec2(m_split - 2.0f, top));
    ImGui::InvisibleButton("##split", ImVec2(5.0f, std::max(height, 1.0f)));
    contentEnd = kept;
    if (ImGui::IsItemHovered() || ImGui::IsItemActive())
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    if (ImGui::IsItemActive() && m_right > m_left)
        *share = std::min(std::max((ImGui::GetIO().MousePos.x - m_left) / (m_right - m_left), 0.2f), 0.9f);
}

void ClassicList::end()
{
    ImGui::SetCursorScreenPos(ImVec2(m_left, m_next));
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
    ImGui::EndChild();
}

float ClassicList::iconX(size_t depth) const
{
    return m_left + kStrip + (depth == 0 ? 4.0f : 8.0f + kIndent * (depth - 1));
}

void ClassicList::row(const char* id, const std::string& label, RetailIcons::Small icon, bool selected, bool box, bool& open)
{
    const bool topmost = m_depth == 0;
    const float height = topmost ? kTopRow : kRow;
    m_top = m_next;
    m_next += height;
    m_clicked = false;
    const float middle = std::floor(m_top + height * 0.5f);
    const float x = iconX(m_depth);
    m_visible = ImGui::IsRectVisible(ImVec2(m_left, m_top), ImVec2(m_right, m_next));
    if (m_visible)
    {
        const float end = m_split > 0.0f && !topmost ? m_split : m_right;
        ImGui::SetCursorScreenPos(ImVec2(m_left, m_top));
        const bool pressed = ImGui::InvisibleButton(id, ImVec2(std::max(end - m_left, 1.0f), height));
        noteTestItem(label.c_str());
        const bool hovered = ImGui::IsItemHovered();
        const bool overBox = box && ImGui::GetIO().MousePos.x < m_left + kStrip;
        if (hovered && overBox)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (box && (overBox ? pressed : hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)))
            open = !open;
        m_clicked = pressed && !overBox;

        // In a list with values the row last pressed, name or value, stays marked.
        if (m_split > 0.0f)
        {
            int* const marked = ImGui::GetStateStorage()->GetIntRef(m_marks);
            const int row = static_cast<int>(ImGui::GetID(id));
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)
                && ImGui::IsMouseHoveringRect(ImVec2(m_left + kStrip, m_top), ImVec2(m_right, m_next)))
                *marked = row;
            selected = *marked == row;
        }

        ImDrawList* const list = ImGui::GetWindowDrawList();
        const ImU32 back = selected ? kSelectedColour : topmost ? kTopColour : kRowColour;
        list->AddRectFilled(ImVec2(m_left + kStrip, m_top), ImVec2(m_right, m_next), kRowColour);
        list->AddRectFilled(ImVec2(m_left + kStrip, m_top), ImVec2(end, m_next), back);
        const bool arrow = selected && m_split > 0.0f && !topmost;
        if (arrow)
        {
            const ImVec2 tip[] = { ImVec2(end - 9.0f, middle - 5.0f), ImVec2(end - 4.0f, middle), ImVec2(end - 9.0f, middle + 5.0f) };
            list->AddPolyline(tip, 3, kLine, 1.5f);
        }
        list->AddLine(ImVec2(m_left + kStrip, m_next - 1.0f), ImVec2(m_right, m_next - 1.0f), kLine);
        if (m_split > 0.0f && !topmost)
            list->AddLine(ImVec2(m_split, m_top), ImVec2(m_split, m_next), kLine);
        if (box)
        {
            const float bx = m_left + 4.0f, by = middle - 5.0f;
            list->AddRectFilled(ImVec2(bx, by), ImVec2(bx + 9.0f, by + 9.0f), kLine);
            list->AddRectFilled(ImVec2(bx + 1.0f, by + 1.0f), ImVec2(bx + 8.0f, by + 8.0f), IM_COL32_WHITE);
            list->AddRectFilled(ImVec2(bx + 2.0f, by + 4.0f), ImVec2(bx + 7.0f, by + 5.0f), kLine);
            if (!open)
                list->AddRectFilled(ImVec2(bx + 4.0f, by + 2.0f), ImVec2(bx + 5.0f, by + 7.0f), kLine);
        }
        RetailIcons::draw(icon, ImVec2(x, middle - 8.0f));
        ImGui::PushFont(topmost ? ClassicLayout::boldFont() : 0, 0.0f);
        bool cut = false;
        const float textX = x + kIcon + 4.0f;
        const std::string shown = fitted(label, end - textX - (arrow ? 12.0f : 3.0f), cut);
        list->AddText(ImVec2(textX, std::floor(m_top + (height - ImGui::GetTextLineHeight()) * 0.5f) - 1.0f),
                      ImGui::GetColorU32(ImGuiCol_Text), shown.c_str());
        ImGui::PopFont();
        if (cut && hovered && !overBox)
            ImGui::SetTooltip("%s", label.c_str());
    }
    // The dotted line comes down from the row before on this level, over the rows between.
    m_lineFrom.resize(m_depth + 1, m_top);
    if (m_depth >= 2)
    {
        const float lineX = iconX(m_depth - 1) + 7.0f;
        dottedDown(lineX, m_lineFrom[m_depth], middle + 1.0f, m_top);
        for (float dotX = lineX + 1.0f; m_visible && dotX < x - 1.0f; dotX += 2.0f)
            dot(dotX, middle);
    }
    m_lineFrom[m_depth] = middle;
    m_lineFrom.push_back(m_next - 5.0f);        // under the picture
}

bool ClassicList::branch(const char* id, const std::string& label, RetailIcons::Small icon, bool selected, bool filled,
                         bool openAtFirst)
{
    bool open = ImGui::GetStateStorage()->GetBool(ImGui::GetID(id), openAtFirst) || m_openNext;
    m_openNext = false;
    row(id, label, icon, selected, filled, open);
    ImGui::GetStateStorage()->SetBool(ImGui::GetID(id), open);
    if (!open || !filled)
        return false;
    ImGui::PushID(id);
    ++m_depth;
    return true;
}

void ClassicList::close()
{
    ImGui::PopID();
    --m_depth;
}

bool ClassicList::leaf(const char* id, const std::string& label, RetailIcons::Small icon, bool selected)
{
    bool open = false;
    row(id, label, icon, selected, false, open);
    return m_clicked;
}

void ClassicList::scrollHere()
{
    const float top = ImGui::GetWindowPos().y, bottom = top + ImGui::GetWindowHeight();
    if (m_top < top)
        ImGui::SetScrollY(ImGui::GetScrollY() - (top - m_top));
    else if (m_next > bottom)
        ImGui::SetScrollY(ImGui::GetScrollY() + (m_next - bottom));
}

void ClassicList::scrollToTop()
{
    ImGui::SetScrollY(ImGui::GetScrollY() + (m_top - ImGui::GetWindowPos().y));
}

bool ClassicList::value()
{
    if (!m_visible)
        return false;
    ImGui::SetCursorScreenPos(ImVec2(m_split + 4.0f, std::floor(m_top + (kRow - ImGui::GetFrameHeight()) * 0.5f)));
    return true;
}

void ClassicList::endValue()
{
    ImGui::SetCursorScreenPos(ImVec2(m_left, m_next));
}

} // namespace bf2editor
