// Code/Tools/BF2Editor/App/ModObjects.h

// The mod's objects, loaded once for all levels. The game runs every object script of the mod each time a level loads and
// removes the templates when it closes. The editor runs them before the first level and keeps what they made, so a level
// loads and removes only its own objects: the scripts under its own folder or in its archives. A script both have is the
// mod's. The BF2_IMAGE_EDITOR regions of Game/GameLogic/GameLogic.cpp, IO/Network/NetworkableInfo.cpp,
// Scene/Object/ObjectTypes/Base/ObjectTemplateManager.cpp, Animation/BoneAnimation/AnimationManager.cpp,
// Geom/GeometryTemplateManager.cpp and Geom/ParticleSystem/ParticleSystemManager.cpp keep them [CHOSEN, not recovered].
//
// The ObjectTemplate lines of a level's scripts may also change the mod's objects (camouflage, lock distances). Such a
// property gets its value back when the level closes. What has no value to put back, a method like addTemplate, needs the
// editor started again for the next level: lastingLevelChange(). IO/Console/Console.cpp's region reports the calls.
// Editor-only code (D3).
#ifndef BF2EDITOR_APP_MODOBJECTS_H
#define BF2EDITOR_APP_MODOBJECTS_H

#include "Framework/EditorConfig.h"

#include <string>

namespace bf2editor
{

// Where the next loadModObjects() writes which script makes, changes and names which object (Framework/ObjectIndex); "" for
// no list. `onDemand`: the mod's objects are not loaded then, but taken from the list when something names them.
void keepObjectList(const std::string& file, bool onDemand);
bool objectsOnDemand();
// Brings that list up to date with the mod's files: the scripts that read a changed file run again, or all of them. For a run
// that loads no level: nothing stays loaded.
bool updateObjectList();
// The test of that list: loads every script with only what the list says it needs, and writes each object it makes as a script to
// `results`, to be compared with the same of a full load. Nothing stays loaded. False when the file cannot be written.
bool loadEachObjectAlone(const std::string& results);
// Runs the mod's object scripts, the first time it is called. Needs the game logic, before its init() (a template made
// after it is removed with the level), and no level's folder or archives mounted.
void loadModObjects();
// Instead of loadModObjects(): brings the list up to date, and from then on each console command first loads what its arguments
// name, with everything that needs, as the mod's. Needs the game logic after its init(), and no level's folder or archives mounted.
void findModObjects();
// The same for one name that no command is about to use. Nothing for a name the mod has not got, or already loaded.
void loadModObject(const std::string& name);
// The objects of every game mode of the level: the gameplay layers show them all. To be called before the sounds, collision
// meshes and animations of a level are read, which happens once.
void loadGameplayObjects(const std::string& levelPath);
// Once the level is open: loads the mod's objects and meshes that the engine looked for before anything named them, and logs
// those that cannot be loaded. One looked for later is logged at once.
void loadMissedObjects();
// Whether that loaded the object: the open level looked for it in vain, so nothing of it is placed.
bool loadedTooLate(const std::string& name);
// The object's settings as the engine writes them: the lines a file needs to make it again. "" for one it cannot write.
std::string templateScript(const std::string& name);
// Gives the mod's objects back what the open level's scripts changed.
void undoLevelChanges();
// The first change of a level's scripts to the mod's objects that cannot be undone, "<template>.<method> in <script>"; "" for
// none.
const std::string& lastingLevelChange();
// Megabytes of addresses the 32-bit process has left: what is kept between levels must leave room for the next.
unsigned int memoryLeft();

} // namespace bf2editor

#endif // BF2EDITOR_APP_MODOBJECTS_H
