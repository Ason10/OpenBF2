// The original BF2 Editor's window layout over this editor's functions: the editor drop-down and tool buttons, the
// Resources tree and TweakerBar on the left, the chosen editor's tools on the right, Output along the bottom, the
// status bar and the original menus. [CHOSEN, not recovered] Every control runs the console command or panel that
// already does its work; what this editor cannot do yet is shown disabled and says so. Editor-only code.
#ifndef BF2EDITOR_APP_CLASSICLAYOUT_H
#define BF2EDITOR_APP_CLASSICLAYOUT_H

#include "Framework/EditorConfig.h"

#include "App/EditSession.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

struct ImFont;
struct ImGuiViewport;
typedef unsigned int ImGuiID;

namespace bf2editor
{

class ClassicList;
class EditorSettings;
class EditorShell;
struct SettingSpec;
struct RoadTemplateRecord;
struct ShellStatus;

class ClassicLayout
{
public:
    explicit ClassicLayout(EditorShell& shell);

    // The original's colours and font, on ImGui's current context.
    static void applyStyle();
    static ImFont* boldFont();
    // The dock layout used when none is saved.
    static void buildDockLayout(ImGuiID dockspace, const ImGuiViewport* viewport);

    // Opens every panel and bar of the layout.
    void showPanels();

    void loadSettings(const EditorSettings& settings);
    void saveSettings(EditorSettings& settings) const;

    // The menu bar, toolbar and status bar: before the dockspace, which takes the room they leave.
    void drawBars(const ShellStatus& status, bool fullView);
    // The four docked windows; nothing in the full view.
    void drawWindows(const ShellStatus& status, bool fullView);

private:
    // The editor drop-down's entries, in the original's order.
    enum class Module
    {
        Animation,
        Level,
        Material,
        Object,
        Terrain
    };
    // Toolbar cells, in the original's order.
    enum class LevelTool
    {
        Select,
        Move,
        Rotate,
        Paint,
        Measure,
        Road,
        CombatArea
    };
    enum class TerrainTool
    {
        Modify,
        Smooth,
        Level,
        Platform,
        Random,
        Texture,
        Undergrowth,
        Overgrowth
    };
    // What the TweakerBar's Tweak tab edits.
    enum class Target
    {
        Selection,
        GroundGeneral,
        GroundLayer,
        UndergrowthGeneral,
        UndergrowthMaterial,
        UndergrowthType,
        OvergrowthGeneral,
        OvergrowthMaterial,
        OvergrowthType,
        OvergrowthShadow,
        Nothing,
        Road,
        RoadTemplate,
        RoadTexture,
        GameplaySettings
    };

    EditSession* session() const;
    bool levelOpen() const { return session() != 0; }
    // The original offers File > New in its terrain editor; with no level open every module does.
    bool newLevelOffered() const;
    void run(const std::string& line, const char* what = "editor") const;

    void chooseModule(Module module);
    void chooseLevelTool(LevelTool tool);
    static std::string levelToolKeys(LevelTool tool);   // "Alt+G"; "" when only Ctrl and its number choose it
    void chooseTerrainTool(TerrainTool tool);
    void stopTools();
    // Follows a tool changed elsewhere (a shortcut, a command) into the toolbar and the right panel.
    void followTools();
    void listShortcuts();
    void handleKeys();          // the original's shortcuts that the shortcut table does not have
    int activeTool() const;     // the session's own tool, one number for every kind

