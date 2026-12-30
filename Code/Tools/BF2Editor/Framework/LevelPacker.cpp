// Code/Tools/BF2Editor/Framework/LevelPacker.cpp - see LevelPacker.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "Framework/LevelPacker.h"

#include "Framework/ZipWriter.h"

#include "unzip.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <regex>
#include <set>
#include <sstream>

namespace bf2editor
{

namespace
{

std::string lowered(const std::string& text)
{
    std::string out(text);
    for (size_t i = 0; i < out.size(); ++i)
        out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(out[i])));
    return out;
}

std::string forwardSlashes(const std::string& path)
{
    std::string out(path);
    std::replace(out.begin(), out.end(), '\\', '/');
    return out;
}

// No trailing separator, one kind of slash, lower case: for comparing two folders.
std::string folderKey(const std::string& path)
{
    std::string key = lowered(forwardSlashes(path));
    while (!key.empty() && key[key.size() - 1] == '/')
        key.erase(key.size() - 1);
    return key;
}

struct FoundFile
{
    std::string relative;       // '/' separators, as on disk
    FILETIME    written;
    unsigned long long size;
};

void listFiles(const std::string& root, const std::string& relative, std::vector<FoundFile>& out)
{
    WIN32_FIND_DATAA found;
    const std::string pattern = root + "/" + (relative.empty() ? std::string() : relative + "/") + "*";
    HANDLE h = FindFirstFileA(pattern.c_str(), &found);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do
    {
        const std::string name = found.cFileName;
        if (name == "." || name == "..")
            continue;
        const std::string path = relative.empty() ? name : relative + "/" + name;
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            listFiles(root, path, out);
        else
        {
            FoundFile f;
            f.relative = path;
            f.written = found.ftLastWriteTime;
            f.size = (static_cast<unsigned long long>(found.nFileSizeHigh) << 32) | found.nFileSizeLow;
            out.push_back(f);
        }
    } while (FindNextFileA(h, &found));
    FindClose(h);
}

bool byPath(const FoundFile& a, const FoundFile& b)
{
    return lowered(a.relative) < lowered(b.relative);
}

bool readWhole(const std::string& path, std::vector<unsigned char>& data)
{
    data.clear();
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    unsigned char buffer[65536];
    size_t n = 0;
    while ((n = std::fread(buffer, 1, sizeof(buffer), f)) > 0)
        data.insert(data.end(), buffer, buffer + n);
    const bool ok = !std::ferror(f);
    std::fclose(f);
    return ok;
}

void dosTimeOf(const FILETIME& written, unsigned& dosTime, unsigned& dosDate)
{
    FILETIME local;
    WORD date = 0, time = 0;
    if (FileTimeToLocalFileTime(&written, &local) && FileTimeToDosDateTime(&local, &date, &time))
    {
        dosTime = time;
        dosDate = date;
    }
    else
        dosTime = dosDate = 0;
}

