// Code/Tools/BF2Editor/App/ClassicLayout.cpp - see ClassicLayout.h; the menus are in ClassicMenus.cpp. Editor-only
// code (D3).
#include "Framework/EditorConfig.h"
#include "App/ClassicLayout.h"

#include "App/ClassicList.h"
#include "App/EditSession.h"
#include "App/EditorShell.h"
#include "App/FreeCamera.h"
#include "App/LevelDocument.h"
#include "App/LooseContent.h"
#include "App/PropertyPickers.h"
#include "App/RetailIcons.h"
#include "App/ShortcutKeys.h"
#include "App/TerrainPanel.h"
#include "App/TestHarness.h"
#include "App/TexturePalette.h"
#include "Framework/EditorConsole.h"
#include "Framework/EditorLog.h"
#include "Framework/EditorSettings.h"
#include "Framework/SourceControl.h"

#include "Core/ConsoleObjects.h"
#include "Game/Objects/IObject.h"
#include "Game/Objects/IObjectTemplate.h"

#include "imgui.h"
#include "imgui_internal.h"     // the DockBuilder API, BeginViewportSideBar

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <vector>

using dice::hfe::world::IObject;

namespace bf2editor
{

namespace
{

const float kNumberWidth = 44.0f;
const char* const kTweaker = "###TweakerBar";      // its title changes
bool g_firstDraw = true;    // no panel was drawn yet
ImFont* g_tahoma = 0;   // the layout's font; 0 when it is missing
ImFont* g_bold = 0;     // Tahoma's bold, for headers; 0 when it is missing
ImFont* g_courier = 0;  // the Output panel's; 0 when it is missing

struct Tool
{
    const char* label;
    const char* section;    // the right panel's section that opens with it
    ImGuiKey    altKey;     // with Alt it chooses the tool, beside Ctrl and its number; ImGuiKey_None for none
};
const Tool kLevelTools[] = {
    { "Select", "General" }, { "Move", "General", ImGuiKey_G }, { "Rotate", "General", ImGuiKey_R }, { "Paint", "Paint" },
    { "Measure", "General" }, { "Road", "Roads" }, { "Combat Area", "General" },
};
const Tool kTerrainTools[] = {
    { "Modify", "General" }, { "Smooth", "General" }, { "Level", "General" }, { "Platform", "General" },
    { "Random Tool", "General" }, { "Texture", "Texture" }, { "Undergrowth", "Undergrowth" }, { "Overgrowth", "Overgrowth" },
};
const int kLevelToolCount = sizeof(kLevelTools) / sizeof(kLevelTools[0]);
const int kTerrainToolCount = sizeof(kTerrainTools) / sizeof(kTerrainTools[0]);

const TerrainBrush kBrushes[] = { TerrainBrush::Modify, TerrainBrush::Smooth, TerrainBrush::Level, TerrainBrush::Platform,
                                  TerrainBrush::Random, TerrainBrush::Paint };

std::string baseName(const std::string& path)
{
    const size_t slash = path.find_last_of("\\/");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

// A texture's name without its folder and ".dds".
std::string shortName(const std::string& path)
{
    const std::string name = baseName(path);
    const size_t length = name.size();
    return length > 4 && _stricmp(name.c_str() + length - 4, ".dds") == 0 ? name.substr(0, length - 4) : name;
}

std::string levelName(EditSession& session)
{
    std::string folder = session.document() ? session.document()->levelDirectory() : std::string();
    while (!folder.empty() && (folder.back() == '/' || folder.back() == '\\'))
        folder.pop_back();
    return folder.empty() ? std::string("Level") : baseName(folder);
}

// Button widths: `count` to a row of the panel.
float buttonWidth(int count)
{
    return (ImGui::GetContentRegionAvail().x - (count - 1) * ImGui::GetStyle().ItemSpacing.x) / count;
}

bool fullButton(const char* label)
{
    return ImGui::Button(label, ImVec2(-1.0f, 0.0f));
}

// The original's colour for an undergrowth or overgrowth material, by its number.
ImU32 materialColour(int id)
{
    static const ImU32 kColours[] = {
        IM_COL32(0, 0, 255, 255), IM_COL32(0, 255, 255, 255), IM_COL32(0, 255, 0, 255), IM_COL32(255, 255, 0, 255),
        IM_COL32(255, 0, 0, 255), IM_COL32(255, 0, 255, 255), IM_COL32(255, 255, 255, 255), IM_COL32(0, 0, 128, 255),
        IM_COL32(0, 128, 128, 255), IM_COL32(0, 128, 0, 255), IM_COL32(128, 128, 0, 255), IM_COL32(128, 0, 0, 255),
        IM_COL32(128, 0, 128, 255), IM_COL32(192, 192, 192, 255), IM_COL32(128, 128, 128, 255),
    };
    return id >= 1 && id <= 15 ? kColours[id - 1] : IM_COL32_WHITE;
}

// The material being painted: its colour and name; a white box when the level has none with that number.
void materialBox(int id, const std::string& name)
{
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float side = 32.0f;
    ImGui::Dummy(ImVec2(side, side));
    ImGui::GetWindowDrawList()->AddRectFilled(at, ImVec2(at.x + side, at.y + side), name.empty() ? IM_COL32_WHITE : materialColour(id));
    ImGui::GetWindowDrawList()->AddRect(at, ImVec2(at.x + side, at.y + side), ImGui::GetColorU32(ImGuiCol_Border));
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(name.c_str());
}

// The green strip above a group of buttons.
void caption(const char* text)
{
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 size(ImGui::GetContentRegionAvail().x, ImGui::GetTextLineHeight() + 2.0f);
    ImDrawList* const list = ImGui::GetWindowDrawList();
    const ImVec2 corner(at.x + size.x, at.y + size.y);
    list->AddRectFilled(at, corner, ImGui::GetColorU32(ImVec4(0.82f, 0.86f, 0.82f, 1.0f)));
    list->AddRect(at, corner, ImGui::GetColorU32(ImGuiCol_Border));
    list->AddText(ImVec2(at.x + 3.0f, at.y + 1.0f), ImGui::GetColorU32(ImGuiCol_Text), text);
    ImGui::Dummy(size);
}

// A docked panel, its title in white on the green strip.
bool beginPanel(const char* title, bool* open)
{
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32_WHITE);
    // A panel takes the focus when it opens, except at the start: there the saved layout says which tab is in front.
    const bool shown = ImGui::Begin(title, open, g_firstDraw ? ImGuiWindowFlags_NoFocusOnAppearing : 0);
    ImGui::PopStyleColor();
    return shown;
}

void unavailableTooltip()
{
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Not available yet.");
}

// A white field that only shows its text.
void shownField(const char* id, const std::string& text)
{
    char buffer[256];
    std::snprintf(buffer, sizeof(buffer), "%s", text.c_str());
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputText(id, buffer, sizeof(buffer), ImGuiInputTextFlags_ReadOnly);
}

// A pressed-in button of a pair such as Center | Anchor.
bool choiceButton(const char* label, bool active, float width)
{
    if (active)
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    const bool clicked = ImGui::Button(label, ImVec2(width, 0.0f));
    if (active)
        ImGui::PopStyleColor();
    return clicked;
}

// The tabs inside a panel: the open one in the panel's grey, the others lighter. The style's own tab colours are the
// docked panels' title strips. Call endTabs only when it returns true.
bool beginTabs(const char* id)
{
    ImGui::PushStyleColor(ImGuiCol_Tab, ImVec4(1.0f, 0.988f, 0.93f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_TabSelected, ImGui::GetStyleColorVec4(ImGuiCol_WindowBg));
    const bool open = ImGui::BeginTabBar(id);
    if (!open)
        ImGui::PopStyleColor(2);
    return open;
}

void endTabs()
{
    ImGui::EndTabBar();
    ImGui::PopStyleColor(2);
}

// The original's slider: a striped bar, white up to the value, and the number in a box beside it.
void stripedSlider(const char* id, int& value, int least, int most)
{
    const float height = ImGui::GetFrameHeight();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 size(std::max(ImGui::GetContentRegionAvail().x - kNumberWidth, height), height);
    ImGui::InvisibleButton(id, size);
    noteTestItem(id);
    const float left = at.x + 3.0f, width = size.x - 6.0f;
    if (ImGui::IsItemActive())
    {
        const float share = std::min(std::max((ImGui::GetIO().MousePos.x - left) / width, 0.0f), 1.0f);
        value = least + static_cast<int>(share * (most - least) + 0.5f);
    }
    const ImU32 ground = ImGui::GetColorU32(ImVec4(0.82f, 0.86f, 0.82f, 1.0f));
    const ImU32 border = ImGui::GetColorU32(ImGuiCol_Border);
    const float filled = left + width * (value - least) / (most - least);
    ImDrawList* const list = ImGui::GetWindowDrawList();
    list->AddRectFilled(at, ImVec2(at.x + size.x, at.y + size.y), ground);
    for (float x = left; x + 2.0f <= left + width; x += 3.0f)
        list->AddRectFilled(ImVec2(x, at.y + 3.0f), ImVec2(x + 2.0f, at.y + size.y - 3.0f),
                            ImGui::GetColorU32(x < filled ? ImVec4(1.0f, 1.0f, 1.0f, 1.0f) : ImVec4(0.67f, 0.74f, 0.67f, 1.0f)));
    list->AddRect(at, ImVec2(at.x + size.x, at.y + size.y), border);

    ImGui::SameLine();
    const std::string number = std::to_string(value);
    const ImVec2 box = ImGui::GetCursorScreenPos();
    const ImVec2 room(ImGui::GetContentRegionAvail().x, height);
    const ImVec2 text = ImGui::CalcTextSize(number.c_str());
    ImGui::Dummy(room);
    list->AddRectFilled(box, ImVec2(box.x + room.x, box.y + room.y), ground);
    list->AddRect(box, ImVec2(box.x + room.x, box.y + room.y), border);
    list->AddText(ImVec2(std::floor(box.x + (room.x - text.x) * 0.5f), std::floor(box.y + (room.y - text.y) * 0.5f)),
                  ImGui::GetColorU32(ImGuiCol_Text), number.c_str());
}

// A road texture's slot: its number, picture and name; a click on "..." picks another.
bool textureSlot(const char* id, const std::string& texture, std::string& picked)
{
    ImGui::PushID(id);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(id);
    ImGui::SameLine();
    if (!TexturePalette::image(texture, 64.0f))
    {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const ImVec2 corner(at.x + 64.0f, at.y + 64.0f);
        ImGui::Dummy(ImVec2(64.0f, 64.0f));
        ImGui::GetWindowDrawList()->AddRectFilled(at, corner, ImGui::GetColorU32(ImGuiCol_FrameBg));
        ImGui::GetWindowDrawList()->AddRect(at, corner, ImGui::GetColorU32(ImGuiCol_Border));
    }
    ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::TextUnformatted(shortName(texture).c_str());
    const std::string folder = texture.empty() ? std::string("objects\\roads\\textures\\x") : texture;
    const bool chosen = TexturePalette::button("palette", "texture", folder, picked);
    ImGui::EndGroup();
    if (!texture.empty())
        ImGui::SetItemTooltip("%s", texture.c_str());
    ImGui::PopID();
    return chosen;
}

// The reason alone, without the edit line the undo history names before it.
std::string plainReason(const std::string& answer)
{
    const size_t at = answer.compare(0, 1, "'") == 0 ? answer.find("': ") : std::string::npos;
    return at == std::string::npos ? answer : answer.substr(at + 3);
}

} // namespace

ClassicLayout::ClassicLayout(EditorShell& shell)
    : m_shell(shell)
{
    // A new shell comes with a new ImGui context: the fonts of the last one are gone.
    g_firstDraw = true;
    g_tahoma = g_bold = g_courier = 0;
}

ImFont* ClassicLayout::boldFont()
{
    return g_bold;
}

void ClassicLayout::applyStyle()
{
    ImGui::StyleColorsLight();
    ImGuiStyle& style = ImGui::GetStyle();
    const ImVec4 panel(0.941f, 0.941f, 0.941f, 1.0f);
    const ImVec4 row(1.0f, 1.0f, 1.0f, 1.0f);
    const ImVec4 title(0.60f, 0.68f, 0.62f, 1.0f);
    const ImVec4 open(0.663f, 0.753f, 0.675f, 1.0f);
    const ImVec4 button(0.82f, 0.86f, 0.82f, 1.0f);
    const ImVec4 pressed(0.96f, 0.97f, 0.96f, 1.0f);
    const ImVec4 line(0.45f, 0.45f, 0.45f, 1.0f);
    const struct { ImGuiCol slot; ImVec4 colour; } colours[] = {
        { ImGuiCol_WindowBg, panel }, { ImGuiCol_PopupBg, panel }, { ImGuiCol_MenuBarBg, panel },
        { ImGuiCol_FrameBg, row }, { ImGuiCol_Border, line }, { ImGuiCol_Button, button },
        { ImGuiCol_ButtonHovered, open }, { ImGuiCol_ButtonActive, pressed }, { ImGuiCol_Header, open },
        { ImGuiCol_HeaderHovered, open }, { ImGuiCol_HeaderActive, title }, { ImGuiCol_TitleBg, title },
        { ImGuiCol_TitleBgActive, title }, { ImGuiCol_TitleBgCollapsed, title }, { ImGuiCol_Tab, title },
        { ImGuiCol_TabHovered, open }, { ImGuiCol_TabSelected, title }, { ImGuiCol_TabDimmed, title },
        { ImGuiCol_TabDimmedSelected, title }, { ImGuiCol_TabSelectedOverline, title },
        { ImGuiCol_TabDimmedSelectedOverline, title }, { ImGuiCol_SliderGrab, title }, { ImGuiCol_SliderGrabActive, line },
        { ImGuiCol_CheckMark, ImVec4(0.2f, 0.35f, 0.24f, 1.0f) }, { ImGuiCol_TableBorderLight, line },
        { ImGuiCol_TableBorderStrong, line }, { ImGuiCol_Separator, ImVec4(0.7f, 0.7f, 0.7f, 1.0f) },
    };
    for (size_t i = 0; i < sizeof(colours) / sizeof(colours[0]); ++i)
        style.Colors[colours[i].slot] = colours[i].colour;
    style.FrameBorderSize = 1.0f;
    style.TabBorderSize = 1.0f;
    style.TabCloseButtonMinWidthSelected = FLT_MAX;     // a panel closes with the cross at the end of its title strip
    style.WindowMenuButtonPosition = ImGuiDir_None;     // no arrow that hides a panel's title

    // Windows' own Tahoma, the original's font; ImGui's when it is missing.
    char path[MAX_PATH];
    const UINT length = GetWindowsDirectoryA(path, sizeof(path));
    if (!g_tahoma && length > 0 && length < sizeof(path) - 20)
    {
        std::strcat(path, "\\Fonts\\tahoma.ttf");
        if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES)
        {
            ImGui::GetIO().Fonts->AddFontDefault();     // stays the first font, the other layout's
            g_tahoma = ImGui::GetIO().Fonts->AddFontFromFileTTF(path, 14.0f);
        }
        std::strcpy(std::strrchr(path, '\\'), "\\tahomabd.ttf");
        if (g_tahoma && GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES)
            g_bold = ImGui::GetIO().Fonts->AddFontFromFileTTF(path, 14.0f);
        std::strcpy(std::strrchr(path, '\\'), "\\cour.ttf");
        if (g_tahoma && GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES)
            g_courier = ImGui::GetIO().Fonts->AddFontFromFileTTF(path, 15.0f);
    }
    ImGui::GetIO().FontDefault = g_tahoma;
}

void ClassicLayout::buildDockLayout(ImGuiID dockspace, const ImGuiViewport* viewport)
{
    ImGui::DockBuilderRemoveNode(dockspace);
    ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspace, viewport->WorkSize);
    ImGuiID centre = dockspace;
    const ImGuiID bottom = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Down, 0.2f, 0, &centre);
    ImGuiID left = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Left, 0.155f, 0, &centre);
    const ImGuiID right = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Right, 0.12f, 0, &centre);
    const ImGuiID leftBottom = ImGui::DockBuilderSplitNode(left, ImGuiDir_Down, 0.5f, 0, &left);
    ImGui::DockBuilderDockWindow("Resources", left);
    ImGui::DockBuilderDockWindow(kTweaker, leftBottom);
    ImGui::DockBuilderDockWindow("Editor", right);
    ImGui::DockBuilderDockWindow("Output", bottom);
    ImGui::DockBuilderFinish(dockspace);
}

