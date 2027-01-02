// Code/Tools/BF2Editor/App/ResourceBrowser.h

// The resource browser (WP4 part 2, E3): the mod's content as the engine'S file system sees it -
// the mounted archives (Objects, Common, Menu, Fonts, Shaders) layered over the mod folders - listed
// lazily, one folder at a time, through io::FileManager::findFiles (+0x34). An object template's .con
// file under Objects/ can be dragged onto the 3D view to place one (WP6 part 2, ViewportTools). Editor-
// only code (D3).
#ifndef BF2EDITOR_APP_RESOURCEBROWSER_H
#define BF2EDITOR_APP_RESOURCEBROWSER_H

#include "Framework/EditorConfig.h"

#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace bf2editor
{

class ClassicList;
class EditorSettings;

class ResourceBrowser
{
public:
    ResourceBrowser();

    // Bookmarked files and the templates placed last, in the editor's settings
    // (resources.bookmarks, resources.recent: paths joined by ';').
    void loadSettings(const EditorSettings& settings);
    void saveSettings(EditorSettings& settings) const;
    // A template file was placed from the panel: it goes to the top of the recent list.
    void noteUsed(const std::string& path);
    // Chooses a bookmarked file (0 is the first), and the tree opens at it; false when there are not that many.
    bool goToBookmark(size_t index);

    // Draws the "Resources" window (between ImGuiHost::beginFrame and endFrame).
    void draw(bool* open);
    // The same for the original's layout (App/ClassicLayout), which has a window of its own: the folders that
    // hold templates as rows of its list, and the search, preview, bookmarks and recent files for a popup.
    void listMod(ClassicList& list);
    void listEditorFolder(ClassicList& list);
    // The tree is to open at a file below these rows, until opened(): a file that is not there keeps no folder open.
    // A file chosen while the tree was drawn stays for the next time.
    const std::string& toReveal() const { return m_reveal; }
    bool opensMod() const { return !m_reveal.empty() && !opensEditorFolder(); }
    bool opensEditorFolder() const { return revealsBelow(m_editorFolder); }
    void opened(const std::string& revealed) { if (m_reveal == revealed) m_reveal.clear(); }
    void drawTools();

    // Adds a root folder (e.g. the open level's directory) below the archive roots.
    void addRoot(const std::string& path);

    // The objects below Objects/Roads, intersections and the like: each has a folder of its name, a road template has not.
    std::vector<std::string> roadObjects();

    const std::string& selected() const { return m_selected; }

    // The drag-and-drop payload of a template file: its engine path, NUL-terminated.
    static const char* templatePayloadType() { return "BF2E_TEMPLATE_CON"; }
    // The template a file defines, named after the file as the Objects tree names them:
    // "Objects/.../barrel_yellow/barrel_yellow.con" -> "barrel_yellow"; empty for anything that is not
    // a .con file under Objects/.
    static std::string templateOf(const std::string& path);

private:
    struct Node
    {
        std::string       path;         // engine path, no trailing slash
        std::string       name;
        bool              isDirectory;
        unsigned int      size;
        bool              listed;
        bool              templates;    // a .con file is somewhere below it, or it is one
        std::vector<Node> children;
    };

    struct NoCase
    {
        bool operator()(const std::string& a, const std::string& b) const { return _stricmp(a.c_str(), b.c_str()) < 0; }
    };
    struct BuildNode
    {
        std::map<std::string, BuildNode, NoCase>    dirs;
        std::map<std::string, unsigned int, NoCase> files;
    };

    void list(Node& node);
    static void flatten(const BuildNode& from, Node& to);
    void drawControls();    // the search field, Refresh and Preview
    void drawFound();       // what the search finds
    void drawMarked();      // bookmarks and recently placed
    void listNode(ClassicList& list, Node& node);
    bool revealsBelow(const Node& folder) const;
    void folderMenu(Node& node);         // on a right click: every template below the folder, to go to
    void templatesOf(Node& node, std::vector<const Node*>& found);
    std::string m_reveal;                // the file the tree opens at next
    void refresh();
    void drawNode(Node& node);
    // One file row: selectable, a drag source for template files, and a context menu to bookmark it.
    void drawFile(const std::string& path, const std::string& label, unsigned int size);
    // For the last item: the drag onto the level (true while it is dragged) and the bookmark menu.
    static bool dragTemplate(const std::string& path);
    void bookmarkMenu(const std::string& path);
    // The filter across every root (each is listed on first use): the matching files' paths.
    void search(Node& node, const std::string& needle, std::vector<const Node*>& found) const;
    static Node makeRoot(const std::string& path);

    std::vector<Node>        m_roots;
    Node                     m_editorFolder;
    std::string              m_selected;
    char                     m_filter[96];
    std::vector<std::string> m_bookmarks;
    std::vector<std::string> m_recent;
};

} // namespace bf2editor

#endif // BF2EDITOR_APP_RESOURCEBROWSER_H