bool makeFolders(const std::string& path)
{
    // Every folder along the path, from the root down.
    std::string walked;
    const std::string p = forwardSlashes(path);
    for (size_t i = 0; i <= p.size(); ++i)
    {
        if (i == p.size() || p[i] == '/')
        {
            if (!walked.empty() && walked[walked.size() - 1] != ':')
                CreateDirectoryA(walked.c_str(), 0);
        }
        if (i < p.size())
            walked += p[i];
    }
    const DWORD attributes = GetFileAttributesA(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
}

bool packInto(const std::string& source, const std::vector<const FoundFile*>& files, const std::string& target,
              unsigned long long& bytes, std::string& error)
{
    ZipWriter zip;
    if (!zip.open(target, error))
        return false;
    std::vector<unsigned char> data;
    for (size_t i = 0; i < files.size(); ++i)
    {
        const FoundFile& f = *files[i];
        if (!readWhole(source + "/" + f.relative, data))
        {
            std::string ignored;
            zip.close(ignored);
            DeleteFileA(target.c_str());
            error = "cannot read " + f.relative;
            return false;
        }
        unsigned dosTime = 0, dosDate = 0;
        dosTimeOf(f.written, dosTime, dosDate);
        if (!zip.add(f.relative, data.empty() ? 0 : &data[0], data.size(), dosTime, dosDate, error))
        {
            std::string ignored;
            zip.close(ignored);
            DeleteFileA(target.c_str());
            return false;
        }
    }
    if (!zip.close(error))
    {
        DeleteFileA(target.c_str());
        return false;
    }
    bytes = zip.bytesWritten();
    return true;
}

// The files at the level's root the game reads loose, in lower case: the archives the two scripts mount from the level's
// folder, and the scripts.
std::set<std::string> ownArchives(const std::string& source)
{
    static const char* const kScripts[] = { "clientarchives.con", "serverarchives.con" };
    std::set<std::string> names;
    for (size_t s = 0; s < sizeof(kScripts) / sizeof(kScripts[0]); ++s)
    {
        std::vector<unsigned char> data;
        if (!readWhole(source + "/" + kScripts[s], data))
            continue;
        names.insert(kScripts[s]);
        std::istringstream lines(lowered(forwardSlashes(std::string(data.begin(), data.end()))));
        std::string line, command, archive;
        while (std::getline(lines, line))
        {
            std::istringstream words(line);
            if (words >> command >> archive && command == "filemanager.mountarchive")
            {
                archive.erase(std::remove(archive.begin(), archive.end(), '"'), archive.end());
                names.insert(archive.substr(archive.rfind('/') + 1));
            }
        }
    }
    return names;
}

bool copyLoose(const std::string& source, const std::string& destination, const std::vector<const FoundFile*>& files,
               int& copied, std::string& error)
{
    for (size_t i = 0; i < files.size(); ++i)
    {
        const std::string to = destination + "/" + files[i]->relative;
        makeFolders(to.substr(0, to.rfind('/')));
        if (!CopyFileA((source + "/" + files[i]->relative).c_str(), to.c_str(), FALSE))
        {
            error = "cannot copy " + files[i]->relative;
            return false;
        }
        ++copied;
    }
    return true;
}

} // namespace

LevelPackRules::LevelPackRules()
{
    // Project Reality's own (readme/assets/builds/archive_filters.ini), for a mod without the file.
    clientInclude = "^(.+\\.(cfg|dat|dds|mesh|tai)|((terraindata|undergrowth).*\\.raw))$";
    serverInclude = "^(.+\\.(ahm|ai|clb|con|inc|emi|mat|qtr|json)|(heightmap(primary|secondary)(_D1|_L1|_L1D1|_L1U1|_R1|_R1D1|"
                    "_R1U1|_U1)?\\.raw|overgrowth\\\\overgrowth(shadowmap)?\\.raw|simpleshadowmap(io)?\\.raw))$";
    clientExclude = "^(((((.*(\\.svn|\\\\assets\\\\|\\\\editor\\\\))|(assets\\\\|editor\\\\|bf2_tpaint\\\\)|(.* +.*))|common|menu|"
                    "objects).+)|(lightmaps\\\\objects\\\\(?!((lightmapatlas[0-9]+.*\\.dds)|(lightmapatlas\\.tai))).*))$";
    serverExclude = "^(((.*(\\.svn|\\\\assets\\\\|\\\\editor\\\\))|(assets\\\\|editor\\\\)|(.* +.*))|common|menu|objects).+$";
}