void ClassicLayout::showPanels()
{
    m_showTweaker = m_showEditor = m_showOutput = m_showToolbar = m_showStatusBar = true;
}

void ClassicLayout::loadSettings(const EditorSettings& settings)
{
    m_showTweaker = settings.getBool("classic.tweaker", m_showTweaker);
    m_showEditor = settings.getBool("classic.editor", m_showEditor);
    m_showOutput = settings.getBool("classic.output", m_showOutput);
    m_showToolbar = settings.getBool("classic.toolbar", m_showToolbar);
    m_showStatusBar = settings.getBool("classic.statusBar", m_showStatusBar);
}

void ClassicLayout::saveSettings(EditorSettings& settings) const
{
    settings.setBool("classic.tweaker", m_showTweaker);
    settings.setBool("classic.editor", m_showEditor);
    settings.setBool("classic.output", m_showOutput);
    settings.setBool("classic.toolbar", m_showToolbar);
    settings.setBool("classic.statusBar", m_showStatusBar);
}

EditSession* ClassicLayout::session() const
{
    return m_shell.m_session;
}

void ClassicLayout::run(const std::string& line, const char* what) const
{
    if (EditSession* const s = session())
        s->runCommand(line, what);
}

void ClassicLayout::drawBars(const ShellStatus& status, bool fullView)
{
    handleKeys();
    followTools();
    m_hint.clear();
    drawMenuBar();
    if (fullView)
        return;
    if (m_showToolbar)
        drawToolbar();
    if (m_showStatusBar)
        drawStatusBar(status);
}

void ClassicLayout::drawWindows(const ShellStatus& status, bool fullView)
{
    if (m_module == Module::Level)
        viewportMenu();
    if (fullView)
        return;
    if (m_shell.m_showResources)
        drawResources(status.mod);
    if (m_showTweaker)
        drawTweaker();
    if (m_showEditor)
        drawEditorPanel();
    if (m_showOutput)
        drawOutput();
    if (EditSession* const s = session())
    {
        roadDialog(*s);
        layerDialog(*s);
    }
    g_firstDraw = false;
}

// Tools

void ClassicLayout::stopTools()
{
    EditSession* const s = session();
    if (!s)
        return;
    const struct { bool active; const char* off; } tools[] = {
        { s->terrainToolActive(), "EditorTerrain.tool 0" }, { s->undergrowthToolActive(), "EditorUndergrowth.tool 0" },
        { s->brushToolActive(), "EditorBrush.tool 0" }, { s->measureToolActive(), "EditorMeasure.tool 0" },
        { s->roadToolActive(), "EditorRoad.tool 0" }, { s->combatAreaToolActive(), "EditorCombatArea.tool 0" },
    };
    for (size_t i = 0; i < sizeof(tools) / sizeof(tools[0]); ++i)
        if (tools[i].active)
            run(tools[i].off, "tool");
}

int ClassicLayout::activeTool() const
{
    const EditSession* const s = session();
    if (!s)
        return -1;
    const int terrain = kLevelToolCount;    // the terrain tools count on from the level's
    if (s->undergrowthToolActive())
        return terrain + static_cast<int>(TerrainTool::Undergrowth);
    if (s->terrainToolActive())
    {
        const TerrainBrush mode = const_cast<EditSession*>(s)->terrainBrush().mode;
        for (size_t i = 0; i < sizeof(kBrushes) / sizeof(kBrushes[0]); ++i)
            if (kBrushes[i] == mode)
                return terrain + static_cast<int>(i);
        return terrain + static_cast<int>(TerrainTool::Overgrowth);
    }
    if (s->brushToolActive())
        return static_cast<int>(LevelTool::Paint);
    if (s->measureToolActive())
        return static_cast<int>(LevelTool::Measure);
    if (s->roadToolActive())
        return static_cast<int>(LevelTool::Road);
    if (s->combatAreaToolActive())
        return static_cast<int>(LevelTool::CombatArea);
    return static_cast<int>(s->gizmoMode());
}

void ClassicLayout::followTools()
{
    const int tool = activeTool();
    if (tool == m_seenTool)
        return;
    m_seenTool = tool;
    if (tool < 0)
        return;
    // The splines are lines all over the view: drawn with the road tool, or when Render asks for them.
    session()->setSplinesShown(session()->roadToolActive());
    if (tool >= kLevelToolCount)
    {
        m_module = Module::Terrain;
        m_terrainTool = static_cast<TerrainTool>(tool - kLevelToolCount);
        m_sections[kTerrainTools[tool - kLevelToolCount].section] = true;
    }
    else
    {
        m_module = Module::Level;
        openSectionOf(static_cast<LevelTool>(tool));
        m_levelTool = static_cast<LevelTool>(tool);
    }
}

void ClassicLayout::openSectionOf(LevelTool tool)
{
    // The road tool has the panel to itself, and gives it back.
    const bool road = tool == LevelTool::Road;
    if (road || m_levelTool == LevelTool::Road)
    {
        m_sections["General"] = !road;
        m_sections["Paint"] = false;
        m_sections["Roads"] = road;
        m_sections["Layers"] = m_sections["Layers"] || road;
        m_showRoads = road;     // on a map with many entries the Roads tree is far down
    }
    m_sections[kLevelTools[static_cast<int>(tool)].section] = true;
}

std::string ClassicLayout::levelToolKeys(LevelTool tool)
{
    const ImGuiKey key = kLevelTools[static_cast<int>(tool)].altKey;
    return key == ImGuiKey_None ? std::string() : std::string("Alt+") + ImGui::GetKeyName(key);
}

