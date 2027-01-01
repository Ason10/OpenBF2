// Code/Tools/BF2Editor/App/ModObjects.cpp - see ModObjects.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/ModObjects.h"

#include "Framework/EditorConsole.h"
#include "Framework/EditorLog.h"
#include "Framework/ObjectIndex.h"
#include "Framework/ObjectLibrary.h"

#include "Animation/BoneAnimation/AnimationManager.h"
#include "Animation/BoneAnimation/AnimationSystem.h"
#include "Animation/BoneAnimation/ValueHolder.h"
#include "Core/ConsoleObject.h"
#include "Core/ConsoleObjects.h"
#include "Game/GameLogic/GameLogic.h"
#include "Geom/GeometryTemplateManager.h"
#include "Geom/IGeometryTemplate.h"
#include "Game/Objects/IObjectTemplate.h"
#include "Core/SettingsRepostitory.h"
#include "Core/StringUtil.h"
#include "Core/Ids.h"
#include "IO/Console/Console.h"
#include "IO/Console/IConsoleSaveable.h"
#include "IO/File/FileManager.h"
#include "IO/File/File.h"
#include "IO/Network/NetworkableInfo.h"
#include "IO/Stream/IStream.h"
#include "Scene/Object/ObjectTypes/Base/ObjectTemplateManager.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <list>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace dice { namespace hfe {
extern IBase* g_geometryTemplateManager;
namespace io { extern IBase* networkableInfoManager; }
} }

namespace bf2editor
{

using namespace dice::hfe;
namespace anim = dice::anim;

namespace
{

struct Change
{
    std::string    objectTemplate;
    ConsoleObject* property;
    std::string    value;
};
std::vector<Change> g_changes;
std::set<std::pair<std::string, ConsoleObject*>> g_changed;
std::string g_lasting;

// A method that may leave the object as it was: a level runs again the mod's script that made it.
struct Call
{
    std::string objectTemplate;
    std::string method;
    std::string script;             // the object as a script, before the call and the trial write of a property
    std::string file;
};
Call g_call;

class ScriptText : public io::IStream
{
public:
    std::string text;

    virtual void addRef() {}
    virtual int getRef() { return 1; }
    virtual int release() { return 1; }
    virtual void* queryInterface(unsigned int) const { return 0; }
    virtual unsigned int read(void*, unsigned int) { return 0; }
    virtual unsigned int write(const void* buffer, unsigned int size)
    {
        text.append(static_cast<const char*>(buffer), size);
        return size;
    }
    virtual int skip(unsigned int) { return 0; }
    virtual int getAvailableBytes() { return 0; }
    virtual io::IStream* clone() { return 0; }
    virtual bool canRead() { return false; }
    virtual bool canWrite() { return true; }
};

std::string scriptOf(const std::string& objectTemplate)
{
    const world::IObjectTemplate* const object = world::objectTemplateManager->getTemplate(objectTemplate);
    io::IConsoleSaveable* const saveable = object
        ? static_cast<io::IConsoleSaveable*>(object->queryInterface(io::IID_IConsoleSaveable)) : 0;
    ScriptText script;
    return saveable && saveable->makeScript(&script) ? script.text : std::string();
}

// Judges the last call by the object's script, which must hold the method's line to tell anything.
void judgeCall()
{
    if (g_call.objectTemplate.empty())
        return;
    const Call call = g_call;
    g_call = Call();
    if (call.script.find("ObjectTemplate." + call.method + " ") == std::string::npos
        || scriptOf(call.objectTemplate) != call.script)
        g_lasting = call.objectTemplate + "." + call.method + " in " + call.file;
}

std::string valueOf(ConsoleObject& property)
{
    std::string none;
    return property.execute(&none, 0);
}

void loadNamed(const std::string* names, int count);
void beforeExecute(ConsoleObject& method, const std::string* args, int arguments)
{
    judgeCall();
    loadNamed(args, arguments);
    if (_stricmp(method.getObjectName(), "ObjectTemplate") != 0 || io::mainConsole->getWorkingFile().empty())
        return;
    const world::IObjectTemplate* const active = world::objectTemplateManager->getActiveObjectTemplate();
    if (!active || (active->getFlags() & 0x4000) != 0)      // 0x4000: the level's own
        return;
    const std::string name = method.getFunctionName();
    if (name == "create" || name == "active" || name == "activeSafe")
        return;
    const bool property = method.isSetGet();
    if (property ? arguments == 0 : std::string(method.getReturnType()) != "void")
        return;
    if (property && g_changed.count(std::make_pair(active->getName(), &method)) != 0)
        return;
    const std::string script = scriptOf(active->getName());
    if (property)
    {
        // Only a property that reads back what is written can be undone.
        Change change = { active->getName(), &method, valueOf(method) };
        std::string written = change.value;
        method.execute(&written, 1);
        if (valueOf(method) == change.value)
        {
            g_changes.push_back(change);
            g_changed.insert(std::make_pair(active->getName(), &method));
            return;
        }
    }
    if (!g_lasting.empty())
        return;
    g_call.objectTemplate = active->getName();
    g_call.method = name;
    g_call.script = script;
    g_call.file = io::mainConsole->getWorkingFile();
}

std::string g_listFile;
bool g_onDemand = false;
bool g_late = false;     // the animation systems of the first level are read or about to be: a later one is read at once

const char* const kObjects = "Objects/";

bool isObjectFile(const std::string& path)
{
    return _strnicmp(path.c_str(), kObjects, std::strlen(kObjects)) == 0;
}

geom::IGeometryTemplateManager& geometries()
{
    return *static_cast<geom::IGeometryTemplateManager*>(g_geometryTemplateManager);
}

// Fills a list while scripts of the mod run.
class IndexRecorder
{
public:
    IndexRecorder(ObjectIndex& index, FileStates& read)
        : m_index(index)
        , m_read(read)
        , m_mod(settings->stringGet("GSModDirectory", "") + "/")
    {
        s_this = this;
        io::editorBeforeExecute = &command;
        io::editorScriptFile = &scriptFile;
        m_known = templates().size();
    }
    ~IndexRecorder()
    {
        io::editorBeforeExecute = 0;
        io::editorScriptFile = 0;
        endScript();
    }

private:
    static std::list<world::IObjectTemplate*>& templates() { return *world::objectTemplateManager->getGlobalTemplateList(); }