bool LevelPackRules::read(const std::string& text, std::string& error)
{
    std::istringstream lines(text);
    std::string line, section;
    while (std::getline(lines, line))
    {
        if (!line.empty() && line[line.size() - 1] == '\r')
            line.erase(line.size() - 1);
        if (line.empty() || line[0] == ';')
            continue;
        if (line[0] == '[')
        {
            section = lowered(line.substr(1, line.find(']') - 1));
            continue;
        }
        const size_t equals = line.find('=');
        const std::string key = lowered(line.substr(0, equals));
        std::string* rule = 0;
        if (key == "levelsclient")
            rule = section == "include" ? &clientInclude : section == "exclude" ? &clientExclude : 0;
        else if (key == "levelsserver")
            rule = section == "include" ? &serverInclude : section == "exclude" ? &serverExclude : 0;
        if (rule && equals != std::string::npos)
            *rule = line.substr(equals + 1);
    }
    try
    {
        compiled.clear();
        const std::string* const rules[] = { &clientInclude, &clientExclude, &serverInclude, &serverExclude };
        for (size_t i = 0; i < 4; ++i)
            compiled.push_back(std::regex(*rules[i], std::regex::icase | std::regex::ECMAScript));
    }
    catch (const std::regex_error& e)
    {
        error = std::string("a rule in archive_filters.ini is no regular expression: ") + e.what();
        compiled.clear();
        return false;
    }
    return true;
}

LevelArchive levelArchiveFor(const std::string& relativePath, const LevelPackRules& rules)
{
    std::string path = forwardSlashes(relativePath);
    std::replace(path.begin(), path.end(), '/', '\\');
    const std::string low = lowered(path);
    // Info/ is copied loose, beside the archives.
    if (path.empty() || low.compare(0, 5, "info\\") == 0 || rules.compiled.size() != 4)
        return LevelArchive::None;
    if (std::regex_match(path, rules.compiled[0]) && !std::regex_match(path, rules.compiled[1]))
        return LevelArchive::Client;
    if (std::regex_match(path, rules.compiled[2]) && !std::regex_match(path, rules.compiled[3]))
        return LevelArchive::Server;
    return LevelArchive::None;
}

const char* levelArchiveName(LevelArchive archive)
{
    switch (archive)
    {
    case LevelArchive::Client: return "client.zip";
    case LevelArchive::Server: return "server.zip";
    default:                   return "";
    }
}

bool packLevel(const std::string& source, const std::string& destination, LevelPackReport& report, std::string& error)
{
    report = LevelPackReport();
    if (folderKey(source) == folderKey(destination))
    {
        error = "the destination is the level's own folder: the game reads archives before loose files, so the "
                "editor would load the pack instead of the edits - pack into another mod folder";
        return false;
    }
    std::vector<FoundFile> found;
    listFiles(source, std::string(), found);
    std::sort(found.begin(), found.end(), byPath);
    // The mod's own rules when it has them: <mod>/readme/assets/builds/archive_filters.ini, the mod being two folders up.
    LevelPackRules rules;
    std::vector<unsigned char> filters;
    const std::string mod = source.substr(0, source.find_last_of("/\\", source.find_last_of("/\\") - 1));
    const bool modRules = readWhole(mod + "/readme/assets/builds/archive_filters.ini", filters);
    if (!rules.read(modRules ? std::string(filters.begin(), filters.end()) : std::string(), error))
        return false;
    report.modRules = modRules;
    std::vector<const FoundFile*> client, server, info, own;
    const std::set<std::string> ownNames = ownArchives(source);
    for (size_t i = 0; i < found.size(); ++i)
    {
        const bool mounted = ownNames.count(lowered(found[i].relative)) != 0;
        if (mounted)
            own.push_back(&found[i]);
        const LevelArchive archive = levelArchiveFor(found[i].relative, rules);
        if (archive == LevelArchive::Client)
            client.push_back(&found[i]);
        else if (archive == LevelArchive::Server)
            server.push_back(&found[i]);
        else if (lowered(found[i].relative).compare(0, 5, "info/") == 0)
            info.push_back(&found[i]);
        else if (!mounted)
            report.skipped.push_back(found[i].relative);
    }
    if (client.empty() && server.empty())
    {
        error = "no level files in " + source;
        return false;
    }
    if (!makeFolders(destination))
    {
        error = "cannot make the folder " + destination;
        return false;
    }
    const std::string clientTmp = destination + "/client.zip.tmp";
    const std::string serverTmp = destination + "/server.zip.tmp";
    if (!packInto(source, client, clientTmp, report.clientBytes, error))
        return false;
    if (!packInto(source, server, serverTmp, report.serverBytes, error))
    {
        DeleteFileA(clientTmp.c_str());
        return false;
    }
    // Both whole: into place.
    if (!MoveFileExA(clientTmp.c_str(), (destination + "/client.zip").c_str(), MOVEFILE_REPLACE_EXISTING)
        || !MoveFileExA(serverTmp.c_str(), (destination + "/server.zip").c_str(), MOVEFILE_REPLACE_EXISTING))
    {
        DeleteFileA(clientTmp.c_str());
        DeleteFileA(serverTmp.c_str());
        error = "cannot move the archives into " + destination;
        return false;
    }
    report.clientFiles = static_cast<int>(client.size());
    report.serverFiles = static_cast<int>(server.size());
    return copyLoose(source, destination, info, report.infoFiles, error)
        && copyLoose(source, destination, own, report.ownArchives, error);
}

