// Code/Tools/BF2Editor/App/LooseContent.cpp - see LooseContent.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/LooseContent.h"

#include "App/StagingFolder.h"
#include "Framework/EditorLog.h"
#include "Framework/ObjectLibrary.h"

#include "IO/File/FileManager.h"

#include <windows.h>

#include <cstring>
#include <fstream>
#include <list>
#include <sstream>

namespace bf2editor
{

using namespace dice::hfe;

namespace
{

std::string levelFolder;
std::string emptyLayerFolder;

// Second in the list, so writes keep going to the first folder.
void searchSecond(const std::string& folder)
{
    const std::string first = static_cast<const std::list<std::string>*>(io::fileManager->getPathList())->front();
    io::fileManager->removePath(first);
    io::fileManager->addPath(folder);
    io::fileManager->addPath(first);
}

// Whether an archive the script mounts has its unpacked folder in `folder`.
bool mountsUnpackedFolder(const std::string& script, const std::string& folder)
{
    std::string text, error;
    if (!ObjectLibrary::readTextFile(script, text, error))
        return false;
    std::istringstream lines(text);
    std::string line, command, archive, point;
    while (std::getline(lines, line))
    {
        std::istringstream words(line);
        if (!(words >> command >> archive >> point) || _stricmp(command.c_str(), "fileManager.mountArchive") != 0)
            continue;
        const DWORD attributes = GetFileAttributesA((folder + point).c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY))
            return true;
    }
    return false;
}

} // namespace

void installLooseContent(const std::string& modDirectory)
{
    io::editorLooseRoot = modDirectory + "/";
}

void searchLevelFolder(const std::string& levelPath)
{
    const std::string init = io::fileManager->fileExistsEx(levelPath + "Init.con", true);
    const std::string folder = init.substr(0, init.find_last_of("/\\") + 1);
    if (folder.empty() || (!mountsUnpackedFolder(folder + "ServerArchives.con", folder)
                           && !mountsUnpackedFolder(folder + "ClientArchives.con", folder)))
        return;
    searchSecond(folder);
    levelFolder = folder;
    logLine(LogLevel::Info, "level: its own unpacked content is read from %s", folder.c_str());
}

bool searchEmptyLayer(const std::string& levelPath, const std::string& gameMode, std::string& error)
{
    std::string root;
    if (!makeStagingFolder("layer", root, error))
        return false;
    const std::string file = root + "/" + levelPath + "GameModes/" + gameMode + "/16/GamePlayObjects.con";
    for (size_t at = file.find('/', root.size() + 1); at != std::string::npos; at = file.find('/', at + 1))
        CreateDirectoryA(file.substr(0, at).c_str(), 0);
    std::ofstream out(file.c_str(), std::ios::out | std::ios::binary);
    out << "rem *** No gameplay layer ***\r\n";
    out.close();
    if (!out)
    {
        error = "could not write " + file;
        return false;
    }
    emptyLayerFolder = root + "/";
    searchSecond(emptyLayerFolder);
    return true;
}

bool onEmptyLayer()
{
    return !emptyLayerFolder.empty();
}

void forgetLevelFolder()
{
    if (!emptyLayerFolder.empty())
        io::fileManager->removePath(emptyLayerFolder);
    emptyLayerFolder.clear();
    if (!levelFolder.empty())
        io::fileManager->removePath(levelFolder);
    levelFolder.clear();
}

std::string looseWritePath(const std::string& path)
{
    const std::string loose = io::fileManager->fileExistsEx(path, true);
    if (!levelFolder.empty() && _strnicmp(loose.c_str(), levelFolder.c_str(), levelFolder.size()) == 0)
        return loose;
    std::string write;
    io::fileManager->getWritePath(path, write);
    return write;
}

} // namespace bf2editor