    // The engine puts each new object first. Some are made without a script line, like the sound of a turning part.
    void endScript()
    {
        const size_t count = templates().size();
        auto made = templates().begin();
        for (size_t left = count - m_known; left > 0; --left, ++made)
        {
            const std::string name = (*made)->getName();
            m_index.addMade(ObjectIndex::ObjectTemplate,
                            world::objectTemplateManager->getClassNameFromTemplateClassID((*made)->getClassID()), name);
            m_objects.insert(name);
        }
        m_known = count;
        for (int c = 0; c < 2; ++c)
        {
            ObjectIndex::Cursor& cursor = m_cursors[c];
            if (cursor.selects)
                cursor.left = activeName(static_cast<ObjectIndex::Kind>(c));
            if (cursor.selects || cursor.changesEarlier)
                m_index.setCursor(static_cast<ObjectIndex::Kind>(c), cursor);
            cursor = ObjectIndex::Cursor();
        }
        m_geometries.insert(m_newGeometries.begin(), m_newGeometries.end());
        m_newGeometries.clear();
    }

    static std::string activeName(ObjectIndex::Kind kind)
    {
        if (kind == ObjectIndex::Geometry)
        {
            const geom::IGeometryTemplate* const active = geometries().getActive();
            return active ? std::string(active->getName().c_str()) : std::string();
        }
        const world::IObjectTemplate* const active = world::objectTemplateManager->getActiveObjectTemplate();
        return active ? active->getName() : std::string();
    }

    static void scriptFile(const std::string& file, bool, bool first)
    {
        if (first)
        {
            s_this->endScript();
            s_this->m_index.beginScript(file);
        }
        s_this->m_index.addFile(file);
        const std::string key = stateKey(file);
        if (!isObjectFile(key) && s_this->m_seen.insert(key).second)
            addFileState(s_this->m_mod + key, key, s_this->m_read);
    }