bool compareLevelArchives(const std::string& level, LevelArchiveComparison& comparison, std::string& error)
{
    const LevelArchive archives[] = { LevelArchive::Server, LevelArchive::Client };
    for (size_t i = 0; i < sizeof(archives) / sizeof(archives[0]); ++i)
    {
        const std::string path = level + "/" + levelArchiveName(archives[i]);
        if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES)
            continue;
        unzFile zip = unzOpen(path.c_str());
        if (!zip)
        {
            error = "cannot open " + path + " as a zip";
            return false;
        }
        for (int status = unzGoToFirstFile(zip); status == UNZ_OK; status = unzGoToNextFile(zip))
        {
            char name[1024];
            unz_file_info info;
            if (unzGetCurrentFileInfo(zip, &info, name, sizeof(name), 0, 0, 0, 0) != UNZ_OK)
            {
                error = "cannot read " + path;
                unzClose(zip);
                return false;
            }
            const std::string entry = name;
            if (entry.empty() || entry[entry.size() - 1] == '/')
                continue;
            WIN32_FILE_ATTRIBUTE_DATA loose;
            std::string file = level + "/" + entry;
            if (!GetFileAttributesExA(file.c_str(), GetFileExInfoStandard, &loose))
            {
                // Zip tools store accented names in the OEM code page.
                char ansi[1024];
                OemToCharA(name, ansi);
                file = level + "/" + ansi;
                if (!GetFileAttributesExA(file.c_str(), GetFileExInfoStandard, &loose))
                {
                    comparison.missing.push_back(entry);
                    continue;
                }
            }
            SYSTEMTIME utc, local;
            FileTimeToSystemTime(&loose.ftLastWriteTime, &utc);
            SystemTimeToTzSpecificLocalTime(0, &utc, &local);
            const unsigned looseTime[] = { local.wYear, local.wMonth - 1u, local.wDay, local.wHour, local.wMinute,
                                           local.wSecond & ~1u };      // a zip keeps even seconds
            const tm_unz& packed = info.tmu_date;
            const unsigned packedTime[] = { packed.tm_year, packed.tm_mon, packed.tm_mday, packed.tm_hour,
                                            packed.tm_min, packed.tm_sec };
            if (!std::lexicographical_compare(looseTime, looseTime + 6, packedTime, packedTime + 6))
                continue;
            bool differs = loose.nFileSizeHigh || loose.nFileSizeLow != info.uncompressed_size;
            if (!differs)
            {
                std::vector<unsigned char> data;
                if (!readWhole(file, data))
                {
                    error = "cannot read " + file;
                    unzClose(zip);
                    return false;
                }
                differs = crc32(0, data.empty() ? 0 : &data[0], static_cast<uInt>(data.size())) != info.crc;
            }
            if (differs)
                comparison.older.push_back(entry);
        }
        unzClose(zip);
    }
    return true;
}

} // namespace bf2editor