    // App/ClassicMenus.cpp
    void drawMenuBar();
    // A menu item with the original's tick; while it is under the pointer the status bar shows it and its shortcut.
    bool item(const char* label, const std::string& shortcut = std::string(), bool checked = false, bool enabled = true);
    // One the original had and this editor cannot do yet.
    void unavailable(const char* label);
    template <size_t N>
    void unavailable(const char* const (&labels)[N])
    {
        for (size_t i = 0; i < N; ++i)
            unavailable(labels[i]);
    }
    void fileMenu();
    void editMenu();
    void viewMenu();
    void renderMenu();
    void cameraMenus();
    void layersMenu();
    void lightMenu();
    void helpMenu();
    void snapMenu();
    void compileMenu();
    void toolsMenu();
    void modMenu();
    void levelEditorMenu();
    // A command of the LevelEditor or TerrainEditor menu, by its name in the original. Without an action: not available yet.
    struct LevelCommand
    {
        const char*           label;
        bool                  enabled;
        std::function<void()> action;
        std::string           keys;     // "" for the one of the shortcut table
    };
    std::vector<LevelCommand> levelCommands();
    std::vector<LevelCommand> terrainCommands();
    void commandEntry(const LevelCommand& command, const std::string& keys);
    void levelEditorKeys();     // the commands that were given a key
    void terrainEditorMenu();
    void roadMenu(EditSession& session);
    void combatAreaMenu(EditSession& session);
    void viewportMenu();        // the right button clicked in the 3D view
    void spawnerEntries(EditSession& session, const std::vector<EditSession::LevelObjectRow>& controlPoints);
    void triggerableEntries(EditSession& session);
    void connectEntries(EditSession& session, const std::vector<EditSession::LevelObjectRow>& controlPoints,
                        const std::vector<EditSession::SupplyPoint>& supply,
                        const EditSession::SupplyPoint& selected);

    void drawToolbar();
    void drawStatusBar(const ShellStatus& status);
    void drawResources(const std::string& mod);
    void drawTree(const std::string& mod, ClassicList& list);
    void roadTree(EditSession& session, ClassicList& list);
    void terrainTree(EditSession& session, ClassicList& list);
    // The Material folder of the two growth tools; `types` gives a material's type names.
    template <class Material>
    void growthMaterials(ClassicList& list, const std::vector<Material>& materials, Target material, Target type);
    void chooseGrowth(Target target, int material, const std::string& type);
    // Asks for a new material or type of the open growth tool, or whether to remove the chosen one.
    enum class GrowthAsk { Nothing, AddMaterial, AddType, Remove };
    void askGrowth(GrowthAsk ask);
    void growthDialog(EditSession& session);
    bool growthNumberTaken(EditSession& session, int id) const;
    // Asks for a road's or road template's name, or says why a road button did nothing.
    enum class RoadAsk { Message, Connect, NewTemplate, Rename, Delete };
    void askRoad(RoadAsk ask);
    void roadDialog(EditSession& session);
    // Asks for a new layer's name, a layer's name and filters, or whether to remove the layer.
    enum class LayerAsk { Name, Properties, Delete };
    void askLayer(LayerAsk ask, int layer = 0);
    void layerDialog(EditSession& session);
    // Runs the line, or shows why it cannot be run when "why" says so.
    void runRoad(const std::string& line, const std::string& why, const std::string& built = std::string());
    void drawTweaker();
    // App/ClassicTweaker.cpp
    void drawTweak(EditSession& session);
    void tweakSelection(EditSession& session);
    // Which of a template's rows, in the open group: all, a group inside it for each category; its control point id
    // alone; or all but that.
    enum class TemplateRows
    {
        Grouped,
        ControlPointId,
        Others
    };
    template <class List>
    void tweakTemplate(EditSession& session, const std::string& name, List& grid, TemplateRows rows);
    // A level setting's row; the command a change makes goes to `line`.
    template <class List>
    void tweakSetting(EditSession& session, List& grid, const char* label, const SettingSpec& spec, int part, std::string& line);
    void tweakGameplay(EditSession& session);
    void tweakGround(EditSession& session);
    void tweakUndergrowth(EditSession& session);
    void tweakOvergrowth(EditSession& session);
    void tweakRoad(EditSession& session);
    void tweakRoadTemplate(EditSession& session);
    void tweakLevel(EditSession& session);
    // The menu on the headers of the level's tab: the lightmap settings' two modes.
    void lightmapModeMenu(EditSession& session);
    void drawEditorPanel();
    void levelSections(EditSession& session);
    void generalSection(EditSession& session);
    void selectSameType(EditSession& session);
    void paintSection(EditSession& session);
    void roadSection(EditSession& session);
    void layerSection(EditSession& session);
    bool fitsFilters(const GameplayLayer& layer) const;
    void showLayers(EditSession& session);      // those the two filters let through; hides the others
    void terrainSections(EditSession& session);
    void textureSection(EditSession& session);
    static const char* const kTargaFilter;
    static const char* const kDdsFilter;
    // Asks for a file and runs the command with it.
    void runOnPicked(const char* filter, const std::string& command);
    void importButton(const char* label, const std::string& command, float width);
    void undergrowthSection(EditSession& session);
    void overgrowthSection(EditSession& session);
    // A box with a header that opens and closes it.
    void section(const char* title, const std::function<void()>& contents);
    void openSectionOf(LevelTool tool);
    void drawOutput();
    void drawConsoleLine();