    static void command(ConsoleObject& method, const std::string* args, int arguments)
    {
        ObjectIndex& index = s_this->m_index;
        for (int a = 0; a < arguments; ++a)
            index.addWord(args[a]);
        const std::string name = method.getFunctionName(), object = method.getObjectName();
        const bool selects = name == "create" || name == "active" || name == "activeSafe";
        const bool ofGeometry = _stricmp(object.c_str(), "GeometryTemplate") == 0;
        if (ofGeometry || _stricmp(object.c_str(), "ObjectTemplate") == 0)
        {
            ObjectIndex::Cursor& cursor = s_this->m_cursors[ofGeometry ? ObjectIndex::Geometry : ObjectIndex::ObjectTemplate];
            if (selects)
                cursor.selects = true;
            else if (!cursor.selects)
                cursor.changesEarlier = true;
        }
        if (arguments == 0)
            return;
        const std::string& last = args[arguments - 1];
        if (_stricmp(object.c_str(), "ObjectTemplate") == 0)
        {
            if (selects && s_this->m_objects.count(last) != 0)
                index.addMade(ObjectIndex::Changed, "", last);
        }
        else if (ofGeometry)
        {
            if (selects && s_this->m_geometries.count(last) != 0)
                index.addMade(ObjectIndex::Changed, "", last);
            else if (name == "create" && arguments == 2 && s_this->m_newGeometries.insert(last).second)
                index.addMade(ObjectIndex::Geometry, args[0], last);
        }
        else if (_stricmp(object.c_str(), "CollisionManager") == 0 && name == "createTemplate")
            index.addMade(ObjectIndex::Collision, "", last);
        else if (_stricmp(object.c_str(), "NetworkableInfo") == 0 && name == "createNewInfo")
            index.addMade(ObjectIndex::NetworkInfo, "", last);
    }

    typedef std::set<std::string, NoCaseStringCompare> Names;

