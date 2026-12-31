// Which search paths the editor's file manager reads before the archives. Both folders end in a slash; an empty one
// holds no path. FileManager::addPath puts the newest path in front, so a staging path is read before the mod's.
// [CHOSEN, not recovered] Editor image only; the game reads the archives first.
#ifndef BF2_IO_FILE_EDITORREADORDER_H
#define BF2_IO_FILE_EDITORREADORDER_H

#include <cstring>
#include <string>

namespace dice {
namespace hfe {
namespace io {

inline bool isInsideFolder(const std::string& path, const std::string& folder)
{
    return !folder.empty() && _strnicmp(path.c_str(), folder.c_str(), folder.size()) == 0;
}

inline bool readsBeforeArchives(const std::string& searchPath, const std::string& stagingRoot, const std::string& looseRoot)
{
    return isInsideFolder(searchPath, stagingRoot) || isInsideFolder(searchPath, looseRoot);
}

} // namespace io
} // namespace hfe
} // namespace dice

#endif // BF2_IO_FILE_EDITORREADORDER_H