void ClassicLayout::chooseLevelTool(LevelTool tool)
{
    openSectionOf(tool);
    m_levelTool = tool;
    EditSession* const s = session();
    if (!s)
        return;
    stopTools();
    switch (tool)
    {
    case LevelTool::Select:
    case LevelTool::Move:
    case LevelTool::Rotate:
        s->setMode(static_cast<GizmoMode>(tool));
        break;
    case LevelTool::Paint:
        if (!s->activeBrush().empty())      // without one the section asks for it
            run("EditorBrush.tool 1", "brush");
        break;
    case LevelTool::Measure:
        run("EditorMeasure.tool 1", "measure");
        break;
    case LevelTool::Road:
        run("EditorRoad.tool 1", "roads");
        break;
    case LevelTool::CombatArea:
        run("EditorCombatArea.tool 1", "combat areas");
        break;
    }
    s->setSplinesShown(s->roadToolActive());
    m_seenTool = activeTool();
}

void ClassicLayout::chooseTerrainTool(TerrainTool tool)
{
    m_terrainTool = tool;
    m_sections[kTerrainTools[static_cast<int>(tool)].section] = true;
    EditSession* const s = session();
    if (!s)
        return;
    if (tool == TerrainTool::Texture && s->terrainBrush().layer < 0)
        s->terrainBrush().layer = m_groundLayer;    // the layer the TweakerBar shows
    stopTools();
    if (tool == TerrainTool::Undergrowth)
        run("EditorUndergrowth.tool 1", "undergrowth");
    else
    {
        s->terrainBrush().mode = tool == TerrainTool::Overgrowth ? TerrainBrush::Overgrowth : kBrushes[static_cast<int>(tool)];
        run("EditorTerrain.tool 1", "terrain");
    }
    s->setSplinesShown(false);
    m_seenTool = activeTool();
}

void ClassicLayout::chooseModule(Module module)
{
    if (module == m_module)
        return;
    m_module = module;
    switch (module)
    {
    case Module::Level:
        m_target = Target::Selection;
        chooseLevelTool(m_levelTool);
        break;
    case Module::Terrain:
        m_target = Target::Nothing;
        chooseTerrainTool(m_terrainTool);
        break;
    // These three have a panel of their own; the original's views of them are not built yet.
    case Module::Animation:
        m_shell.setPanelVisible("Animations", true);
        break;
    case Module::Material:
        m_shell.setPanelVisible("Materials", true);
        break;
    case Module::Object:
        m_shell.setPanelVisible("Object templates", true);
        break;
    }
}

void ClassicLayout::handleKeys()
{
    EditSession* const s = session();
    if (!s || playTestActive() || s->editUnderWay() || ImGui::GetIO().WantTextInput)
        return;
    const auto pressed = [](ImGuiKeyChord chord) { return ImGui::IsKeyChordPressed(chord); };
    const int ctrlAlt = ImGuiMod_Ctrl | ImGuiMod_Alt;
    const struct { ImGuiKey key; Module module; } modules[] = {
        { ImGuiKey_A, Module::Animation }, { ImGuiKey_L, Module::Level }, { ImGuiKey_M, Module::Material },
        { ImGuiKey_O, Module::Object }, { ImGuiKey_T, Module::Terrain },
    };
    for (size_t i = 0; i < sizeof(modules) / sizeof(modules[0]); ++i)
        if (pressed(ctrlAlt | modules[i].key))
            chooseModule(modules[i].module);
    const int tools = m_module == Module::Level ? kLevelToolCount : m_module == Module::Terrain ? kTerrainToolCount : 0;
    for (int i = 0; i < tools; ++i)
        if (pressed(ImGuiMod_Ctrl | (ImGuiKey_1 + i))
            || (m_module == Module::Level && kLevelTools[i].altKey != ImGuiKey_None && pressed(ImGuiMod_Alt | kLevelTools[i].altKey)))
        {
            if (m_module == Module::Level)
                chooseLevelTool(static_cast<LevelTool>(i));
            else
                chooseTerrainTool(static_cast<TerrainTool>(i));
        }
    if (m_module == Module::Level)
        levelEditorKeys();
    static const int kTechniques[] = { 2, 0, 1, 3 };    // grid, texture, grid with texture, detail texture
    for (int i = 0; i < 4; ++i)
        if (pressed(ImGuiMod_Ctrl | (ImGuiKey_F1 + i)) && s->editableTerrain().active())
            run("EditorTerrain.technique " + std::to_string(kTechniques[i]), "terrain");
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_F8))
        run("EditorPlayTest.soldier", "camera");
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_N) && newLevelOffered())
        m_shell.openNewLevel();
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_O) && m_showToolbar)
        m_loadAsked = true;
    if (pressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_V) && s->clipboardSize() != 0 && !s->lastOffsetArmed())
        run("EditorClipboard.pasteInPlace", "paste");
    if (pressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiMod_Alt | ImGuiKey_S))
        s->runSave();
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_P))
    {
        m_shell.setUpdatePaused(!m_shell.updatePaused());
        announceSwitch("Updates", m_shell.updatePaused() ? "Paused" : "Running", "Ctrl+P");
    }
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_G))
        listShortcuts();
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_F))
        m_showOutput = m_consoleAsked = true;
    if (pressed(ImGuiMod_Alt | ImGuiKey_Enter))
        m_shell.setPanelVisible("all", !m_shell.m_hiddenForFullView.empty());
    if (pressed(ctrlAlt | ImGuiKey_U))
        m_showToolbar = !m_showToolbar;
    if (pressed(ctrlAlt | ImGuiKey_D))
        m_shell.m_showShortcuts = !m_shell.m_showShortcuts;
}

// Bars

void ClassicLayout::drawToolbar()
{
    const float height = ImGui::GetFrameHeight() + 8.0f;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 3.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3.0f, 2.0f));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings;
    if (ImGui::BeginViewportSideBar("##ClassicToolbar", ImGui::GetMainViewport(), ImGuiDir_Up, height, flags))
    {
        static const char* const kModules[] = { "AnimationEditor", "LevelEditor", "MaterialEditor", "ObjectEditor",
                                                "TerrainEditor" };
        int module = static_cast<int>(m_module);
        ImGui::SetNextItemWidth(150.0f);
        const bool chosen = ImGui::Combo("##module", &module, kModules, 5);
        noteTestItem("##module");       // the closed box, for a scripted click (ImGui reports no label for it)
        if (chosen)
            chooseModule(static_cast<Module>(module));
        ImGui::SameLine();
        ImGui::BeginDisabled(!newLevelOffered());
        if (RetailIcons::button(RetailIcons::Strip::Main, 1, "New", false))
            m_shell.openNewLevel();
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!m_shell.m_starter);
        if (RetailIcons::button(RetailIcons::Strip::Main, 2, "Load", false))
            ImGui::OpenPopup("load");
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!levelOpen());
        if (RetailIcons::button(RetailIcons::Strip::Main, 3, "Save", false))
            session()->runSave();
        ImGui::SameLine();
        if (RetailIcons::button(RetailIcons::Strip::Main, 4, "Save All", false))
            session()->runSave();
        ImGui::EndDisabled();
        if (m_loadAsked)
            ImGui::OpenPopup("load");
        m_loadAsked = false;
        if (ImGui::BeginPopup("load"))
        {
            m_shell.drawLevelItems();
            ImGui::EndPopup();
        }
        ImGui::SameLine(0.0f, 18.0f);
        ImGui::BeginDisabled();
        for (int i = 0; i < 2; ++i)
        {
            if (i)
                ImGui::SameLine();
            RetailIcons::button(RetailIcons::Strip::Import, i, i ? "Import again" : "Import", false);
            unavailableTooltip();
        }
        ImGui::EndDisabled();
        if (m_module == Module::Level || m_module == Module::Terrain)
        {
            const bool level = m_module == Module::Level;
            const Tool* const tools = level ? kLevelTools : kTerrainTools;
            const int count = level ? kLevelToolCount : kTerrainToolCount;
            const int active = level ? static_cast<int>(m_levelTool) : static_cast<int>(m_terrainTool);
            ImGui::SameLine(0.0f, 18.0f);
            for (int i = 0; i < count; ++i)
            {
                if (i)
                    ImGui::SameLine();
                const std::string keys = level ? levelToolKeys(static_cast<LevelTool>(i)) : std::string();
                const std::string tip = tools[i].label + (keys.empty() ? std::string() : " (" + keys + ")");
                if (!RetailIcons::button(level ? RetailIcons::Strip::Level : RetailIcons::Strip::Terrain, i, tip.c_str(), i == active))
                    continue;
                if (level)
                    chooseLevelTool(static_cast<LevelTool>(i));
                else
                    chooseTerrainTool(static_cast<TerrainTool>(i));
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

void ClassicLayout::drawStatusBar(const ShellStatus& status)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.0f, 2.0f));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings;
    if (ImGui::BeginViewportSideBar("##ClassicStatusBar", ImGui::GetMainViewport(), ImGuiDir_Down,
                                    ImGui::GetTextLineHeight() + 6.0f, flags))
    {
        // Before the table, whose first column is too narrow for it in a small window.
        const std::string announced = announcedSwitch();
        if (!announced.empty())
        {
            ImGui::TextUnformatted(announced.c_str());
            ImGui::SameLine();
        }
    }
    const bool terrain = m_module == Module::Terrain;
    if (ImGui::BeginTable("status", terrain ? 11 : 10, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_NoSavedSettings))
    {
        ImGui::TableSetupColumn("hint", ImGuiTableColumnFlags_WidthStretch);
        const float widths[] = { 70.0f, 160.0f, 80.0f, 90.0f, 200.0f, 80.0f, 90.0f, 130.0f, 120.0f };
        for (size_t i = 0; i < sizeof(widths) / sizeof(widths[0]); ++i)
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, widths[i]);
        if (terrain)
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 110.0f);
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(m_hint.c_str());
        ImGui::TableNextColumn();
        ImGui::Text("FPS: %.1f", ImGui::GetIO().Framerate);
        ImGui::TableNextColumn();
        const EditSession* const s = session();
        if (s)
            ImGui::Text("x: %.0f y: %.0f z: %.0f", s->camera().x(), s->camera().y(), s->camera().z());
        ImGui::TableNextColumn();
        if (s)
            ImGui::Text("Spd: %.0f %%", 100.0f * s->camera().speed() / FreeCamera::defaultSpeed());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(playTestActive() || (s && s->camera().isLooking()) ? "EngineFocus" : "EditorFocus");
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(status.level.empty() ? "[No Level]" : status.level.c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted("[Level Info]");
        ImGui::TableNextColumn();
        ImGui::TextUnformatted("[Object Info]");
        ImGui::TableNextColumn();
        const bool none = std::strcmp(sourceControl().name(), "Null") == 0;
        ImGui::Text("[%s]", none ? "no SourceControl" : sourceControl().name());
        ImGui::TableNextColumn();
        const float width = m_shell.viewWidth(), height = m_shell.viewHeight();
        ImGui::Text("%.0f:%.0f (%.3f)", height, width, width > 0.0f ? height / width : 0.0f);
        if (terrain)
        {
            ImGui::TableNextColumn();
            // The sector's row and column from one, then the sector as its files name it.
            if (s)
                ImGui::Text("Sector: %d %d (%d, %d)", s->pointerSectorZ() + 1, s->pointerSectorX() + 1, s->pointerSectorX(),
                            s->pointerSectorZ());
        }
        ImGui::EndTable();
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

// Resources

void ClassicLayout::drawResources(const std::string& mod)
{
    if (beginPanel("Resources", &m_shell.m_showResources))
    {
        ImGui::BeginDisabled();
        RetailIcons::button(RetailIcons::Small::Add, "Import resources");
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("Import resources: not available yet.");
        if (m_findFile)
            ImGui::OpenPopup("tools");
        m_findFile = false;
        if (ImGui::BeginPopup("tools"))
        {
            m_shell.m_resources.drawTools();
            ImGui::EndPopup();
        }
        ClassicList list;
        list.begin("tree", false);
        drawTree(mod, list);
        ImGuiStorage* const openRows = ImGui::GetStateStorage();
        // On a row with a menu of its own, that one is open by now.
        if (ImGui::IsWindowHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Right)
            && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup))
            ImGui::OpenPopup("tree menu");
        if (ImGui::BeginPopup("tree menu"))
        {
            if (item("Collapse Tree"))
                openRows->SetAllInt(0);
            ImGui::EndPopup();
        }
        list.end();
        if (EditSession* const s = session())
            growthDialog(*s);
    }
    ImGui::End();
}

