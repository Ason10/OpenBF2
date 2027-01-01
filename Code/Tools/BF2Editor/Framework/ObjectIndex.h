// Code/Tools/BF2Editor/Framework/ObjectIndex.h

// Which script of the mod makes, changes and names which object. Filled while the scripts run (App/ModObjects), so it holds
// what the console made of them: conditions decided, arguments put in. From it follows what one object needs: the script that
// makes it, every script that changes it, and the same again for each name those scripts use. The scripts are then run in the
// order of the full load. A name is any argument that equals the name of something made, whatever the command: a few scripts
// too many do no harm, one too few would leave an object incomplete.
//
// The text form is one value per line behind a letter, closed by a count and a checksum, so a damaged file is refused as a
// whole. Engine-free. Editor-only code (D3).
#ifndef BF2EDITOR_FRAMEWORK_OBJECTINDEX_H
#define BF2EDITOR_FRAMEWORK_OBJECTINDEX_H

#include "Framework/EditorConfig.h"
#include "Framework/FileStates.h"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace bf2editor
{

class ObjectIndex
{
public:
    enum Kind
    {
        ObjectTemplate,
        Geometry,
        Collision,
        NetworkInfo,
        Changed                     // made by another script, selected by this one
    };
    struct Made
    {
        Kind        kind;
        std::string type;           // the class of an object or geometry; "" for the others
        std::string name;
    };
    // What a script does to the object or the mesh that is active: commands that come before it selects one of its own act on
    // the one an earlier script left active.
    struct Cursor
    {
        bool        changesEarlier = false;
        bool        selects = false;
        std::string left;           // active after it, when it selects any
    };
    struct Script
    {
        std::string              path;
        std::vector<std::string> files;     // the files it ran or included, and those it asked for and did not find
        std::vector<Made>        made;
        std::set<std::string>    words;     // lower case
        Cursor                   cursors[2];    // ObjectTemplate and Geometry
    };

    void clear();
    // Starts a script anew: what was known of it is gone. Everything told after it belongs to it.
    void beginScript(const std::string& path);
    void addFile(const std::string& path);
    void addMade(Kind kind, const std::string& type, const std::string& name);
    void addWord(const std::string& word);
    void setCursor(Kind kind, const Cursor& cursor);
    void removeScript(const std::string& path);
    // Takes over what another list knows of a script.
    void putScript(const Script& script);

    // The state of every file the list was made from: the loose scripts and the mod's archives.
    const FileStates& files() const { return m_files; }
    void setFiles(const FileStates& files) { m_files = files; }
    // The scripts to run again because a file they read is changed, new or gone, and the new ones. `everything` when an archive
    // is another: it may hold any script.
    std::vector<std::string> outdated(const FileStates& now, bool& everything) const;
    // The scripts whose run may depend on whether these names are made, or where.
    std::set<std::string> scriptsNaming(const std::set<std::string>& names) const;

    // In the order of the full load, by path without regard to case.
    typedef std::map<std::string, Script> Scripts;      // by lower-case path
    const Scripts& scripts() const { return m_scripts; }
    // Whether a script makes something of that name, or one of that kind.
    bool makes(const std::string& name) const;
    bool makes(Kind kind, const std::string& name) const;
    // The scripts that make or change the name; empty for a name nothing makes.
    std::vector<std::string> scriptsOf(const std::string& name) const;
    // All scripts needed for these names, in the order of the full load. Names nothing makes go to `unknown`.
    std::vector<std::string> needed(const std::vector<std::string>& names, std::vector<std::string>* unknown) const;
    // The same for these scripts and everything they name.
    std::vector<std::string> neededByScripts(const std::set<std::string>& paths) const;

    std::string serialize() const;
    // False, and nothing kept, for a text that is not complete and unchanged.
    bool parse(const std::string& text, std::string& error);

private:
    void indexNames() const;
    std::vector<std::string> close(std::set<std::string> scripts) const;

    Scripts     m_scripts;
    FileStates  m_files;
    std::string m_current;
    mutable std::map<std::string, std::vector<std::string>> m_byName;       // lower-case name: lower-case paths
    mutable std::map<std::string, std::vector<std::string>> m_earlier;      // lower-case path: what it changes of earlier scripts
    mutable bool m_named = false;
};

} // namespace bf2editor

#endif // BF2EDITOR_FRAMEWORK_OBJECTINDEX_H