    EditorShell& m_shell;
    Module       m_module = Module::Level;
    LevelTool    m_levelTool = LevelTool::Move;
    TerrainTool  m_terrainTool = TerrainTool::Modify;
    int          m_seenTool = -1;
    std::map<std::string, bool> m_sections = { { "General", true } };     // which are open
    bool         m_findFile = false;        // open the file search over Resources
    bool         m_loadAsked = false;       // Ctrl+O: the toolbar's Load menu
    Target       m_target = Target::Selection;
    int          m_groundLayer = 0;
    int          m_growthMaterial = 0;      // the undergrowth or overgrowth material m_target is about
    std::string  m_growthType;              // and its type
    GrowthAsk    m_growthAsk = GrowthAsk::Nothing;
    bool         m_growthAskOpens = false;
    char         m_newGrowthName[64] = "";
    std::string  m_newGrowthGeometry;
    int          m_newGrowthId = 1;
    int          m_roadTexture = 0;
    int          m_gameplaySize = 0;        // the players of Target::GameplaySettings; 0 the General ones
    int          m_layer = 1;               // the one the Layers menu works on
    std::string  m_modeFilter;              // "" for every one
    std::string  m_playersFilter;
    bool         m_showRoad = false;        // open the Roads tree at the active spline's road
    bool         m_showRoads = false;       // scroll Resources to the Roads tree
    unsigned     m_seenObject = 0;
    float        m_menuPoint[3] = {};       // where the 3D view's menu was opened
    bool         m_menuOnGround = false;    // there is something there
    std::string  m_hint;                    // the status bar's, from the menu item under the pointer
    bool         m_debugTab = false;
    int          m_seenSpline = -1;
    // The properties shown of the selected object's template, and the history revision they were read at.
    std::string  m_templateShown;
    unsigned     m_templateRevision = 0;
    bool         m_templateReadOnly = false;
    std::vector<EditSession::TemplateProperty> m_templateProperties;
    bool         m_showColorTextures = false;
    RoadAsk      m_roadAsk = RoadAsk::Message;
    bool         m_roadAskOpens = false;
    char         m_roadInput[64] = "";
    LayerAsk     m_layerAsk = LayerAsk::Name;
    bool         m_layerAskOpens = false;
    int          m_askedLayer = 1;
    char         m_layerInput[64] = "";
    std::string  m_layerWhy;                // why the last OK did nothing
    std::vector<std::string> m_layerModes, m_layerPlayers;      // the filters ticked in the window
    std::string  m_roadName;                // the last road connected, offered for the next one
    std::string  m_roadWhy;                 // what stopped the last road command
    std::string  m_consoleObject;           // the Output panel's console line
    std::string  m_consoleMethod;
    char         m_consoleText[256] = "";
    bool         m_consoleAsked = false;    // Ctrl+F: the console line takes the keyboard

    bool m_showTweaker = true;
    bool m_showEditor = true;
    bool m_showOutput = true;
    bool m_showToolbar = true;
    bool m_showStatusBar = true;
};

} // namespace bf2editor

#endif // BF2EDITOR_APP_CLASSICLAYOUT_H