    static IndexRecorder* s_this;
    ObjectIndex& m_index;
    FileStates&  m_read;            // the files outside the objects' folder, as they were when first read
    std::string  m_mod;
    std::set<std::string> m_seen;
    size_t       m_known;
    Names        m_objects, m_geometries, m_newGeometries;
    ObjectIndex::Cursor m_cursors[2];
};
IndexRecorder* IndexRecorder::s_this = 0;

bool runObjectScript(const std::string& file)
{
    std::string out;
    return io::mainConsole->run(file, "", "", "", "", "", "", "", "", out);
}

void runObjectScripts(const std::vector<std::string>& files)
{
    for (size_t i = 0; i < files.size(); ++i)
        runObjectScript(files[i]);
}

void recordAll(ObjectIndex& index, FileStates& read)
{
    index.clear();
    const IndexRecorder recorder(index, read);
    static_cast<GameLogic*>(gameLogic)->loadAllConFiles(kObjects);
}

// The name of an archive's state: its place among the mounted ones counts, as the first that holds a file wins.
std::string archiveKey(size_t place, const std::string& file)
{
    char number[16];
    std::snprintf(number, sizeof(number), "%03u ", static_cast<unsigned>(place));
    return number + file;
}

// The state of everything the list depends on: the loose scripts, the mounted archives, and the files outside the objects'
// folder that the listed scripts read.
FileStates currentFiles(const ObjectIndex& index)
{
    const std::string mod = settings->stringGet("GSModDirectory", "");
    FileStates states;
    std::vector<std::string> endings(1, ".con");
    endings.push_back(".tweak");
    endings.push_back(".inc");
    listFileStates(mod + "/" + kObjects, kObjects, endings, true, states);
    std::vector<io::IArchive*> archives;
    io::fileManager->getAllArchives(archives);
    for (size_t a = 0; a < archives.size(); ++a)
        addFileState(archives[a]->getFilename(), archiveKey(a, archives[a]->getFilename()), states);
    std::set<std::string> others;
    for (ObjectIndex::Scripts::const_iterator s = index.scripts().begin(); s != index.scripts().end(); ++s)
        for (size_t i = 0; i < s->second.files.size(); ++i)
        {
            const std::string key = stateKey(s->second.files[i]);       // "Objects/A/../../Common/b.con" is outside
            if (!isObjectFile(key))
                others.insert(key);
        }
    for (std::set<std::string>::const_iterator o = others.begin(); o != others.end(); ++o)
        addFileState(mod + "/" + *o, *o, states);
    return states;
}

// `files` is from before the scripts ran and `read` from while they did, so a file edited since then is another the next time.
bool saveList(ObjectIndex& index, FileStates files, const FileStates& read)
{
    files.insert(read.begin(), read.end());
    index.setFiles(files);
    std::string error;
    if (!ObjectLibrary::writeTextFile(g_listFile, index.serialize(), error))
    {
        logLine(LogLevel::Error, "mod: the list of its objects is not saved: %s", error.c_str());
        return false;
    }
    logLine(LogLevel::Info, "mod: the list of its objects, %u scripts, is in %s",
            static_cast<unsigned>(index.scripts().size()), g_listFile.c_str());
    return true;
}

// Adds "<script> <name>" for everything the script makes.
void madeBy(const ObjectIndex& index, const std::string& script, std::set<std::string>& made)
{
    const ObjectIndex::Scripts::const_iterator found = index.scripts().find(stateKey(script));
    if (found != index.scripts().end())
        for (size_t i = 0; i < found->second.made.size(); ++i)
            made.insert(stateKey(script) + "\n" + found->second.made[i].name);
}

// Runs the scripts again among those they need, in the order of the full load. What a script makes can change what others do,
// so those that name it follow. Nothing stays loaded.
void recordAgain(ObjectIndex& index, const std::vector<std::string>& outdated, FileStates& read)
{
    std::set<std::string> done, open(outdated.begin(), outdated.end());
    while (!open.empty())
    {
        std::set<std::string> before, after, moved, touched, gone;
        for (std::set<std::string>::const_iterator s = open.begin(); s != open.end(); ++s)
        {
            done.insert(stateKey(*s));
            madeBy(index, *s, before);
        }
        // First alone for the names they use, then with the scripts that make those.
        for (int pass = 0; pass < 2; ++pass)
        {
            ObjectIndex trial;
            {
                const IndexRecorder recorder(trial, read);
                if (pass == 0)
                {
                    for (std::set<std::string>::const_iterator s = open.begin(); s != open.end(); ++s)
                        if (!runObjectScript(*s))
                            gone.insert(*s);
                }
                else
                    runObjectScripts(index.neededByScripts(open));
            }
            gameLogic->unload();
            for (std::set<std::string>::const_iterator g = gone.begin(); g != gone.end(); ++g)
            {
                index.removeScript(*g);
                open.erase(*g);
            }
            for (std::set<std::string>::const_iterator s = open.begin(); s != open.end(); ++s)
                index.putScript(trial.scripts().find(stateKey(*s))->second);
        }
        for (std::set<std::string>::const_iterator s = open.begin(); s != open.end(); ++s)
            madeBy(index, *s, after);
        std::set_symmetric_difference(before.begin(), before.end(), after.begin(), after.end(),
                                      std::inserter(moved, moved.end()));
        for (std::set<std::string>::const_iterator m = moved.begin(); m != moved.end(); ++m)
            touched.insert(m->substr(m->find('\n') + 1));
        const std::set<std::string> next = index.scriptsNaming(touched);
        open.clear();
        for (std::set<std::string>::const_iterator n = next.begin(); n != next.end(); ++n)
            if (done.count(stateKey(*n)) == 0)
                open.insert(*n);
    }
    logLine(LogLevel::Info, "mod: %u scripts of its list were read again", static_cast<unsigned>(done.size()));
}

// The saved list, brought up to date with the mod's files. Nothing stays loaded. False when the new list cannot be saved.
bool openList(ObjectIndex& index)
{
    const ULONGLONG start = GetTickCount64();
    std::string text, error;
    bool everything = false;
    if (!ObjectLibrary::readTextFile(g_listFile, text, error) || !index.parse(text, error))
        everything = true;
    const ULONGLONG parsed = GetTickCount64();
    const FileStates files = currentFiles(index);
    FileStates read;
    const std::vector<std::string> outdated = everything ? std::vector<std::string>() : index.outdated(files, everything);
    logLine(LogLevel::Info, "mod: the list of its objects: %s (read in %.1f s, compared in %.1f s)",
            !error.empty() ? error.c_str() : everything ? "an archive is another" : outdated.empty() ? "up to date"
            : "some files are others", static_cast<double>(parsed - start) / 1000.0,
            static_cast<double>(GetTickCount64() - parsed) / 1000.0);
    if (!everything && outdated.empty())
        return true;
    if (everything)
    {
        recordAll(index, read);
        gameLogic->unload();
    }
    else
        recordAgain(index, outdated, read);
    return saveList(index, files, read);
}

io::NetworkableInfoManager& infos()
{
    return *static_cast<io::NetworkableInfoManager*>(io::networkableInfoManager);
}

// What is made while it lives belongs to the mod, and stays when a level is closed.
class ModLoad
{
public:
    ModLoad()
        : m_firstInfo(infos().nextInfoId())
    {
        world::editorLoadsMod = true;
        keepMeshes("1");
    }
    ~ModLoad()
    {
        world::editorLoadsMod = false;
        keepMeshes("0");
        for (int id = m_firstInfo; id < infos().nextInfoId(); ++id)
            infos().keepInfo(id);
    }

private:
    static void keepMeshes(std::string keep)
    {
        ConsoleObject* const method = mainConsoleObjects->getConsoleObject("GeometryTemplate", "keepNew");
        if (method)
            method->execute(&keep, 1);
        else
            logLine(LogLevel::Error, "mod: the renderer does not keep the mod's meshes");
    }

