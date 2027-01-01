// Code/Tools/BF2Editor/App/OtherEditors.cpp - see OtherEditors.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/OtherEditors.h"

#include "Framework/SavePlan.h"

#include <windows.h>
#include <tlhelp32.h>

#include <cctype>
#include <vector>

namespace bf2editor
{

namespace
{

std::string mutexName(DWORD process, const std::string& levelFolder)
{
    std::string name = "Local\\OpenPR.Editor." + std::to_string(process);
    if (levelFolder.empty())
        return name;
    // A name has no backslash and at most MAX_PATH characters: the folder's hash (FNV-1a).
    unsigned long long hash = 14695981039346656037ull;
    for (const char c : fullSavePath(levelFolder))
        hash = (hash ^ static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(c)))) * 1099511628211ull;
    return name + "." + std::to_string(hash);
}

} // namespace

void announceEditor(const std::string& levelFolder)
{
    CreateMutexA(0, FALSE, mutexName(GetCurrentProcessId(), levelFolder).c_str());     // held until the process ends
}

bool otherEditorRuns(const std::string& levelFolder)
{
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return false;
    std::vector<DWORD> processes;
    DWORD parent = 0;
    PROCESSENTRY32 entry = { sizeof(entry) };
    for (BOOL more = Process32First(snapshot, &entry); more; more = Process32Next(snapshot, &entry))
    {
        if (entry.th32ProcessID == GetCurrentProcessId())
            parent = entry.th32ParentProcessID;
        else
            processes.push_back(entry.th32ProcessID);
    }
    CloseHandle(snapshot);
    bool found = false;
    for (size_t i = 0; i < processes.size() && !found; ++i)
    {
        const HANDLE mutex = processes[i] == parent ? 0 : OpenMutexA(SYNCHRONIZE, FALSE, mutexName(processes[i], levelFolder).c_str());
        found = mutex != 0;
        if (mutex)
            CloseHandle(mutex);
    }
    return found;
}

} // namespace bf2editor