void ClassicLayout::drawTree(const std::string& mod, ClassicList& list)
{
    typedef RetailIcons::Small Icon;
    const auto top = [&](const char* name) { return list.branch(name, name, Icon::Dot, false, true, true); };
    ResourceBrowser& resources = m_shell.m_resources;
    const std::string revealed = resources.toReveal();
    if (resources.opensMod())
        list.openNext();
    if (list.branch("mod", baseName(mod), Icon::Mod, false, true, true))
    {
        resources.listMod(list);
        list.close();
    }
    if (resources.opensEditorFolder())
        list.openNext();
    if (list.branch("Editor", "Editor", Icon::Editor, false, true, true))
    {
        resources.listEditorFolder(list);
        list.close();
    }
    resources.opened(revealed);
    EditSession* const s = session();
    if (!s)
    {
        list.branch("level", "No Level", Icon::Dot, false, false);
        return;
    }
    if (m_module == Module::Terrain)
    {
        terrainTree(*s, list);
        return;
    }
    if (m_shell.panels().revealsObject(*s))
        list.openNext();
    if (list.branch("level", levelName(*s), Icon::Dot, false, true, true))
    {
        m_shell.panels().objectTree(*s, list);
        list.close();
    }
    if (list.branch("Level Brushes", "Level Brushes", Icon::Dot))
    {
        const std::vector<LevelBrushFile>& brushes = s->library().brushes();
        for (size_t i = 0; i < brushes.size(); ++i)
        {
            const std::string& name = brushes[i].name;
            const bool open = list.branch(name.c_str(), name, Icon::Dot, _stricmp(name.c_str(), s->activeBrush().c_str()) == 0,
                                          !brushes[i].items.empty());
            if (list.clicked())
                run("EditorBrush.select " + name, "brush");
            if (!open)
                continue;
            for (size_t k = 0; k < brushes[i].items.size(); ++k)
                list.leaf(std::to_string(k).c_str(), brushes[i].items[k].templateName, Icon::Documents);
            list.close();
        }
        list.close();
    }
    if (list.branch("Gameplay Settings", "Gameplay Settings", Icon::Dot))
    {
        const auto settings = [&](const char* name, int size) {
            if (list.leaf(name, name, Icon::Document, m_target == Target::GameplaySettings && m_gameplaySize == size))
            {
                m_target = Target::GameplaySettings;
                m_gameplaySize = size;
            }
        };
        settings("General", 0);
        const int sizes[] = { 16, 32, 64, 128 };
        for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i)
        {
            const std::string size = std::to_string(sizes[i]);
            if (!list.branch(size.c_str(), size, Icon::Folder))
                continue;
            settings("Settings", sizes[i]);
            list.close();
        }
        list.close();
    }
    if (m_levelTool == LevelTool::Road)
        roadTree(*s, list);
    if (m_levelTool == LevelTool::CombatArea && top("Combat Area"))
    {
        const std::vector<LevelObjectFile::CombatAreaData> areas = EditSession::combatAreas();
        for (size_t i = 0; i < areas.size(); ++i)
            if (list.leaf(areas[i].name.c_str(), areas[i].name, Icon::Dot,
                          _stricmp(areas[i].name.c_str(), s->activeCombatArea().c_str()) == 0))
                run("EditorCombatArea.select " + areas[i].name + " -1", "combat areas");
        list.close();
    }
}

void ClassicLayout::terrainTree(EditSession& session, ClassicList& list)
{
    typedef RetailIcons::Small Icon;
    const auto top = [&](const char* name) { return list.branch(name, name, Icon::Dot, false, true, true); };
    const auto general = [&](Target target) {
        if (list.leaf("General", "General", Icon::Document, m_target == target))
            m_target = target;
    };
    if (m_terrainTool == TerrainTool::Texture && top("Ground Properties"))
    {
        general(Target::GroundGeneral);
        if (list.branch("Layers", "Layers", Icon::Folder))
        {
            const EditableTerrain& editable = session.editableTerrain();
            for (int i = 0; i < 6; ++i)
            {
                const std::string texture = editable.active() && editable.ground().layers.count(i)
                                                ? shortName(editable.ground().layers.at(i).detailTexture)
                                                : std::string();
                const std::string id = "Layer_" + std::to_string(i + 1);
                if (list.leaf(id.c_str(), id + (texture.empty() ? "" : " [" + texture + "]"), Icon::Document,
                              m_target == Target::GroundLayer && m_groundLayer == i))
                {
                    m_target = Target::GroundLayer;
                    m_groundLayer = i;
                    session.terrainBrush().layer = i;
                }
            }
            list.close();
        }
        list.close();
    }
    const UndergrowthConfig* const config = m_terrainTool == TerrainTool::Undergrowth ? session.undergrowthConfig() : 0;
    if (config && top("Undergrowth Properties"))
    {
        general(Target::UndergrowthGeneral);
        growthMaterials(list, config->materials, Target::UndergrowthMaterial, Target::UndergrowthType);
        list.close();
    }
    if (m_terrainTool == TerrainTool::Overgrowth && top("Overgrowth Properties"))
    {
        general(Target::OvergrowthGeneral);
        growthMaterials(list, session.overgrowth().materials, Target::OvergrowthMaterial, Target::OvergrowthType);
        if (list.leaf("ShadowMap", "ShadowMap", Icon::Document, m_target == Target::OvergrowthShadow))
        {
            m_target = Target::OvergrowthShadow;
            session.terrainBrush().overgrowthShadow = true;
        }
        list.close();
    }
}

template <class Material>
void ClassicLayout::growthMaterials(ClassicList& list, const std::vector<Material>& materials, Target material, Target type)
{
    typedef RetailIcons::Small Icon;
    const auto menu = [&](const char* id, const char* add, GrowthAsk ask, const char* remove, const auto& choose) {
        if (!list.visible() || !ImGui::BeginPopupContextItem(id))
            return;
        if (add && item(add))
        {
            choose();
            askGrowth(ask);
        }
        else if (remove && item(remove))
        {
            choose();
            askGrowth(GrowthAsk::Remove);
        }
        ImGui::EndPopup();
    };
    const bool open = list.branch("Material", "Material", Icon::Folder, false, true, true);
    if (list.clicked())
        m_target = Target::Nothing;
    menu("add material", "Add Material...", GrowthAsk::AddMaterial, 0, [] {});
    if (!open)
        return;
    for (size_t i = 0; i < materials.size(); ++i)
    {
        const Material& entry = materials[i];
        const bool chosen = m_growthMaterial == entry.id;
        const std::string label = entry.name + " [" + std::to_string(entry.id) + "]";
        const bool types = list.branch(label.c_str(), label, Icon::Documents, chosen && m_target == material,
                                       !entry.types.empty());
        if (list.clicked())
            chooseGrowth(material, entry.id, std::string());
        menu(label.c_str(), "Add Type...", GrowthAsk::AddType, "Remove Material",
             [&] { chooseGrowth(material, entry.id, std::string()); });
        if (!types)
            continue;
        for (size_t k = 0; k < entry.types.size(); ++k)
        {
            const std::string& name = entry.types[k].name;
            if (list.leaf(name.c_str(), name, Icon::Document, chosen && m_target == type && m_growthType == name))
                chooseGrowth(type, entry.id, name);
            menu(name.c_str(), 0, GrowthAsk::Nothing, "Remove Type", [&] { chooseGrowth(type, entry.id, name); });
        }
        list.close();
    }
    list.close();
}

void ClassicLayout::chooseGrowth(Target target, int material, const std::string& type)
{
    m_target = target;
    m_growthMaterial = material;
    m_growthType = type;
    if (target == Target::UndergrowthMaterial || target == Target::UndergrowthType)
        run("EditorUndergrowth.material " + std::to_string(material), "undergrowth");
    else
    {
        session()->terrainBrush().overgrowthMaterial = material;
        session()->terrainBrush().overgrowthShadow = false;
    }
}

void ClassicLayout::askGrowth(GrowthAsk ask)
{
    m_growthAsk = ask;
    m_growthAskOpens = true;
    m_newGrowthName[0] = 0;
    m_newGrowthGeometry.clear();
    m_newGrowthId = 1;
    while (ask == GrowthAsk::AddMaterial && m_newGrowthId < 15 && growthNumberTaken(*session(), m_newGrowthId))
        ++m_newGrowthId;
}

bool ClassicLayout::growthNumberTaken(EditSession& session, int id) const
{
    if (m_terrainTool == TerrainTool::Overgrowth)
        return session.overgrowth().material(id) != 0;
    const UndergrowthConfig* const config = session.undergrowthConfig();
    for (size_t i = 0; config && i < config->materials.size(); ++i)
        if (config->materials[i].id == id)
            return true;
    return false;
}