    int m_firstInfo;
};

// What the commands of a script act on. A script run in between moves it.
class ActiveThings
{
public:
    ActiveThings()
        : m_object(world::objectTemplateManager->getActiveObjectTemplate())
        , m_info(infos().getActiveNetworkableInfo())
        , m_geometry(geometries().getActive())
        , m_system(anim::animationSystemTemplateManager->getActive())
        , m_animation(anim::animationManager->getActiveAnimation())
        , m_valueHolder(anim::valueHolderManager->getActiveByName())
    {
        // A script that selects nothing must not change what is active now.
        world::objectTemplateManager->setActiveObjectTemplate(0);
        geometries().setActive(0);
    }
    ~ActiveThings()
    {
        world::objectTemplateManager->setActiveObjectTemplate(m_object);
        infos().setActiveNetworkableInfo(m_info);
        geometries().setActive(m_geometry);
        anim::animationSystemTemplateManager->setActive(m_system);
        anim::animationManager->setActiveAnimation(m_animation);
        anim::valueHolderManager->setActiveByName(m_valueHolder);
    }

private:
    const world::IObjectTemplate*  m_object;
    const io::INetworkableInfo*    m_info;
    geom::IGeometryTemplate*       m_geometry;
    anim::AnimationSystemTemplate* m_system;
    anim::BoneAnimation*           m_animation;
    std::string                    m_valueHolder;
};

std::unique_ptr<ObjectIndex> g_index;       // what is loaded on demand comes from it; none for a full load
std::unordered_set<std::string> g_asked;    // the names looked for so far, found or not
std::set<std::string> g_ran;                // the scripts of the mod that are loaded
int g_access = 0;                           // the console's when no script runs, which a full load has
std::set<std::string, NoCaseStringCompare> g_missed;
std::vector<std::string> g_waiting;         // looked for while a level opens, known, and not loaded: loadMissedObjects() takes them
bool g_levelOpen = false;
std::set<std::string, NoCaseStringCompare> g_loadedLate;    // those of them that are loaded now: the level went without them
std::vector<std::string> g_early;           // looked for while scripts of the mod load, maybe before the one that makes it

std::string missedMeshes()
{
    ConsoleObject* const method = mainConsoleObjects->getConsoleObject("GeometryTemplate", "missed");
    if (method)
        return method->execute(0, 0);
    logLine(LogLevel::Error, "mod: the renderer does not tell the meshes it misses");
    return std::string();
}

void reportNotLoaded(const std::string& name)
{
    logLine(LogLevel::Error, "mod: %s was looked for and is not loaded, but %s makes it", name.c_str(),
            g_index->scriptsOf(name)[0].c_str());
}

void reportLoadedLate(const std::string& name)
{
    logLine(LogLevel::Info, "mod: %s was looked for before anything named it, and is loaded now", name.c_str());
}

void templateMissing(const std::string& name)
{
    if (world::editorLoadsMod)
    {
        g_early.push_back(name);
        return;
    }
    const bool known = g_index->makes(ObjectIndex::ObjectTemplate, name);
    if (known && !g_levelOpen)
        g_waiting.push_back(name);
    else if (g_missed.insert(name).second)
    {
        if (known)
            reportNotLoaded(name);
        else
            logLine(LogLevel::Info, "mod: nothing makes %s", name.c_str());
    }
}

void loadNamed(const std::string* names, int count)
{
    if (!g_index)
        return;
    std::vector<std::string> wanted;
    for (int i = 0; i < count; ++i)
        if (g_asked.insert(getLowerCase(names[i])).second && g_index->makes(names[i]))
            wanted.push_back(names[i]);
    if (wanted.empty())
        return;
    std::vector<std::string> scripts;
    const std::vector<std::string> needed = g_index->needed(wanted, 0);
    for (size_t i = 0; i < needed.size(); ++i)
        if (g_ran.insert(needed[i]).second)
            scripts.push_back(needed[i]);
    if (scripts.empty())
        return;
    const auto watcher = io::editorBeforeExecute;
    io::editorBeforeExecute = 0;                // what the mod's own scripts change is no change of the level's
    {
        const ActiveThings active;
        const ModLoad load;
        const int access = io::mainConsole->getAccess();
        io::mainConsole->setAccess(g_access);
        for (size_t i = 0; i < scripts.size(); ++i)
            if (!runObjectScript("/" + scripts[i]))     // not from the folder of the script that runs now
                logLine(LogLevel::Error, "mod: %s, needed for %s, cannot be read", scripts[i].c_str(), wanted[0].c_str());
        io::mainConsole->setAccess(access);
        if (g_late)
            anim::animationSystemTemplateManager->handleEvent(ECCore, 3, 0, 0);     // those read already are left alone
    }
    io::editorBeforeExecute = watcher;
    std::vector<std::string> early;
    early.swap(g_early);
    for (size_t i = 0; i < early.size(); ++i)
        world::objectTemplateManager->getTemplate(early[i]);
}

// Everything the mod's folder of objects holds is the mod's: a level does not run it again.
void keepModScripts()
{
    std::list<io::FileInfo> files;
    io::fileManager->findFiles(kObjects, true, files);
    for (std::list<io::FileInfo>::const_iterator f = files.begin(); f != files.end(); ++f)
        editorKeptScripts.insert(f->name);
}

} // namespace

void keepObjectList(const std::string& file, bool onDemand)
{
    g_listFile = file;
    g_onDemand = onDemand;
}

std::string templateScript(const std::string& name)
{
    return scriptOf(name);
}

bool objectsOnDemand()
{
    return g_onDemand;
}

void findModObjects()
{
    if (g_index)
        return;
    std::unique_ptr<ObjectIndex> index(new ObjectIndex);
    openList(*index);                           // a list that cannot be saved is still right, and the log says so
    g_index.swap(index);
    g_access = io::mainConsole->getAccess();
    keepModScripts();
    io::editorBeforeExecute = &beforeExecute;
    world::editorTemplateMissing = &templateMissing;
    missedMeshes();                             // from now on
    logLine(LogLevel::Info, "mod: its objects are loaded when something names them");
}

void loadModObject(const std::string& name)
{
    loadNamed(&name, 1);
}

void loadGameplayObjects(const std::string& levelPath)
{
    if (!g_index)
        return;
    std::list<io::FileInfo> files;
    io::fileManager->findFiles(levelPath, true, files);
    std::set<std::string> words;
    for (std::list<io::FileInfo>::const_iterator f = files.begin(); f != files.end(); ++f)
    {
        io::File file;
        if (_stricmp(f->name.substr(f->name.find_last_of("/\\") + 1).c_str(), "GamePlayObjects.con") != 0
            || !file.open(levelPath + f->name, static_cast<io::IFileSystem::FileMode>(2), static_cast<io::IFileSystem::FileAccess>(0), 2))
            continue;
        std::string text(file.getSize(), '\0');
        if (!text.empty())
            text.resize(file.read(&text[0], static_cast<unsigned int>(text.size())));
        std::istringstream all(text);
        for (std::string word; all >> word; )
            words.insert(word);
    }
    const std::vector<std::string> names(words.begin(), words.end());
    if (!names.empty())
        loadNamed(&names[0], static_cast<int>(names.size()));
    g_late = true;
}

void loadMissedObjects()
{
    if (!g_index)
        return;
    g_levelOpen = true;
    g_loadedLate.clear();
    std::vector<std::string> objects;
    objects.swap(g_waiting);
    std::vector<std::string> meshes;
    std::istringstream missed(missedMeshes());
    for (std::string name; std::getline(missed, name); )
        if (g_index->makes(ObjectIndex::Geometry, name))
            meshes.push_back(name);
    std::vector<std::string> names(objects);
    names.insert(names.end(), meshes.begin(), meshes.end());
    for (size_t i = 0; i < names.size(); ++i)
        loadModObject(names[i]);
    for (size_t i = 0; i < objects.size(); ++i)
        if (world::objectTemplateManager->getTemplate(objects[i]))      // templateMissing() reports what still fails
        {
            g_loadedLate.insert(objects[i]);
            reportLoadedLate(objects[i]);
        }
    for (size_t i = 0; i < meshes.size(); ++i)
        if (geometries().getTemplate(meshes[i]))
            reportLoadedLate(meshes[i]);
        else
            reportNotLoaded(meshes[i]);
}

bool loadedTooLate(const std::string& name)
{
    return g_loadedLate.count(name) != 0;
}

bool updateObjectList()
{
    ObjectIndex index;
    return openList(index);
}

bool loadEachObjectAlone(const std::string& results)
{
    ObjectIndex index;
    if (!openList(index))
        return false;
    std::ofstream out(results.c_str(), std::ios::out | std::ios::binary);
    if (!out)
    {
        logLine(LogLevel::Error, "mod: cannot write %s", results.c_str());
        return false;
    }
    // Scripts that need the same ones are looked at together.
    typedef std::map<std::vector<std::string>, std::vector<const ObjectIndex::Script*>> Groups;
    Groups groups;
    for (ObjectIndex::Scripts::const_iterator s = index.scripts().begin(); s != index.scripts().end(); ++s)
        groups[index.neededByScripts(std::set<std::string>(&s->first, &s->first + 1))].push_back(&s->second);
    const ULONGLONG start = GetTickCount64();
    size_t done = 0;
    for (Groups::const_iterator g = groups.begin(); g != groups.end(); ++g)
    {
        runObjectScripts(g->first);
        for (size_t i = 0; i < g->second.size(); ++i)
            for (size_t m = 0; m < g->second[i]->made.size(); ++m)
            {
                const ObjectIndex::Made& made = g->second[i]->made[m];
                if (made.kind != ObjectIndex::ObjectTemplate)
                    continue;
                out << "=== " << made.name << '\n';
                if (world::objectTemplateManager->getTemplate(made.name))
                    out << scriptOf(made.name) << '\n';
                else
                    out << "not made\n";
            }
        gameLogic->unload();
        if (++done % 500 == 0)
            logLine(LogLevel::Info, "mod: %u of %u groups loaded alone (%.0f s, %u MB of memory left)", static_cast<unsigned>(done),
                    static_cast<unsigned>(groups.size()), static_cast<double>(GetTickCount64() - start) / 1000.0, memoryLeft());
    }
    out.close();
    logLine(LogLevel::Info, "mod: %u scripts loaded alone in %u groups, %.0f s", static_cast<unsigned>(index.scripts().size()),
            static_cast<unsigned>(groups.size()), static_cast<double>(GetTickCount64() - start) / 1000.0);
    return !out.fail();
}

void undoLevelChanges()
{
    g_levelOpen = false;
    for (size_t i = g_changes.size(); i-- > 0; )
    {
        const world::IObjectTemplate* const changed = world::objectTemplateManager->getTemplate(g_changes[i].objectTemplate);
        if (!changed)
            continue;
        world::objectTemplateManager->setActiveObjectTemplate(changed);
        g_changes[i].property->execute(&g_changes[i].value, 1);
    }
    if (!g_changes.empty())
        logLine(LogLevel::Info, "level: %u changes to the mod's objects undone", static_cast<unsigned>(g_changes.size()));
    g_changes.clear();
    g_changed.clear();
}

const std::string& lastingLevelChange()
{
    judgeCall();
    return g_lasting;
}

unsigned int memoryLeft()
{
    MEMORYSTATUSEX status = { sizeof(status) };
    GlobalMemoryStatusEx(&status);
    return static_cast<unsigned int>(status.ullAvailVirtual >> 20);
}

void loadModObjects()
{
    static bool loaded = false;
    if (loaded)
        return;
    loaded = true;

    const ULONGLONG start = GetTickCount64();
    io::editorFileCounts = io::EditorFileCounts();
    {
        const ModLoad load;
        if (g_listFile.empty())
            static_cast<GameLogic*>(gameLogic)->loadAllConFiles(kObjects);
        else
        {
            ObjectIndex index;
            const FileStates files = currentFiles(index);
            FileStates read;
            recordAll(index, read);
            saveList(index, files, read);
        }
    }
    keepModScripts();
    io::editorBeforeExecute = &beforeExecute;

    logLine(LogLevel::Info, "mod: its objects are loaded, %u templates (%.1f s; files: %u unpacked, %u from archives)",
            static_cast<unsigned>(world::objectTemplateManager->getGlobalTemplateList()->size()),
            static_cast<double>(GetTickCount64() - start) / 1000.0, io::editorFileCounts.unpacked, io::editorFileCounts.archived);
}

} // namespace bf2editor
