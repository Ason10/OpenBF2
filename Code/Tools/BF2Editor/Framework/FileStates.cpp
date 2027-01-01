// Code/Tools/BF2Editor/Framework/FileStates.cpp - see FileStates.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "Framework/FileStates.h"

#include <windows.h>

#include <algorithm>
#include <cctype>

namespace bf2editor
{

namespace
{

// Opens a file or folder for its state only, so a file in use is no obstacle.
HANDLE openForState(const std::string& path)
{
    return CreateFileA(path.c_str(), FILE_READ_ATTRIBUTES | FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       0, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, 0);
}

bool endsWith(const std::string& text, const std::string& ending)
{
    return text.size() >= ending.size() && text.compare(text.size() - ending.size(), ending.size(), ending) == 0;
}

} // namespace

std::string stateKey(const std::string& path)
{
    std::string key = path;
    std::transform(key.begin(), key.end(), key.begin(),
                   [](unsigned char c) { return c == '\\' ? '/' : static_cast<char>(std::tolower(c)); });
    for (size_t up = key.find("/../"); up != std::string::npos && up > 0; up = key.find("/../"))
    {
        const size_t parent = key.rfind('/', up - 1);
        const size_t from = parent == std::string::npos ? 0 : parent + 1;
        key.erase(from, up + 4 - from);
    }
    return key;
}

void listFileStates(const std::string& folder, const std::string& prefix, const std::vector<std::string>& endings, bool recursive,
                    FileStates& states)
{
    const HANDLE handle = openForState(folder);
    if (handle == INVALID_HANDLE_VALUE)
        return;
    std::vector<std::string> folders;
    std::vector<unsigned long long> buffer(8192);           // aligned for the entries
    while (GetFileInformationByHandleEx(handle, FileIdBothDirectoryInfo, buffer.data(), static_cast<DWORD>(buffer.size() * 8)))
    {
        const char* at = reinterpret_cast<const char*>(buffer.data());
        for (;;)
        {
            const FILE_ID_BOTH_DIR_INFO& entry = *reinterpret_cast<const FILE_ID_BOTH_DIR_INFO*>(at);
            char name[MAX_PATH * 2];
            const int length = WideCharToMultiByte(CP_ACP, 0, entry.FileName, entry.FileNameLength / 2, name, sizeof(name), 0, 0);
            const std::string file(name, length > 0 ? length : 0);
            if (entry.FileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            {
                if (recursive && file != "." && file != "..")
                    folders.push_back(file);
            }
            else
            {
                const std::string key = stateKey(prefix + file);
                const FileState state = { entry.EndOfFile.QuadPart, entry.LastWriteTime.QuadPart, entry.ChangeTime.QuadPart };
                for (size_t e = 0; e < endings.size(); ++e)
                    if (endsWith(key, endings[e]))
                        states[key] = state;
            }
            if (entry.NextEntryOffset == 0)
                break;
            at += entry.NextEntryOffset;
        }
    }
    CloseHandle(handle);
    for (size_t i = 0; i < folders.size(); ++i)
        listFileStates(folder + "/" + folders[i], prefix + folders[i] + "/", endings, true, states);
}

void addFileState(const std::string& path, const std::string& name, FileStates& states)
{
    const HANDLE handle = openForState(path);
    if (handle == INVALID_HANDLE_VALUE)
        return;
    FILE_BASIC_INFO times;
    LARGE_INTEGER size;
    if (GetFileInformationByHandleEx(handle, FileBasicInfo, &times, sizeof(times)) && GetFileSizeEx(handle, &size)
        && !(times.FileAttributes & FILE_ATTRIBUTE_DIRECTORY))
    {
        const FileState state = { size.QuadPart, times.LastWriteTime.QuadPart, times.ChangeTime.QuadPart };
        states[stateKey(name)] = state;
    }
    CloseHandle(handle);
}

} // namespace bf2editor