void ClassicLayout::growthDialog(EditSession& session)
{
    const bool overgrowth = m_terrainTool == TerrainTool::Overgrowth;
    const char* const kTitle = overgrowth ? "Overgrowth" : "Undergrowth";
    const std::string commands = overgrowth ? "EditorOvergrowth." : "EditorUndergrowth.";
    if (m_growthAskOpens)
        ImGui::OpenPopup(kTitle);
    m_growthAskOpens = false;
    if (!ImGui::BeginPopupModal(kTitle, 0, ImGuiWindowFlags_AlwaysAutoResize))
        return;
    const std::string material = std::to_string(m_growthMaterial);
    const bool type = m_target == Target::OvergrowthType || m_target == Target::UndergrowthType;
    std::string line;
    bool ready = true;
    if (m_growthAsk == GrowthAsk::Remove)
    {
        ImGui::TextUnformatted(type ? "Are you sure you want to remove the selected type?"
                                    : "Are you sure you want to remove the selected material and its types?");
        line = type ? commands + "removeType " + material + " " + m_growthType
                    : commands + "removeMaterial " + material;
    }
    else
    {
        if (ImGui::IsWindowAppearing())
            ImGui::SetKeyboardFocusHere();
        ImGui::InputText("Name", m_newGrowthName, sizeof(m_newGrowthName));
        const std::string name = m_newGrowthName;
        ready = !name.empty();
        if (m_growthAsk == GrowthAsk::AddMaterial)
        {
            // The number is the colour the material is painted with; one another material has cannot be chosen.
            for (int id = 1; id <= 15; ++id)
            {
                ImGui::PushID(id);
                ImGui::BeginDisabled(growthNumberTaken(session, id));
                if (ImGui::ColorButton("##colour", ImGui::ColorConvertU32ToFloat4(materialColour(id)),
                                       ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop))
                    m_newGrowthId = id;
                ImGui::EndDisabled();
                ImGui::PopID();
                if (id < 15)
                    ImGui::SameLine();
            }
            ImGui::Text("Colour %d", m_newGrowthId);
            ready = ready && !growthNumberTaken(session, m_newGrowthId);
            line = commands + "addMaterial " + name + " " + std::to_string(m_newGrowthId);
        }
        else if (!overgrowth)
            line = commands + "addType " + material + " " + name;
        else
        {
            ImGui::AlignTextToFramePadding();
            ImGui::Text("Geometry: %s", m_newGrowthGeometry.c_str());
            ImGui::SameLine();
            PropertyPickers::button("geometry", "overgrowth geometry", m_newGrowthGeometry, session, m_newGrowthGeometry);
            ready = ready && !m_newGrowthGeometry.empty();
            line = commands + "addType " + material + " " + name + " " + m_newGrowthGeometry;
        }
    }
    ImGui::BeginDisabled(!ready);
    const bool accepted = ImGui::Button(m_growthAsk == GrowthAsk::Remove ? "Yes" : "OK");
    ImGui::EndDisabled();
    ImGui::SameLine();
    const bool refused = ImGui::Button(m_growthAsk == GrowthAsk::Remove ? "No" : "Cancel");
    if (accepted || refused)
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    if (!accepted)
        return;
    if (m_growthAsk == GrowthAsk::Remove)
        m_target = overgrowth ? Target::OvergrowthGeneral : Target::UndergrowthGeneral;
    run(line, overgrowth ? "overgrowth" : "undergrowth");
}

void ClassicLayout::roadTree(EditSession& session, ClassicList& list)
{
    typedef RetailIcons::Small Icon;
    RoadNetwork& roads = session.roads();
    // A road picked in the view is shown in its place in the tree, and its template in view.
    const bool show = m_showRoad;
    m_showRoad = false;
    if (show)
        list.openNext();
    const bool open = list.branch("Roads", "Roads", Icon::Dot, false, true, true);
    if (m_showRoads)
        list.scrollToTop();
    m_showRoads = false;
    if (open)
    {
        // By template, as the original groups them.
        const std::vector<std::string> names = roads.roadNames();
        std::map<std::string, std::vector<RoadRecord>> byTemplate;
        std::string shown;
        for (size_t i = 0; i < names.size(); ++i)
        {
            RoadRecord road;
            if (!roads.roadRecord(names[i], road))
                continue;
            byTemplate[road.templateName].push_back(road);
            if (road.splineId == session.activeSpline())
                shown = road.templateName;
        }
        for (const auto& group : byTemplate)
        {
            if (show && group.first == shown)
                list.openNext();
            if (!list.branch(group.first.c_str(), group.first, Icon::Folder))
                continue;
            for (const RoadRecord& road : group.second)
            {
                if (list.leaf(road.name.c_str(), road.name, Icon::Dot, road.splineId == session.activeSpline()))
                {
                    session.setActiveSpline(road.splineId, -1);
                    m_target = Target::Road;
                    m_seenSpline = road.splineId;    // not picked in the view: the tree stays where it is
                }
                if (list.visible() && ImGui::BeginPopupContextItem(road.name.c_str()))
                {
                    if (item("Rename..."))
                    {
                        session.setActiveSpline(road.splineId, -1);
                        askRoad(RoadAsk::Rename);
                    }
                    ImGui::EndPopup();
                }
            }
            list.close();
        }
        list.close();
    }
    // Delete on a road chosen here asks to take the road off its spline, as in the original.
    if (m_target == Target::Road && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && !ImGui::GetIO().WantTextInput
        && ImGui::IsKeyPressed(ImGuiKey_Delete, false) && !roads.roadOnSpline(session.activeSpline()).empty())
        askRoad(RoadAsk::Delete);
    if (show)
        list.openNext();
    if (list.branch("Road Templates", "Road Templates", Icon::Dot))
    {
        const std::vector<std::string> names = roads.templateNames();
        for (size_t i = 0; i < names.size(); ++i)
        {
            const bool active = names[i] == session.activeRoadTemplate();
            const auto choose = [&](Target target) {
                run("EditorRoad.activeTemplate " + names[i], "roads");
                m_target = target;
            };
            const bool open = list.branch(names[i].c_str(), names[i], Icon::Documents, active && m_target != Target::RoadTexture);
            if (list.clicked())
                choose(Target::RoadTemplate);
            if (show && active)
                list.scrollHere();
            if (!open)
                continue;
            for (int k = 0; k < 2; ++k)
            {
                const std::string label = k == 0 ? "Primary Texture Layer" : "Secondary Texture Layer";
                if (list.leaf(label.c_str(), label, Icon::Document,
                              active && m_target == Target::RoadTexture && m_roadTexture == k))
                {
                    m_roadTexture = k;
                    choose(Target::RoadTexture);
                }
            }
            list.close();
        }
        list.close();
    }
}

// TweakerBar

void ClassicLayout::drawTweaker()
{
    EditSession* const s = session();
    const bool readOnly = !s || (m_module == Module::Level && m_target == Target::Selection && s->selection().empty());
    const std::string title = std::string(readOnly ? "TweakerBar - Read Only" : "TweakerBar") + kTweaker;
    if (beginPanel(title.c_str(), &m_showTweaker) && s && beginTabs("tweaker"))
    {
        if (ImGui::BeginTabItem("Tweak"))
        {
            drawTweak(*s);
            ImGui::EndTabItem();
        }
        const std::string level = levelName(*s) + "###level";
        if (ImGui::BeginTabItem(level.c_str()))
        {
            tweakLevel(*s);
            ImGui::EndTabItem();
        }
        endTabs();
    }
    ImGui::End();
}

// The right panel

void ClassicLayout::section(const char* title, const std::function<void()>& contents)
{
    bool& open = m_sections[title];
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(open ? ImGuiCol_Header : ImGuiCol_FrameBg));
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.04f, 0.5f));
    ImGui::PushFont(boldFont(), 0.0f);
    const bool clicked = ImGui::Button((std::string(title) + "##section").c_str(), ImVec2(-1.0f, 0.0f));
    ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    noteTestItem(title);
    if (clicked)
        open = !open;
    if (!open)
        return;
    // The box joins its header.
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - ImGui::GetStyle().ItemSpacing.y - 1.0f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(225, 225, 226, 255));
    ImGui::BeginChild(title, ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    ImGui::PopStyleColor();
    contents();
    ImGui::EndChild();
}

void ClassicLayout::drawEditorPanel()
{
    if (!beginPanel("Editor", &m_showEditor))
    {
        ImGui::End();
        return;
    }
    const bool level = m_module == Module::Level;
    if (level || m_module == Module::Terrain)
    {
        const int tool = level ? static_cast<int>(m_levelTool) : static_cast<int>(m_terrainTool);
        if (RetailIcons::image(level ? RetailIcons::Strip::Level : RetailIcons::Strip::Terrain, tool, 32.0f))
            ImGui::SameLine();
        ImGui::PushFont(0, ImGui::GetStyle().FontSizeBase * 1.5f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(level ? kLevelTools[tool].label : kTerrainTools[tool].label);
        ImGui::PopFont();
        ImGui::Separator();
        if (!levelOpen())
            ImGui::TextWrapped("No level is open.");
        else
        {
            // The tool's name stays while the sections scroll.
            ImGui::BeginChild("sections");
            if (level)
                levelSections(*session());
            else
                terrainSections(*session());
            ImGui::EndChild();
        }
    }
    else
        ImGui::TextWrapped("The original's view for this editor is not available yet. What this editor can do is in the "
                           "panel that opened (View > More panels).");
    ImGui::End();
}

void ClassicLayout::levelSections(EditSession& session)
{
    section("General", [&] { generalSection(session); });
    section("Paint", [&] { paintSection(session); });
    section("Roads", [&] { roadSection(session); });
    if (m_levelTool == LevelTool::CombatArea)       // [CHOSEN]: the original has no section for them
        section("Combat Area", [&] { m_shell.panels().combatAreasContents(session); });
    section("Layers", [&] { layerSection(session); });
}

void ClassicLayout::layerSection(EditSession& session)
{
    const GameplayLayerModel& model = session.layerModel();
    std::vector<int> layers;
    if (model.active())
        m_layer = model.activeLayer;
    if (model.active())
    {
        for (size_t i = 0; i < model.layers().size(); ++i)
            if (fitsFilters(model.layers()[i]))
                layers.push_back(model.layers()[i].id);
    }
    else
    {
        const std::vector<EditSession::LayerRow>& rows = session.layerRows();
        for (size_t i = 0; i < rows.size(); ++i)
            layers.push_back(rows[i].layer);
    }
    if (onEmptyLayer() && model.layers().size() < 2)        // the Default layer alone
        ImGui::TextWrapped("No gameplay layer yet: the game cannot start this level.");
    ImGui::PushStyleColor(ImGuiCol_TableRowBg, IM_COL32_WHITE);
    ImGui::PushStyleColor(ImGuiCol_TableRowBgAlt, IM_COL32(239, 239, 239, 255));
    ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(186, 183, 191, 255));
    if (ImGui::BeginTable("layers", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersInnerV
                                           | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY,
                          ImVec2(0.0f, 150.0f)))
    {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Visible", ImGuiTableColumnFlags_WidthFixed, 66.0f);
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthFixed, 160.0f);
        ImGui::TableHeadersRow();
        for (size_t i = 0; i < layers.size(); ++i)
        {
            const std::string id = std::to_string(layers[i]);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            bool visible = !session.isLayerHidden(layers[i]);
            // A disabled layer's number stands between underscores, a locked one's before a star.
            const GameplayLayer* const layer = model.active() ? model.layer(layers[i]) : 0;
            const std::string number = (layer && layer->disabled ? "_" + id + "_" : id) + (session.isLayerLocked(layers[i]) ? "*" : "");
            if (ImGui::Checkbox((number + "###" + id).c_str(), &visible))
                run((visible ? "EditorLayer.show " : "EditorLayer.hide ") + id, "layers");
            ImGui::TableNextColumn();
            if (ImGui::Selectable((session.layerName(layers[i]) + "##" + id).c_str(), m_layer == layers[i]))
            {
                m_layer = layers[i];
                if (model.active())
                    run("EditorLayer.active " + id, "layers");      // where new gameplay objects go
            }
            if (layer && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                askLayer(LayerAsk::Properties, layers[i]);
        }
        ImGui::EndTable();
    }
    ImGui::PopStyleColor(3);

    const auto choose = [&](const char* id, const char* every, const std::vector<std::string>& values,
                            const std::vector<std::string>& labels, std::string& chosen) {
        std::string shown = every;
        for (size_t i = 0; i < values.size(); ++i)
            if (values[i] == chosen)
                shown = labels[i];
        ImGui::SetNextItemWidth(-1.0f);
        if (!ImGui::BeginCombo(id, shown.c_str()))
            return;
        bool changed = ImGui::Selectable(every, chosen.empty());
        if (changed)
            chosen.clear();
        for (size_t i = 0; i < values.size(); ++i)
            if (ImGui::Selectable(labels[i].c_str(), values[i] == chosen))
            {
                chosen = values[i];
                changed = true;
            }
        ImGui::EndCombo();
        if (changed)
            showLayers(session);
    };
    std::vector<std::string> modes = model.filters().modeLabels, players = model.filters().players;
    for (size_t i = 0; i < modes.size(); ++i)
        modes[i] = "Show " + modes[i];
    for (size_t i = 0; i < players.size(); ++i)
        players[i] += " Players";
    ImGui::BeginDisabled(!model.active());
    choose("##modes", "All Game Modes", model.filters().modes, modes, m_modeFilter);
    choose("##players", "All Players", model.filters().players, players, m_playersFilter);
    ImGui::EndDisabled();
}

