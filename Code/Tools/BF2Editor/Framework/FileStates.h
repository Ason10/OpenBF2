// Code/Tools/BF2Editor/Framework/FileStates.h

// What the disk tells of a file without reading it: size, write time and change time. The change time is the file system's own
// and moves with every edit, also with one that keeps the size and puts the write time back. Engine-free. Editor-only code (D3).
#ifndef BF2EDITOR_FRAMEWORK_FILESTATES_H
#define BF2EDITOR_FRAMEWORK_FILESTATES_H

#include "Framework/EditorConfig.h"

#include <map>
#include <string>
#include <vector>

namespace bf2editor
{

struct FileState
{
    long long size, written, changed;
    bool operator==(const FileState& other) const
    {
        return size == other.size && written == other.written && changed == other.changed;
    }
};

typedef std::map<std::string, FileState> FileStates;        // by stateKey(); a file that does not exist is not in it

// The path in lower case with / and without "..", so each file has one name.
std::string stateKey(const std::string& path);
// Adds the files with one of these endings (".con") under the folder, named `prefix` + the path inside it.
void listFileStates(const std::string& folder, const std::string& prefix, const std::vector<std::string>& endings, bool recursive,
                    FileStates& states);
// Adds one file as `name`, if it exists.
void addFileState(const std::string& path, const std::string& name, FileStates& states);

} // namespace bf2editor

#endif // BF2EDITOR_FRAMEWORK_FILESTATES_H
