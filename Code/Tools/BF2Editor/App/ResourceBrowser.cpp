// Code/Tools/BF2Editor/App/ResourceBrowser.cpp - see ResourceBrowser.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/ResourceBrowser.h"

#include "App/ClassicList.h"
#include "Framework/EditorConsole.h"
#include "Framework/EditorLog.h"
#include "Framework/EditorSettings.h"

#include "IO/File/FileManager.h"

#include "imgui.h"

#include <algorithm>
#include <cstring>
#include <list>

namespace bf2editor
{

namespace
{

// The archive mount points ServerArchives.con / ClientArchives.con create (mods/bf2).
const char* const kArchiveRoots[] = { "Objects", "Common", "Menu", "Fonts", "Shaders" };

// The ones the original's tree shows, in its order.
const char* const kModRoots[] = { "Common", "Objects" };

const size_t kRecentLimit = 8;

std::vector<std::string> splitPaths(const std::string& text)
{
    std::vector<std::string> paths;
    size_t start = 0;
    while (start <= text.size())
    {
        size_t end = text.find(';', start);
        if (end == std::string::npos)
            end = text.size();
        if (end > start)
            paths.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return paths;
}

std::string joinPaths(const std::vector<std::string>& paths)
{
    std::string text;
    for (size_t i = 0; i < paths.size(); ++i)
        text += (i ? ";" : "") + paths[i];
    return text;
}

std::string fileName(const std::string& path)
{
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

bool containsIgnoreCase(const std::string& text, const char* needle)
{
    if (!needle || !*needle)
        return true;
    std::string a(text), b(needle);
    std::transform(a.begin(), a.end(), a.begin(), ::tolower);
    std::transform(b.begin(), b.end(), b.begin(), ::tolower);
    return a.find(b) != std::string::npos;
}

} // namespace

ResourceBrowser::ResourceBrowser()
    : m_editorFolder(makeRoot("bf2editor"))
{
    m_filter[0] = 0;
    for (size_t i = 0; i < sizeof(kArchiveRoots) / sizeof(kArchiveRoots[0]); ++i)
        m_roots.push_back(makeRoot(kArchiveRoots[i]));
}

ResourceBrowser::Node ResourceBrowser::makeRoot(const std::string& path)
{
    Node node;
    node.path = path;
    node.name = path;
    node.isDirectory = true;
    node.size = 0;
    node.listed = false;
    node.templates = false;
    return node;
}

void ResourceBrowser::loadSettings(const EditorSettings& settings)
{
    m_bookmarks = splitPaths(settings.get("resources.bookmarks", std::string()));
    m_recent = splitPaths(settings.get("resources.recent", std::string()));
    if (m_recent.size() > kRecentLimit)
        m_recent.resize(kRecentLimit);
}

void ResourceBrowser::saveSettings(EditorSettings& settings) const
{
    settings.set("resources.bookmarks", joinPaths(m_bookmarks));
    settings.set("resources.recent", joinPaths(m_recent));
}

bool ResourceBrowser::revealsBelow(const Node& folder) const
{
    return _strnicmp(m_reveal.c_str(), (folder.path + "/").c_str(), folder.path.size() + 1) == 0;
}

bool ResourceBrowser::goToBookmark(size_t index)
{
    if (index >= m_bookmarks.size())
        return false;
    m_reveal = m_selected = m_bookmarks[index];
    return true;
}

void ResourceBrowser::noteUsed(const std::string& path)
{
    for (size_t i = 0; i < m_recent.size(); ++i)
    {
        if (_stricmp(m_recent[i].c_str(), path.c_str()) == 0)
        {
            m_recent.erase(m_recent.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    }
    m_recent.insert(m_recent.begin(), path);
    if (m_recent.size() > kRecentLimit)
        m_recent.resize(kRecentLimit);
}

void ResourceBrowser::addRoot(const std::string& path)
{
    for (size_t i = 0; i < m_roots.size(); ++i)
    {
        if (_stricmp(m_roots[i].path.c_str(), path.c_str()) == 0)
            return;
    }
    m_roots.push_back(makeRoot(path));
}

// A zip archive's findFiles (IO/File/ZipArchive.cpp) returns files only - it has no directory
// entries, and its non-recursive mode lists just the files directly in the folder - so a root is
// listed once, recursively (as GameLogic::loadAllConFiles("Objects/") sweeps it), and the folder tree
// is built from the relative names. Loose folders come back the same way.
void ResourceBrowser::list(Node& node)
{
    node.listed = true;
    node.children.clear();
    if (!dice::hfe::io::fileManager)
        return;
    std::list<dice::hfe::io::FileInfo> files;
    dice::hfe::io::fileManager->findFiles(node.path + "/", true, files);

    // Build through ordered maps (the tree can hold tens of thousands of files), then flatten.
    BuildNode root;
    for (std::list<dice::hfe::io::FileInfo>::const_iterator it = files.begin(); it != files.end(); ++it)
    {
        if (it->isDirectory || it->name.empty())
            continue;
        BuildNode* parent = &root;
        std::string rest = it->name;
        size_t slash;
        while ((slash = rest.find_first_of("/\\")) != std::string::npos)
        {
            if (slash > 0)
                parent = &parent->dirs[rest.substr(0, slash)];
            rest = rest.substr(slash + 1);
        }
        if (!rest.empty())
            parent->files[rest] = it->size;
    }
    flatten(root, node);
}

void ResourceBrowser::flatten(const BuildNode& from, Node& to)
{
    to.children.clear();
    to.children.reserve(from.dirs.size() + from.files.size());
    to.templates = false;
    for (std::map<std::string, BuildNode, NoCase>::const_iterator d = from.dirs.begin(); d != from.dirs.end(); ++d)
    {
        Node child;
        child.name = d->first;
        child.path = to.path + "/" + d->first;
        child.isDirectory = true;
        child.size = 0;
        child.listed = true;                        // filled by the same sweep
        to.children.push_back(child);
        flatten(d->second, to.children.back());
        to.templates = to.templates || to.children.back().templates;
    }
    for (std::map<std::string, unsigned int, NoCase>::const_iterator f = from.files.begin(); f != from.files.end(); ++f)
    {
        Node child;
        child.name = f->first;
        child.path = to.path + "/" + f->first;
        child.isDirectory = false;
        child.size = f->second;
        child.listed = true;
        child.templates = child.name.size() > 4 && _stricmp(child.name.c_str() + child.name.size() - 4, ".con") == 0;
        to.templates = to.templates || child.templates;
        to.children.push_back(child);
    }
}

void ResourceBrowser::drawNode(Node& node)
{
    if (node.isDirectory)
    {
        const bool open = ImGui::TreeNodeEx(node.path.c_str(), ImGuiTreeNodeFlags_SpanAvailWidth
                                            | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick, "%s",
                                            node.name.c_str());
        if (!open)
            return;
        if (!node.listed)
            list(node);
        if (node.children.empty())
            ImGui::TextDisabled("(empty)");
        for (size_t i = 0; i < node.children.size(); ++i)
            drawNode(node.children[i]);
        ImGui::TreePop();
        return;
    }
    drawFile(node.path, node.name, node.size);
}

void ResourceBrowser::listNode(ClassicList& list, Node& node)
{
    if (node.isDirectory)
    {
        if (revealsBelow(node))
            list.openNext();
        const bool open = list.branch(node.name.c_str(), node.name, RetailIcons::Small::Folder);
        if (list.visible())
            folderMenu(node);
        if (!open)
            return;
        if (!node.listed)
            this->list(node);
        for (size_t i = 0; i < node.children.size(); ++i)
            if (node.children[i].templates)
                listNode(list, node.children[i]);
        list.close();
        return;
    }
    const std::string name = node.name.substr(0, node.name.size() - 4);     // without ".con"
    if (list.leaf(node.name.c_str(), name, RetailIcons::Small::Documents, m_selected == node.path))
        m_selected = node.path;
    if (_stricmp(m_reveal.c_str(), node.path.c_str()) == 0)
    {
        list.scrollHere();
        m_selected = node.path;
        m_reveal.clear();
    }
    if (list.visible())
    {
        ImGui::PushID(node.path.c_str());
        dragTemplate(node.path);
        bookmarkMenu(node.path);
        ImGui::PopID();
    }
}

void ResourceBrowser::templatesOf(Node& node, std::vector<const Node*>& found)
{
    if (!node.listed)
        list(node);
    for (size_t i = 0; i < node.children.size(); ++i)
        if (node.children[i].isDirectory)
            templatesOf(node.children[i], found);
        else if (node.children[i].templates)
            found.push_back(&node.children[i]);
}

std::vector<std::string> ResourceBrowser::roadObjects()
{
    std::vector<std::string> names;
    for (Node& root : m_roots)
    {
        if (_stricmp(root.path.c_str(), "Objects") != 0)
            continue;
        if (!root.listed)
            list(root);
        std::vector<const Node*> found;
        for (Node& folder : root.children)
            if (folder.isDirectory && _stricmp(folder.name.c_str(), "roads") == 0)
                templatesOf(folder, found);
        for (const Node* file : found)
        {
            const std::string name = templateOf(file->path);
            const std::string own = "/" + name + "/" + file->name;
            if (!name.empty() && file->path.size() > own.size()
                && _stricmp(file->path.c_str() + file->path.size() - own.size(), own.c_str()) == 0)
                names.push_back(name);
        }
    }
    return names;
}

void ResourceBrowser::folderMenu(Node& node)
{
    ImGui::PushID(node.path.c_str());
    if (ImGui::BeginPopupContextItem("templates"))
    {
        if (ImGui::BeginMenu(node.name.c_str()))
        {
            std::vector<const Node*> found;
            templatesOf(node, found);
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(found.size()));
            while (clipper.Step())
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                {
                    const Node& file = *found[static_cast<size_t>(i)];
                    ImGui::PushID(i);
                    if (ImGui::MenuItem(file.name.substr(0, file.name.size() - 4).c_str()))
                        m_reveal = m_selected = file.path;
                    ImGui::PopID();
                }
            ImGui::EndMenu();
        }
        ImGui::EndPopup();
    }
    ImGui::PopID();
}

void ResourceBrowser::listMod(ClassicList& list)
{
    for (size_t k = 0; k < sizeof(kModRoots) / sizeof(kModRoots[0]); ++k)
        for (size_t i = 0; i < m_roots.size(); ++i)
            if (m_roots[i].path == kModRoots[k])
                listNode(list, m_roots[i]);
}

void ResourceBrowser::listEditorFolder(ClassicList& list)
{
    listNode(list, m_editorFolder);
}

bool ResourceBrowser::dragTemplate(const std::string& path)
{
    const std::string templateName = templateOf(path);
    if (templateName.empty() || !ImGui::BeginDragDropSource())
        return false;
    ImGui::SetDragDropPayload(templatePayloadType(), path.c_str(), path.size() + 1);
    ImGui::Text("%s", templateName.c_str());
    ImGui::TextDisabled("drop it on the level to place one");
    ImGui::EndDragDropSource();
    return true;
}

void ResourceBrowser::drawFile(const std::string& path, const std::string& label, unsigned int size)
{
    ImGui::PushID(path.c_str());
    const bool isSelected = m_selected == path;
    if (ImGui::Selectable(label.c_str(), isSelected))
        m_selected = path;
    if (!dragTemplate(path) && ImGui::IsItemHovered())
    {
        const char* hint = templateOf(path).empty() ? "\nright-click to bookmark"
                                                : "\ndrag it onto the level to place one; right-click to bookmark";
        if (size)
            ImGui::SetTooltip("%s\n%u bytes%s", path.c_str(), size, hint);
        else
            ImGui::SetTooltip("%s%s", path.c_str(), hint);
    }
    bookmarkMenu(path);
    ImGui::PopID();
}

void ResourceBrowser::bookmarkMenu(const std::string& path)
{
    if (ImGui::BeginPopupContextItem("file"))
    {
        size_t marked = m_bookmarks.size();
        for (size_t i = 0; i < m_bookmarks.size(); ++i)
            if (_stricmp(m_bookmarks[i].c_str(), path.c_str()) == 0)
                marked = i;
        if (marked == m_bookmarks.size())
        {
            if (ImGui::MenuItem("Bookmark"))
                m_bookmarks.push_back(path);
        }
        else if (ImGui::MenuItem("Remove the bookmark"))
        {
            m_bookmarks.erase(m_bookmarks.begin() + static_cast<std::ptrdiff_t>(marked));
        }
        ImGui::EndPopup();
    }
}

void ResourceBrowser::search(Node& node, const std::string& needle, std::vector<const Node*>& found) const
{
    for (size_t i = 0; i < node.children.size() && found.size() < 400; ++i)
    {
        const Node& child = node.children[i];
        if (child.isDirectory)
            search(node.children[i], needle, found);
        else if (containsIgnoreCase(child.name, needle.c_str()))
            found.push_back(&child);
    }
}

std::string ResourceBrowser::templateOf(const std::string& path)
{
    if (path.size() < 13 || _strnicmp(path.c_str(), "Objects/", 8) != 0)
        return std::string();
    const size_t dot = path.rfind('.');
    const size_t slash = path.find_last_of("/\\");
    if (dot == std::string::npos || _stricmp(path.c_str() + dot, ".con") != 0 || slash == std::string::npos
        || dot <= slash + 1)
        return std::string();
    return path.substr(slash + 1, dot - slash - 1);
}

void ResourceBrowser::drawMarked()
{
    if (!m_bookmarks.empty() && ImGui::CollapsingHeader("Bookmarks", ImGuiTreeNodeFlags_DefaultOpen))
    {
        for (size_t i = 0; i < m_bookmarks.size(); ++i)
            drawFile(m_bookmarks[i], fileName(m_bookmarks[i]), 0);
    }
    if (!m_recent.empty() && ImGui::CollapsingHeader("Recently placed", ImGuiTreeNodeFlags_DefaultOpen))
    {
        for (size_t i = 0; i < m_recent.size(); ++i)
            drawFile(m_recent[i], fileName(m_recent[i]), 0);
    }
}

void ResourceBrowser::refresh()
{
    for (size_t i = 0; i < m_roots.size(); ++i)
        m_roots[i].listed = false;
    m_editorFolder.listed = false;
}

void ResourceBrowser::drawControls()
{
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##filter", "find a file by name", m_filter, sizeof(m_filter));
    if (ImGui::Button("Refresh"))
        refresh();
    // The selected template previewed in the level view.
    ImGui::SameLine();
    const std::string selectedTemplate = templateOf(m_selected);
    if (ImGui::Button("Preview") && !selectedTemplate.empty())
    {
        const ConsoleLineResult shown = runConsoleLine("EditorPreview.show " + selectedTemplate);
        if (!shown.failed)
            runConsoleLine("EditorPreview.frame");
        logLine(shown.failed ? LogLevel::Warning : LogLevel::Info, "preview: %s", shown.output.c_str());
    }
    ImGui::SetItemTooltip("Show the selected template beside the level and look at it (EditorPreview).");
    ImGui::SameLine();
    ImGui::TextDisabled("%s", m_selected.empty() ? "(nothing selected)" : m_selected.c_str());
}

void ResourceBrowser::drawFound()
{
    // Every root, listed on first use, flattened to the files whose names match.
    std::vector<const Node*> found;
    for (size_t i = 0; i < m_roots.size() && found.size() < 400; ++i)
    {
        if (!m_roots[i].listed)
            list(m_roots[i]);
        search(m_roots[i], m_filter, found);
    }
    ImGui::TextDisabled(found.size() >= 400 ? "the first 400 matches" : "%u matches",
                        static_cast<unsigned>(found.size()));
    for (size_t i = 0; i < found.size(); ++i)
        drawFile(found[i]->path, found[i]->path, found[i]->size);
}

void ResourceBrowser::drawTools()
{
    ImGui::BeginChild("tools", ImVec2(460.0f, 320.0f));
    drawControls();
    ImGui::Separator();
    ImGui::BeginChild("files");
    if (m_filter[0])
        drawFound();
    else
        drawMarked();
    ImGui::EndChild();
    ImGui::EndChild();
}

void ResourceBrowser::draw(bool* open)
{
    if (!ImGui::Begin("Resources", open))
    {
        ImGui::End();
        return;
    }
    drawControls();
    ImGui::Separator();
    ImGui::BeginChild("tree");
    if (m_filter[0])
        drawFound();
    else
    {
        drawMarked();
        for (size_t i = 0; i < m_roots.size(); ++i)
        {
            if (i == 0)
                ImGui::SetNextItemOpen(true, ImGuiCond_FirstUseEver);      // Objects opens on first use
            drawNode(m_roots[i]);
        }
    }
    ImGui::EndChild();
    ImGui::End();
}

} // namespace bf2editor