namespace
{

// A level's own list may spell a game mode in another case than the mod's.
std::vector<std::string>::iterator findWord(std::vector<std::string>& words, const std::string& wanted)
{
    return std::find_if(words.begin(), words.end(),
                        [&](const std::string& word) { return _stricmp(word.c_str(), wanted.c_str()) == 0; });
}

} // namespace

void ClassicLayout::askLayer(LayerAsk ask, int layer)
{
    m_layerAsk = ask;
    m_layerAskOpens = true;
    m_askedLayer = layer;
    m_layerWhy.clear();
    const GameplayLayer* const asked = ask == LayerAsk::Name ? 0 : session()->layerModel().layer(layer);
    std::snprintf(m_layerInput, sizeof(m_layerInput), "%s", asked ? asked->name.c_str() : "");
    m_layerModes = asked ? asked->modes : std::vector<std::string>();
    m_layerPlayers = asked ? asked->players : std::vector<std::string>();
}

void ClassicLayout::layerDialog(EditSession& session)
{
    const char* const title = m_layerAsk == LayerAsk::Name ? "Enter Layer Name"
                            : m_layerAsk == LayerAsk::Properties ? "Layer Properties" : "Delete Layer";
    if (m_layerAskOpens)
        ImGui::OpenPopup(title);
    m_layerAskOpens = false;
    if (!ImGui::BeginPopupModal(title, 0, ImGuiWindowFlags_AlwaysAutoResize))
        return;
    const std::string id = std::to_string(m_askedLayer);
    bool ok = false, done = false;
    if (m_layerAsk == LayerAsk::Delete)
    {
        ImGui::Text("Are you sure you want to delete layer [%s]?", m_layerInput);
        ImGui::TextUnformatted("Its objects go to the Default layer.");
        ok = ImGui::Button("Yes") || ImGui::IsKeyPressed(ImGuiKey_Enter, false);
        ImGui::SameLine();
        done = ImGui::Button("No") || ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ok;
        if (ok)
        {
            run("EditorLayer.remove " + id + " move", "layers");
            m_layer = 1;
        }
    }
    else
    {
        const bool isDefault = m_layerAsk == LayerAsk::Properties && m_askedLayer == 1;
        ImGui::BeginDisabled(isDefault);
        if (ImGui::IsWindowAppearing() && !isDefault)
            ImGui::SetKeyboardFocusHere();
        ok = ImGui::InputText(m_layerAsk == LayerAsk::Name ? "Layer Name:" : "Layer Name", m_layerInput, sizeof(m_layerInput),
                              ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        if (m_layerAsk == LayerAsk::Properties)
        {
            const GameplayFilters& known = session.layerModel().filters();
            const auto boxes = [&](const char* heading, const std::vector<std::string>& values, const std::vector<std::string>& labels,
                                   const char* after, std::vector<std::string>& ticked) {
                ImGui::SeparatorText(heading);
                for (size_t i = 0; i < values.size(); ++i)
                {
                    const std::vector<std::string>::iterator found = findWord(ticked, values[i]);
                    bool on = isDefault || found != ticked.end();
                    if (!ImGui::Checkbox((labels[i] + after).c_str(), &on))
                        continue;
                    if (on)
                        ticked.push_back(values[i]);
                    else
                        ticked.erase(found);
                }
            };
            boxes("Game Types", known.modes, known.modeLabels, "", m_layerModes);
            boxes("Players", known.players, known.players, " Players", m_layerPlayers);
        }
        ImGui::EndDisabled();
        if (!m_layerWhy.empty())
            ImGui::TextUnformatted(m_layerWhy.c_str());
        ok = ImGui::Button("OK") || ok;
        ImGui::SameLine();
        done = ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false) || (ok && isDefault);
        if (ok && !done && m_layerInput[0])
        {
            // Those without a box stay too.
            const auto listed = [](const std::vector<std::string>& ticked) {
                std::string text;
                for (size_t i = 0; i < ticked.size(); ++i)
                    text += (i ? " " : "") + ticked[i];
                return " \"" + text + "\"";
            };
            const std::string name = std::string(" \"") + m_layerInput + "\"";
            const ConsoleLineResult result = runConsoleLine(
                m_layerAsk == LayerAsk::Name ? "EditorLayer.add" + name
                                             : "EditorLayer.properties " + id + name + listed(m_layerModes) + listed(m_layerPlayers));
            done = !result.failed;
            m_layerWhy = done ? std::string() : plainReason(result.output);
        }
    }
    if (done)
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    // A new layer's filters are asked for at once.
    if (ok && done && m_layerAsk == LayerAsk::Name)
        askLayer(LayerAsk::Properties, session.layerModel().activeLayer);
}

// The Default layer is in every game mode.
bool ClassicLayout::fitsFilters(const GameplayLayer& layer) const
{
    const auto has = [](std::vector<std::string> values, const std::string& wanted) {
        return wanted.empty() || findWord(values, wanted) != values.end();
    };
    return layer.id == 1 || (has(layer.modes, m_modeFilter) && has(layer.players, m_playersFilter));
}

void ClassicLayout::showLayers(EditSession& session)
{
    const std::vector<GameplayLayer> layers = session.layerModel().layers();
    for (size_t i = 0; i < layers.size(); ++i)
    {
        const bool visible = fitsFilters(layers[i]);
        if (visible == session.isLayerHidden(layers[i].id))
            run((visible ? "EditorLayer.show " : "EditorLayer.hide ") + std::to_string(layers[i].id), "layers");
    }
}

void ClassicLayout::generalSection(EditSession& session)
{
    const unsigned primary = session.selection().primary();
    IObject* const object = EditSession::object(primary);
    const bool selected = !session.selection().empty();
    const std::string resource = ResourceBrowser::templateOf(m_shell.resources().selected());

    ImGui::BeginDisabled(!object || !object->getTemplate());
    if (fullButton("Select all of same type"))
        selectSameType(session);
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!selected || resource.empty());
    if (fullButton("Replace object(s)"))
        run("EditorSelection.replace " + resource, "replace");
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip(resource.empty() ? "Pick an object's .con file in Resources first." : "With %s, picked in Resources.",
                          resource.c_str());
    float half = buttonWidth(2);
    ImGui::BeginDisabled(!selected);
    if (ImGui::Button("Group", ImVec2(half, 0.0f)))
        run("EditorSelection.groupNew", "group");
    ImGui::SameLine();
    if (ImGui::Button("Ungroup", ImVec2(half, 0.0f)))
        run("EditorSelection.ungroup", "group");
    ImGui::EndDisabled();
    ImGui::BeginDisabled(session.selection().size() != 2);
    if (fullButton("Last Offset Copy"))
        run("EditorClipboard.lastOffsetCopy", "copy");
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Two objects of one template: each Paste then adds one more at the same step.");

    caption("Rotation Mode");
    if (choiceButton("Center", !session.rotateAroundAnchor(), half))
        run("EditorGizmo.pivot 0", "gizmo");
    ImGui::SameLine();
    if (choiceButton("Anchor##rotation", session.rotateAroundAnchor(), half))
        run("EditorGizmo.pivot 1", "gizmo");
    caption("Rotation Speed");
    ImGui::BeginDisabled();
    int rotationSpeed = 50;
    stripedSlider("##rotationSpeed", rotationSpeed, 1, 100);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Not needed: an object turns exactly with the pointer.");
    caption("Movement Mode");
    if (choiceButton("Normal", !session.anchorMoveMode(), half))
        run("EditorGizmo.anchorMode 0", "gizmo");
    ImGui::SameLine();
    if (choiceButton("Anchor##movement", session.anchorMoveMode(), half))
        run("EditorGizmo.anchorMode 1", "gizmo");
    ImGui::BeginDisabled(!selected);
    ImGui::BeginDisabled(!session.anchorMoveMode());
    if (fullButton("Snap to Bounding Box"))
        run("EditorSelection.anchorToBox bottom", "anchor");
    ImGui::EndDisabled();
    if (fullButton("Reset Anchor"))
        run("EditorSelection.resetAnchor", "anchor");
    ImGui::EndDisabled();

    caption("Reload objects");
    ImGui::BeginDisabled(!selected);
    if (ImGui::Button("Selected", ImVec2(half, 0.0f)))
        run("EditorSelection.reload", "reload");
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("All", ImVec2(half, 0.0f)))
        run("EditorLevel.reloadObjects", "reload");
    ImGui::BeginDisabled(!selected);
    if (fullButton("Snap object(s)"))
        session.runSnapToGround();
    ImGui::EndDisabled();
    if (fullButton("Snap all objects"))
        m_shell.panels().confirmSnapAll();
    caption("Align To Anchor");
    ImGui::BeginDisabled(!selected);
    if (ImGui::Button("Stamp", ImVec2(half, 0.0f)))
        run("EditorSelection.alignStamp", "anchor");
    ImGui::SameLine();
    if (ImGui::Button("Align", ImVec2(half, 0.0f)))
        run("EditorSelection.align", "anchor");
    ImGui::EndDisabled();

    caption("Level Settings");
    if (fullButton("Level Settings"))
        m_shell.setPanelVisible("Level settings", true);
    if (fullButton("Set Camera Before Spawn"))
        run("EditorLevelSettings.spawnCameraFromView", "settings");
    caption("Minimap");
    if (choiceButton("Show", m_shell.m_showMinimap, -1.0f))
        m_shell.m_showMinimap = !m_shell.m_showMinimap;
    if (fullButton("Reload##minimap"))
        session.reloadMinimap();
    ImGui::SetNextItemWidth(-1.0f);
    const bool boxes = session.overlays().selectionBoxes;
    if (ImGui::BeginCombo("##selection", boxes ? "BoundingBox" : "None"))
    {
        if (ImGui::Selectable("None", !boxes))
            run("EditorView.overlay selectionBoxes 0", "overlay");
        if (ImGui::Selectable("BoundingBox", boxes))
            run("EditorView.overlay selectionBoxes 1", "overlay");
        ImGui::BeginDisabled();
        ImGui::Selectable("Shade");
        ImGui::EndDisabled();
        unavailableTooltip();
        ImGui::EndCombo();
    }
    const bool box = session.overlays().hoverBox;
    if (choiceButton("Draw Selection Box", box, -1.0f))
        run(box ? "EditorView.overlay hoverBox 0" : "EditorView.overlay hoverBox 1", "overlay");
}

