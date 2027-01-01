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
    struct Script
    {
        std::string              path;
        std::vector<std::string> files;     // the files it ran or included, and those it asked for and did not find
        std::vector<Made>        made;
        std::set<std::string>    words;     // lower case
    };

    void clear();
    // Starts a script anew: what was known of it is gone. Everything told after it belongs to it.
    void beginScript(const std::string& path);
    void addFile(const std::string& path);
    void addMade(Kind kind, const std::string& type, const std::string& name);
    void addWord(const std::string& word);
    void removeScript(const std::string& path);

    // In the order of the full load, by path without regard to case.
    typedef std::map<std::string, Script> Scripts;      // by lower-case path
    const Scripts& scripts() const { return m_scripts; }
    // The scripts that make or change the name; empty for a name nothing makes.
    std::vector<std::string> scriptsOf(const std::string& name) const;
    // All scripts needed for these names, in the order of the full load. Names nothing makes go to `unknown`.
    std::vector<std::string> needed(const std::vector<std::string>& names, std::vector<std::string>* unknown) const;
    // The same for one script and everything it names.
    std::vector<std::string> neededByScript(const std::string& path) const;

    std::string serialize() const;
    // False, and nothing kept, for a text that is not complete and unchanged.
    bool parse(const std::string& text, std::string& error);

private:
    void indexNames() const;
    std::vector<std::string> close(std::set<std::string> scripts) const;

    Scripts     m_scripts;
    std::string m_current;
    mutable std::map<std::string, std::vector<std::string>> m_byName;       // lower-case name: lower-case paths
    mutable bool m_named = false;
};

} // namespace bf2editor

#endif // BF2EDITOR_FRAMEWORK_OBJECTINDEX_H
