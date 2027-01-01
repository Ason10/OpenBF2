// Code/Tools/BF2Editor/App/ModObjects.cpp - see ModObjects.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/ModObjects.h"

#include "Framework/EditorConsole.h"
#include "Framework/EditorLog.h"

#include "Core/ConsoleObject.h"
#include "Game/GameLogic/GameLogic.h"
#include "Game/Objects/IObjectTemplate.h"
#include "Core/Ids.h"
#include "IO/Console/Console.h"
#include "IO/Console/IConsoleSaveable.h"
#include "IO/File/FileManager.h"
#include "IO/Network/NetworkableInfo.h"
#include "IO/Stream/IStream.h"
#include "Scene/Object/ObjectTypes/Base/ObjectTemplateManager.h"

#include <windows.h>

#include <list>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace dice { namespace hfe { namespace io { extern IBase* networkableInfoManager; } } }

namespace bf2editor
{

using namespace dice::hfe;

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

void beforeExecute(ConsoleObject& method, int arguments)
{
    judgeCall();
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

} // namespace

void undoLevelChanges()
{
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

    const std::string folder = "Objects/";
    const ULONGLONG start = GetTickCount64();
    io::editorFileCounts = io::EditorFileCounts();
    static_cast<GameLogic*>(gameLogic)->loadAllConFiles(folder);

    std::list<io::FileInfo> files;
    io::fileManager->findFiles(folder, true, files);
    for (std::list<io::FileInfo>::const_iterator f = files.begin(); f != files.end(); ++f)
        editorKeptScripts.insert(f->name);
    static_cast<io::NetworkableInfoManager*>(io::networkableInfoManager)->keepInfos();
    const ConsoleLineResult kept = runConsoleLine("GeometryTemplate.keepRegistered");
    io::editorBeforeExecute = &beforeExecute;
    if (kept.failed || !kept.output.empty())
        logLine(LogLevel::Error, "mod: the renderer does not keep the mod's meshes: %s", kept.output.c_str());

    logLine(LogLevel::Info, "mod: its objects are loaded, %u templates (%.1f s; files: %u unpacked, %u from archives)",
            static_cast<unsigned>(world::objectTemplateManager->getGlobalTemplateList()->size()),
            static_cast<double>(GetTickCount64() - start) / 1000.0, io::editorFileCounts.unpacked, io::editorFileCounts.archived);
}

} // namespace bf2editor