void ClassicLayout::selectSameType(EditSession& session)
{
    IObject* const object = EditSession::object(session.selection().primary());
    if (object && object->getTemplate())
        run("EditorSelection.selectTemplate " + object->getTemplate()->getName(), "select");
}

void ClassicLayout::paintSection(EditSession& session)
{
    caption("Active Brush");
    shownField("##brush", session.activeBrush());
    ImGui::SetItemTooltip("Pick a brush under Level Brushes in Resources, or select objects and define one.");
    if (fullButton("Define Brush"))
        m_shell.setPanelVisible("Bundles and brushes", true);
    ImGui::BeginDisabled(session.activeBrush().empty());
    ImGui::BeginDisabled(session.selection().empty());
    if (fullButton("Add To Brush"))
        run("EditorBrush.addSelection", "brush");
    ImGui::EndDisabled();
    const bool painting = session.brushToolActive();
    if (choiceButton("Paint Mode", painting, -1.0f))
        run(painting ? "EditorBrush.tool 0" : "EditorBrush.tool 1", "brush");
    ImGui::EndDisabled();
}

void ClassicLayout::roadSection(EditSession& session)
{
    RoadNetwork& roads = session.roads();
    if (!roads.isOpen())
    {
        ImGui::TextWrapped("The level's roads are not open (the log says why).");
        return;
    }
    const std::string active = session.activeRoadTemplate();
    const int spline = session.activeSpline();
    const std::string road = spline >= 0 ? roads.roadOnSpline(spline) : std::string();
    ImGui::BeginDisabled(!session.roadToolActive());
    const std::string noSpline = spline < 0 ? "No active spline! Choose one in the view first." : "";
    const std::string noRoad = !noSpline.empty() ? noSpline : road.empty() ? "Spline has no road! Connect gives it one." : "";
    caption("Template");
    shownField("##template", active);
    if (fullButton("Create New Template"))
        askRoad(RoadAsk::NewTemplate);

    caption("Road");
    shownField("##road", road);
    const float half = buttonWidth(2);
    if (ImGui::Button("Connect", ImVec2(half, 0.0f)))
        askRoad(RoadAsk::Connect);
    ImGui::SetItemTooltip("Makes a road of the template on the active spline.");
    ImGui::SameLine();
    if (ImGui::Button("Disconnect", ImVec2(half, 0.0f)))
        runRoad("EditorRoad.disconnect", noRoad);
    // As in the original, the button turns a road built final back into its ghost.
    const bool builtFinal = !road.empty() && !roads.ghost(road);
    if (fullButton(builtFinal ? "Build Ghost Road" : "Build Final Road"))
        runRoad("EditorRoad.build " + road + (builtFinal ? " ghost" : " final"), noRoad, builtFinal ? "" : road);
    if (fullButton("Build All Final Roads"))
        runRoad("EditorRoad.build * final", "", "*");
    if (fullButton("Apply Spline"))
        runRoad("EditorRoad.apply " + road, noRoad);
    ImGui::SetItemTooltip("Sets the ground under the road to the road's surface (undoable).");
    if (fullButton("Refresh"))
        runRoad("EditorRoad.refresh", "", "*");
    if (fullButton("Clean Road Folder"))
        run("EditorRoad.cleanFolder 1", "roads");
    ImGui::SetItemTooltip("Moves unused road meshes into the level's Roads/Unused; nothing is deleted.");

    RoadTemplateRecord record;
    // As in the original, the two boxes are always there, empty without a template.
    ImGui::BeginDisabled(!roads.templateRecord(active, record));
    for (int i = 0; i < 2; ++i)
    {
        std::string picked;
        if (textureSlot(i == 0 ? "1" : "2", record.textures[i], picked))
            run("EditorRoad.templateSet " + active + " texture" + std::to_string(i) + " \"" + picked + "\"", "roads");
    }
    ImGui::EndDisabled();

    caption("Spline");
    if (ImGui::Button("New Spline", ImVec2(half, 0.0f)))
        run("EditorRoad.splineCreate", "roads");
    ImGui::SameLine();
    if (ImGui::Button("Delete Spline", ImVec2(half, 0.0f)))
        runRoad("EditorRoad.splineDelete " + std::to_string(spline), noSpline);
    if (fullButton("Snap Spline"))
        runRoad("EditorRoad.splineSnap " + std::to_string(spline), noSpline);
    ImGui::SetItemTooltip("Put every point of the spline on the ground and keep it there.");
    const std::string noPoint = session.activeSplinePoint() < 0 ? "No spline point is selected. Click an end point first." : "";
    if (ImGui::Button("Merge Copy", ImVec2(half, 0.0f)))
        runRoad("EditorRoad.splineMark", noPoint);
    ImGui::SetItemTooltip("Select the end point the splines join at first.");
    ImGui::SameLine();
    if (ImGui::Button("Merge Paste", ImVec2(half, 0.0f)))
        runRoad("EditorRoad.splineMerge", !noPoint.empty() ? noPoint
                                          : session.markedSpline() < 0 ? "Use Merge Copy on the other spline first."
                                          : session.markedSpline() == spline ? "Select a point of another spline than the copied one."
                                                                             : "");
    ImGui::EndDisabled();
}

void ClassicLayout::askRoad(RoadAsk ask)
{
    m_roadAsk = ask;
    m_roadAskOpens = true;
    if (ask == RoadAsk::Message)
        return;
    m_roadWhy.clear();
    const std::string name = ask == RoadAsk::Connect ? m_roadName
                             : ask == RoadAsk::Rename ? session()->roads().roadOnSpline(session()->activeSpline()) : std::string();
    std::snprintf(m_roadInput, sizeof(m_roadInput), "%s", name.c_str());
}

void ClassicLayout::runRoad(const std::string& line, const std::string& why, const std::string& built)
{
    m_roadWhy = why;
    if (why.empty())
    {
        const ConsoleLineResult result = runConsoleLine(line);
        m_roadWhy = result.failed ? plainReason(result.output)
                  : built.empty() ? std::string() : session()->roadsWithoutPoints(built);
        if (m_roadWhy.empty() && !result.failed)
            return;
    }
    logLine(LogLevel::Warning, "roads: %s", m_roadWhy.c_str());
    askRoad(RoadAsk::Message);
}

