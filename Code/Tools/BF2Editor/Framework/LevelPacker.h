// Packs loose level files into client/server archives in another mod folder and copies Info/ loose, with the archives
// the level mounts itself (ClientArchives.con, ServerArchives.con) and those two scripts.
// Which file goes to which archive follows the mod's <mod>/readme/assets/builds/archive_filters.ini (its Levels rules), or
// Project Reality's rules when the mod has none. Edited content requires content checking to be disabled.
// Archives take precedence over loose files when the game loads the result.
#ifndef BF2EDITOR_FRAMEWORK_LEVELPACKER_H
#define BF2EDITOR_FRAMEWORK_LEVELPACKER_H

#include "Framework/EditorConfig.h"

#include <regex>
#include <string>
#include <vector>

namespace bf2editor
{

enum class LevelArchive
{
    None,       // not packed (see above)
    Client,
    Server
};

// The regular expressions of archive_filters.ini that place a level's files, matched against the path relative to the
// level folder with '\' separators.
struct LevelPackRules
{
    std::string             clientInclude, clientExclude, serverInclude, serverExclude;
    std::vector<std::regex> compiled;       // in that order, once read
    LevelPackRules();                       // Project Reality's
    // Takes the [Include] and [Exclude] LevelsClient and LevelsServer lines of `text` over the defaults, and compiles.
    bool read(const std::string& text, std::string& error);
};

// For a path relative to the level folder ('/' or '\' separators, any case).
LevelArchive levelArchiveFor(const std::string& relativePath, const LevelPackRules& rules);
const char* levelArchiveName(LevelArchive archive);    // "client.zip", "server.zip", ""

struct LevelPackReport
{
    int                      clientFiles;
    int                      serverFiles;
    int                      infoFiles;         // copied loose
    int                      ownArchives;       // the level's own archives and the scripts that mount them, copied beside
    unsigned long long       clientBytes;       // archive sizes
    unsigned long long       serverBytes;
    std::vector<std::string> skipped;           // not packed, as relative paths
    bool                     modRules;          // the mod's archive_filters.ini, not Project Reality's rules
    LevelPackReport() : clientFiles(0), serverFiles(0), infoFiles(0), ownArchives(0), clientBytes(0), serverBytes(0),
                        modRules(false) {}
};

// Packs the loose level folder `source` into the level folder `destination` (both absolute, each the
// Levels/<name> folder): client.zip and server.zip, each written beside as .tmp and moved into place
// once whole, and Info/ and the level's own archives copied. False with `error` when the source has no files, when the
// destination is the source, or when a file cannot be read or written; nothing is moved into place then.
bool packLevel(const std::string& source, const std::string& destination, LevelPackReport& report, std::string& error);

struct LevelArchiveComparison
{
    std::vector<std::string> missing;           // only in an archive, as the archive names them
    std::vector<std::string> older;             // the loose file differs from the archive's and is older
};

// Compares client.zip and server.zip in the level folder `level` with the loose files beside them. An archive
// that is not there has nothing to compare. False with `error` when an archive or a loose file cannot be read.
bool compareLevelArchives(const std::string& level, LevelArchiveComparison& comparison, std::string& error);

} // namespace bf2editor

#endif // BF2EDITOR_FRAMEWORK_LEVELPACKER_H
