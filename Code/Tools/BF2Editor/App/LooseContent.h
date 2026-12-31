// Code/Tools/BF2Editor/App/LooseContent.h

// Unpacked content before archives. The editor's file manager reads the mod folder's loose files before any archive
// (the BF2_IMAGE_EDITOR regions of IO/File/FileManager.cpp), because the archives are made from the folders and are
// older than work in progress. An archive still gives the files the mod folder does not have. Unsaved
// edits in a staging folder (App/StagingFolder) come before both; other search paths, such as the editor's own
// content, stay behind the archives. Editor-only code (D3).
#ifndef BF2EDITOR_APP_LOOSECONTENT_H
#define BF2EDITOR_APP_LOOSECONTENT_H

#include "Framework/EditorConfig.h"

#include <string>

namespace bf2editor
{

// Makes the file manager read the loose files of `modDirectory` first.
void installLooseContent(const std::string& modDirectory);

// A level's archive scripts mount its own archives over the mod's content (Levels/<name>/Objects_client.zip at
// Objects). When one of them has its unpacked folder beside it (Levels/<name>/Objects), the level folder is searched
// after the mod's until forgetLevelFolder().
void searchLevelFolder(const std::string& levelPath);
// A new level has no gameplay layer, and GameLogic::load stops the program without one: makes an empty one for the game
// mode in a staging folder and searches it, until forgetLevelFolder(). False with `error` when it cannot be made.
bool searchEmptyLayer(const std::string& levelPath, const std::string& gameMode, std::string& error);
// Whether the open level's gameplay layer is that empty one.
bool onEmptyLayer();
void forgetLevelFolder();

// Where a save of the content file `path` goes: the level's own folder when it is read from there, else the write path.
std::string looseWritePath(const std::string& path);

} // namespace bf2editor

#endif // BF2EDITOR_APP_LOOSECONTENT_H