void ClassicLayout::roadDialog(EditSession& session)
{
    const char* const title = m_roadAsk == RoadAsk::Connect ? "Create Road" : m_roadAsk == RoadAsk::NewTemplate ? "Create Road Template"
                              : m_roadAsk == RoadAsk::Rename ? "Rename Road" : m_roadAsk == RoadAsk::Delete ? "Delete Road" : "Roads";
    if (m_roadAskOpens)
        ImGui::OpenPopup(title);
    m_roadAskOpens = false;
    if (!ImGui::BeginPopupModal(title, 0, ImGuiWindowFlags_AlwaysAutoResize))
        return;
    if (m_roadAsk == RoadAsk::Message)
    {
        ImGui::TextUnformatted(m_roadWhy.c_str());
        if (ImGui::Button("OK") || ImGui::IsKeyPressed(ImGuiKey_Escape))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    const std::string road = session.roads().roadOnSpline(session.activeSpline());
    if (m_roadAsk == RoadAsk::Delete)
    {
        ImGui::Text("Are you sure you want to delete road [%s]?", road.c_str());
        const bool yes = ImGui::Button("Yes") || ImGui::IsKeyPressed(ImGuiKey_Enter, false);
        ImGui::SameLine();
        if (ImGui::Button("No") || ImGui::IsKeyPressed(ImGuiKey_Escape) || yes)
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        if (yes)
            run("EditorRoad.disconnect", "roads");
        return;
    }
    std::string line = "EditorRoad.templateCreate ";
    std::string missing;
    if (m_roadAsk == RoadAsk::Rename)
        line = "EditorRoad.rename " + road + " ";
    else if (m_roadAsk == RoadAsk::Connect)
    {
        line = "EditorRoad.connect ";
        if (session.activeSpline() < 0)
            missing = "No active spline! Choose one in the view first.";
        else if (!road.empty())
            missing = "The spline already has the road [" + road + "]. Disconnect it first.";
        else if (session.activeRoadTemplate().empty())
            missing = "No active RoadTemplate! Choose one under Road Templates in Resources first.";
        else
            ImGui::Text("Template: %s", session.activeRoadTemplate().c_str());
    }
    if (ImGui::IsWindowAppearing())
        ImGui::SetKeyboardFocusHere();
    const bool entered = ImGui::InputText("Name", m_roadInput, sizeof(m_roadInput),
                                          ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    const std::string why = missing.empty() ? m_roadWhy : missing;
    if (!why.empty())
        ImGui::TextUnformatted(why.c_str());
    ImGui::BeginDisabled(!missing.empty());
    const bool pressed = ImGui::Button("OK");
    ImGui::EndDisabled();
    ImGui::SameLine();
    bool done = ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape);
    if (missing.empty() && !done && (pressed || entered))
    {
        const std::string name = m_roadInput;
        const ConsoleLineResult result = name.empty() ? ConsoleLineResult() : runConsoleLine(line + "\"" + name + "\"");
        done = !name.empty() && !result.failed;
        m_roadWhy = name.empty() ? "Name cannot be empty!" : done ? std::string() : plainReason(result.output);
        if (done && m_roadAsk == RoadAsk::Connect)
            m_roadName = name;
        if (done && m_roadAsk == RoadAsk::NewTemplate)
        {
            run("EditorRoad.activeTemplate " + name, "roads");
            m_target = Target::RoadTemplate;
        }
    }
    if (done)
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void ClassicLayout::terrainSections(EditSession& session)
{
    TerrainBrushSettings& brush = session.terrainBrush();
    section("General", [&] {
        std::string why;
        if (!session.terrain().available(why))
            ImGui::TextWrapped("The terrain cannot be edited: %s.", why.c_str());
        caption("Brush size");
        const float cell = session.undergrowthScale();
        if (session.undergrowthToolActive() && cell > 0.0f)
        {
            // This tool has a radius of its own, in metres.
            const int shown = std::min(std::max(static_cast<int>(session.undergrowthRadius() / cell + 0.5f), 1), 50);
            int size = shown;
            stripedSlider("Brush size", size, 1, 50);
            std::string ignored;
            if (size != shown)
                session.setUndergrowthRadius(size * cell, ignored);
        }
        else
            stripedSlider("Brush size", brush.size, 1, 50);
        caption("Brush strength");
        stripedSlider("Brush strength", brush.strength, 1, 100);
        const float half = buttonWidth(2);
        if (choiceButton("Raise", brush.raise, half))
            brush.raise = !brush.raise;
        ImGui::SameLine();
        if (choiceButton("Lower", brush.lower, half))
            brush.lower = !brush.lower;
        caption("Height");
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputFloat("##height", &brush.height, 1.0f, 0.0f, "%.3f"))
            brush.height = std::min(std::max(brush.height, 0.0f), session.terrain().highest());
        caption("Minimap");
        if (choiceButton("Show", m_shell.m_showMinimap, -1.0f))
            m_shell.m_showMinimap = !m_shell.m_showMinimap;
        if (fullButton("Reload##minimap"))
            session.reloadMinimap();
        ImGui::BeginDisabled();
        choiceButton("Paint##minimap", true, -1.0f);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("The brush always paints on the minimap too.");
    });
    section("Surrounding Terrain", [&] { m_shell.panels().terrainPanel().surroundingContents(session); });
    section("Texture", [&] { textureSection(session); });
    section("Undergrowth", [&] { undergrowthSection(session); });
    section("Overgrowth", [&] { overgrowthSection(session); });
}

void ClassicLayout::undergrowthSection(EditSession& session)
{
    const UndergrowthConfig* const config = session.undergrowthConfig();
    std::string name;
    for (size_t i = 0; config && i < config->materials.size(); ++i)
        if (config->materials[i].id == session.undergrowthMaterial())
            name = config->materials[i].name;
    ImGui::BeginDisabled(!session.undergrowthToolActive());
    materialBox(session.undergrowthMaterial(), name);
    if (fullButton("Import DetailLayers"))
        run("EditorUndergrowth.importDetailLayers", "undergrowth");
    if (fullButton("Generate All##undergrowth"))
        run("EditorUndergrowth.generateAll", "undergrowth");
    ImGui::EndDisabled();
}

void ClassicLayout::overgrowthSection(EditSession& session)
{
    TerrainBrushSettings& brush = session.terrainBrush();
    ImGui::BeginDisabled(!session.terrainToolActive() || brush.mode != TerrainBrush::Overgrowth);
    if (brush.overgrowthShadow)
    {
        // [CHOSEN]: the original has its ShadowMapColor row only.
        caption("Shadow");
        stripedSlider("Shadow", brush.overgrowthShade, 0, 255);
    }
    else
    {
        const OvergrowthMaterial* const material = session.overgrowth().material(brush.overgrowthMaterial);
        materialBox(brush.overgrowthMaterial, material ? material->name : std::string());
    }
    if (fullButton("Generate All##overgrowth"))
        run("EditorTerrain.generateOvergrowth", "terrain");
    ImGui::EndDisabled();
}

const char* const ClassicLayout::kTargaFilter = "Targa (*.tga)\0*.tga\0";
const char* const ClassicLayout::kDdsFilter = "DDS textures (*.dds)\0*.dds\0";

void ClassicLayout::runOnPicked(const char* filter, const std::string& command)
{
    char path[MAX_PATH] = "";
    if (pickFile(filter, path, sizeof(path)))
        run(command + "\"" + path + "\"", "terrain");
}

// The original's import buttons: a click takes the picture in the map's folder, a right-click asks for a picture. The
// original copied the chosen picture into the map's folder first; this one is read where it is [CHOSEN].
void ClassicLayout::importButton(const char* label, const std::string& command, float width)
{
    if (ImGui::Button(label, ImVec2(width, 0.0f)))
        run(command + "-", "terrain");
    ImGui::SetItemTooltip("Imports the picture in the map's folder. Right-click to choose another picture.");
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
        runOnPicked(kTargaFilter, command);
}

void ClassicLayout::textureSection(EditSession& session)
{
    TerrainBrushSettings& brush = session.terrainBrush();
    const EditableTerrain& editable = session.editableTerrain();
    const float half = buttonWidth(2), third = buttonWidth(3);
    caption("Texture");
    const std::map<int, GroundLayer> layers = editable.active() ? editable.ground().layers : std::map<int, GroundLayer>();
    for (int i = 0; i < 6; ++i)
    {
        const std::map<int, GroundLayer>::const_iterator it = layers.find(i);
        const std::string texture = it == layers.end() ? std::string()
                                  : m_showColorTextures ? it->second.colorTexture : it->second.detailTexture;
        const float left = ImGui::GetCursorPosX();
        const std::string id = "##slot" + std::to_string(i);
        if (ImGui::Selectable(id.c_str(), brush.layer == i, ImGuiSelectableFlags_AllowOverlap, ImVec2(0.0f, 32.0f)))
        {
            brush.layer = i;
            m_groundLayer = i;
            m_target = Target::GroundLayer;
        }
        ImGui::SameLine(left + 4.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%d", i + 1);
        ImGui::SameLine(left + 20.0f);
        if (TexturePalette::image(texture, 32.0f))
            ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(shortName(texture).c_str());
    }
    if (choiceButton("Detail Mode", !m_showColorTextures, half))
        m_showColorTextures = false;
    ImGui::SameLine();
    if (choiceButton("Color Mode", m_showColorTextures, half))
        m_showColorTextures = true;

    caption("Paint Mode");
    const struct { const char* label; TerrainPaintMode mode; } modes[] = {
        { "Detail", TerrainPaintMode::Detail }, { "Color", TerrainPaintMode::Color }, { "Both", TerrainPaintMode::Both },
    };
    for (int i = 0; i < 3; ++i)
    {
        if (i)
            ImGui::SameLine();
        if (choiceButton(modes[i].label, brush.paintMode == modes[i].mode, third))
            brush.paintMode = modes[i].mode;
    }
    ImGui::BeginDisabled(brush.paintMode == TerrainPaintMode::Detail);
    if (choiceButton("Texture##source", brush.colorFromTexture, half))
        brush.colorFromTexture = true;
    ImGui::SameLine();
    if (choiceButton("Color##source", !brush.colorFromTexture, half))
        brush.colorFromTexture = false;
    ImGui::EndDisabled();
    const std::string mode = terrainPaintModeName(brush.paintMode);
    if (ImGui::Button("Merge", ImVec2(half, 0.0f)))
        run("EditorTerrain.merge " + mode, "terrain");
    ImGui::SetItemTooltip("Keeps the strokes.");
    ImGui::SameLine();
    if (ImGui::Button("Clear", ImVec2(half, 0.0f)))
        run("EditorTerrain.clearEdits " + mode, "terrain");
    ImGui::SetItemTooltip("Drops the strokes made since the last Merge.");
    if (editable.active() && editable.technique() != 3)
        ImGui::TextWrapped("Strokes show in Render > Detail Texture Mode, colours also after Merge.");

    caption("Import");
    ImGui::BeginDisabled(!editable.active());
    if (ImGui::Button("All##import", ImVec2(half, 0.0f)))
        for (const char* const what : { "base", "4", "5", "6" })
            run(std::string("EditorTerrain.importDetailLayers ") + what + " -", "terrain");
    ImGui::SetItemTooltip("Imports the map's BaseDetailLayers.tga and DetailLayers345.tga.");
    ImGui::SameLine();
    importButton("Base", "EditorTerrain.importDetailLayers base ", half);
    static const char* const kLayers[] = { "4", "5", "6" };
    for (int i = 0; i < 3; ++i)
    {
        if (i)
            ImGui::SameLine();
        importButton(kLayers[i], std::string("EditorTerrain.importDetailLayers ") + kLayers[i] + " ", third);
    }
    importButton("ColorMap", "EditorTerrain.importColorMap ", -1.0f);
    ImGui::EndDisabled();
    caption("Low Detail Texture");
    ImGui::BeginDisabled(!editable.active());
    if (fullButton("Set Low Detail Texture"))
        runOnPicked(kDdsFilter, "EditorTerrain.lowDetailTexture ");
    ImGui::SetItemTooltip("The texture drawn over the distant ground; saved with the map.");
    if (fullButton("Generate Low Detailmap"))
        run("terrain.generateLowDetailmaps", "terrain");
    ImGui::SetItemTooltip("Shows the distant ground as it is painted now. A save makes its files in any case.");
    ImGui::EndDisabled();
}

void ClassicLayout::drawOutput()
{
    if (beginPanel("Output", &m_showOutput))
    {
        const float room = ImGui::GetContentRegionAvail().x;
        ImGui::BeginChild("left", ImVec2(room * 0.6f, 0.0f));
        const ImVec4 red(0.85f, 0.0f, 0.0f, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
        ImGui::BeginChild("text", ImVec2(0.0f, -ImGui::GetFrameHeightWithSpacing()), ImGuiChildFlags_Borders);
        ImGui::PushFont(g_courier, g_courier ? 15.0f : 0.0f);
        const LogLevel least = m_debugTab ? LogLevel::Warning : LogLevel::Info;     // [CHOSEN]: Debug has what went wrong
        m_shell.drawLogLines(least, red, red);
        ImGui::PopFont();
        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
            ImGui::OpenPopup("text menu");
        if (ImGui::BeginPopup("text menu"))
        {
            if (item("Copy"))
                m_shell.copyLogLines(least);
            if (item("Clear All"))
                clearRecentLog();
            ImGui::EndPopup();
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
        // The tabs stand below the text.
        if (beginTabs("output"))
        {
            const char* const tabs[] = { "Output", "Debug" };
            for (int i = 0; i < 2; ++i)
                if (ImGui::BeginTabItem(tabs[i]))
                {
                    m_debugTab = i == 1;
                    ImGui::EndTabItem();
                }
            endTabs();
        }
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("right");
        drawConsoleLine();
        ImGui::EndChild();
    }
    ImGui::End();
}

// [CHOSEN]: the original's two drop-downs and text field, as a console line: an object, one of its commands and what
// it takes, or a whole line in the field alone.
void ClassicLayout::drawConsoleLine()
{
    std::set<std::string> objects, methods;
    if (dice::hfe::mainConsoleObjects)
    {
        const dice::hfe::ConsoleObjects::ConsoleObjectList& all = dice::hfe::mainConsoleObjects->getConsoleObjects();
        for (dice::hfe::ConsoleObjects::ConsoleObjectList::const_iterator it = all.begin(); it != all.end(); ++it)
        {
            objects.insert((*it)->getObjectName());
            if (m_consoleObject == (*it)->getObjectName())
                methods.insert((*it)->getFunctionName());
        }
    }
    const auto choose = [](const char* id, const std::set<std::string>& names, std::string& chosen) {
        ImGui::SetNextItemWidth(130.0f);
        if (!ImGui::BeginCombo(id, chosen.c_str()))
            return false;
        bool changed = false;
        for (std::set<std::string>::const_iterator it = names.begin(); it != names.end(); ++it)
            if (ImGui::Selectable(it->c_str(), *it == chosen))
            {
                chosen = *it;
                changed = true;
            }
        ImGui::EndCombo();
        return changed;
    };
    if (choose("##object", objects, m_consoleObject))
        m_consoleMethod.clear();
    ImGui::SameLine();
    choose("##method", methods, m_consoleMethod);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-60.0f);
    if (m_consoleAsked)
        ImGui::SetKeyboardFocusHere();
    m_consoleAsked = false;
    bool entered = ImGui::InputText("##line", m_consoleText, sizeof(m_consoleText), ImGuiInputTextFlags_EnterReturnsTrue);
    entered = (!playTestActive() && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_E)) || entered;
    ImGui::SameLine();
    entered = RetailIcons::button(RetailIcons::Strip::Console, 3, "Run", false) || entered;
    ImGui::SameLine();
    const bool clear = RetailIcons::button(RetailIcons::Strip::Console, 4, "Clear", false);
    const std::string command = m_consoleMethod.empty() ? std::string() : m_consoleObject + "." + m_consoleMethod + " ";
    if (entered && session() && !(command + m_consoleText).empty())
        m_shell.panels().submit(*session(), command + m_consoleText, "console");
    if (clear)
    {
        m_consoleObject.clear();
        m_consoleMethod.clear();
        m_consoleText[0] = 0;
    }
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(171, 171, 171, 255));
    ImGui::BeginChild("area", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders);
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

} // namespace bf2editor
