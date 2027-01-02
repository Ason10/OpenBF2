// Code/Tools/BF2Editor/App/ClassicMenus.cpp - the original editor's menus, in its order and with its names; see
// ClassicLayout.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/ClassicLayout.h"

#include "App/EditSession.h"
#include "App/EditorShell.h"
#include "App/FreeCamera.h"
#include "App/HudEditor.h"
#include "App/LevelDocument.h"
#include "App/ShortcutKeys.h"
#include "App/TerrainPanel.h"   // pickFile
#include "App/ViewportTools.h"
#include "Framework/EditorConsole.h"
#include "Framework/EditorLog.h"
#include "Framework/HelpDocuments.h"
#include "Core/Ids.h"

#include "Game/Objects/IObject.h"
#include "Game/Objects/IObjectTemplate.h"

#include "imgui.h"
#include "imgui_internal.h"     // MenuItemEx, BeginMenuEx: the room on the left; RenderCheckMark

#include <cctype>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>

namespace bf2editor
{

namespace
{

const char* const kIndent = "      ";        // room for the tick on the left
const char* const kLevelCommand = "level.";   // a LevelEditor command in the shortcut table, followed by its name

std::string keys(const char* action)
{
    return shortcuts().display(action);
}

bool submenu(const char* label, bool enabled = true)
{
    return ImGui::BeginMenuEx(label, kIndent, enabled);
}

// What this editor has besides the original's items, below them.
bool more()
{
    ImGui::Separator();
    return submenu("More");
}

} // namespace

bool ClassicLayout::item(const char* label, const std::string& shortcut, bool checked, bool enabled)
{
    const bool clicked = ImGui::MenuItemEx(label, kIndent, 0, false, enabled);
    if (checked)
    {
        const ImVec2 at = ImGui::GetItemRectMin();
        const float side = ImGui::GetItemRectSize().y;
        ImDrawList* const list = ImGui::GetWindowDrawList();
        list->AddRectFilled(at, ImVec2(at.x + side, at.y + side), IM_COL32(86, 176, 250, 255));
        ImGui::RenderCheckMark(list, ImVec2(at.x + 4.0f, at.y + 4.0f), IM_COL32(0, 0, 0, 255), side - 8.0f);
    }
    // The original shows an item's shortcut in the status bar only.
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        m_hint = shortcut.empty() ? std::string(label) : std::string(label) + " (" + shortcut + ")";
    return clicked;
}

void ClassicLayout::unavailable(const char* label)
{
    item(label, "", false, false);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Not available yet.");
}

void ClassicLayout::drawMenuBar()
{
    ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(204, 232, 255, 255));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32(145, 201, 247, 255));
    if (!ImGui::BeginMainMenuBar())
    {
        ImGui::PopStyleColor(2);
        return;
    }
    fileMenu();
    editMenu();
    viewMenu();
    renderMenu();
    cameraMenus();
    layersMenu();
    snapMenu();
    compileMenu();
    toolsMenu();
    lightMenu();
    modMenu();
    helpMenu();
    if (m_module == Module::Level)
        levelEditorMenu();
    else if (m_module == Module::Terrain)
        terrainEditorMenu();
    ImGui::EndMainMenuBar();
    ImGui::PopStyleColor(2);
}

bool ClassicLayout::newLevelOffered() const
{
    return m_shell.m_starter && (!levelOpen() || m_module == Module::Terrain);
}

void ClassicLayout::fileMenu()
{
    if (!ImGui::BeginMenu("File"))
        return;
    if (item("New", "Ctrl+N", false, newLevelOffered()))
        m_shell.openNewLevel();
    if (submenu("Load", m_shell.m_starter != 0))
    {
        m_shell.drawLevelItems();
        ImGui::EndMenu();
    }
    if (!levelOpen() && submenu("Mod", m_shell.m_starter != 0))
    {
        m_shell.drawModItems();
        ImGui::EndMenu();
    }
    if (item("Save", keys("file.save"), false, levelOpen()))
        session()->runSave();
    if (item("Save As...", "", false, levelOpen()))
        m_shell.openSaveAs();
    if (item("Save All", "Ctrl+Shift+Alt+S", false, levelOpen()))
        session()->runSave();
    if (item("Resave", "", false, levelOpen()))
        run("EditorLevel.resave", "save");
    ImGui::SetItemTooltip("Writes every object and settings file of the level, changed or not.");
    if (item("Revert", "", false, levelOpen()))
        m_shell.m_savePreview.openBackups();
    ImGui::SetItemTooltip("The level put back to before one of its saves.");
    ImGui::Separator();
    unavailable("Import");
    ImGui::Separator();
    if (item("Exit", "Alt+F4"))
        m_shell.m_quit = true;
    if (more())
    {
        if (ImGui::MenuItem("Preview the save...", 0, false, levelOpen()))
            m_shell.m_savePreview.requestPreview();
        if (levelOpen())
            m_shell.drawLayerMenu();
        ImGui::EndMenu();
    }
    ImGui::EndMenu();
}

void ClassicLayout::editMenu()
{
    if (!ImGui::BeginMenu("Edit"))
        return;
    EditSession* const s = session();
    const bool selected = s && !s->selection().empty();
    const bool roadTool = s && s->roadToolActive();
    const bool copied = s && (roadTool ? s->copiedSpline() >= 0 : s->clipboardSize() != 0);
    if (item("Undo", keys("edit.undo"), false, s && s->history().nextUndo()))
        s->runUndo();
    ImGui::Separator();
    if (item("Cut", keys("edit.cut"), false, selected && !roadTool))
        run("EditorClipboard.cut", "cut");
    if (item("Copy", keys("edit.copy"), false, roadTool ? s->activeSpline() >= 0 : selected))
        run(roadTool ? "EditorRoad.splineCopy" : "EditorClipboard.copy", "copy");
    if (item("Paste", keys("edit.paste"), false, copied))
        run(roadTool ? "EditorRoad.splinePaste" : "EditorClipboard.paste", "paste");
    if (more())
    {
        if (ImGui::MenuItem("Redo", keys("edit.redo").c_str(), false, s && s->history().nextRedo()))
            s->runRedo();
        if (ImGui::MenuItem("Delete", keys("edit.delete").c_str(), false, s && s->canDelete()))
            s->runDelete();
        ImGui::EndMenu();
    }
    ImGui::EndMenu();
}

void ClassicLayout::viewMenu()
{
    if (!ImGui::BeginMenu("View"))
        return;
    const auto panel = [&](const char* label, const char* shortcut, bool& shown) {
        if (item(label, shortcut, shown))
            shown = !shown;
    };
    panel("Toolbar", "Ctrl+Alt+U", m_showToolbar);
    panel("Status Bar", "", m_showStatusBar);
    ImGui::Separator();
    panel("Resource Browser", "", m_shell.m_showResources);
    panel("Tweaker", "", m_showTweaker);
    panel("Output Window", "", m_showOutput);
    panel("Editor Window", "", m_showEditor);
    unavailable("Time Line");
    ImGui::Separator();
    if (item("Reset Layout"))
        m_shell.m_resetLayout = true;
    ImGui::SetItemTooltip("Every panel open and back in its place. The layout is saved by itself.");
    if (more())
    {
        if (ImGui::MenuItem("Find a file..."))
        {
            m_shell.m_showResources = true;
            m_findFile = true;
        }
        ImGui::Separator();
        m_shell.drawPanelItems();
        ImGui::Separator();
        m_shell.drawLayoutItems();
        ImGui::EndMenu();
    }
    ImGui::EndMenu();
}

void ClassicLayout::renderMenu()
{
    if (!ImGui::BeginMenu("Render"))
        return;
    EditSession* const s = session();
    const int technique = s && s->editableTerrain().active() ? s->editableTerrain().technique() : -1;
    const struct { const char* label; const char* key; int technique; } modes[] = {
        { "Grid Mode", "Ctrl+F1", 2 }, { "Texture Mode", "Ctrl+F2", 0 }, { "Grid With Texture Mode", "Ctrl+F3", 1 },
        { "Detail Texture Mode", "Ctrl+F4", 3 }, { "Undergrowth Mode", "", 4 }, { "Overgrowth Mode", "", 5 },
        { "Overgrowth ShadowMap Mode", "", 6 }, { "Materialmap Mode", "", 8 }, { "Hemimap Mode", "", 9 },
    };
    for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i)
        if (item(modes[i].label, modes[i].key, technique == modes[i].technique, technique >= 0))
            run("EditorTerrain.technique " + std::to_string(modes[i].technique), "terrain");
    ImGui::Separator();
    unavailable("Object Normal Mode");
    unavailable("Object Lighting Mode");
    if (item("Object Wireframe Mode", "", m_shell.m_wireframe, s != 0))
        m_shell.m_wireframe = !m_shell.m_wireframe;
    ImGui::SetItemTooltip("The whole world drawn as lines, not only the objects.");
    unavailable("Object Color Mode");
    if (submenu("Object Custom Texture Mode", s != 0))
    {
        const std::string shown = EditSession::shownTextureSet();
        if (item("Default", "", shown.empty()))
            run("EditorView.textureSet default", "view");
        for (const std::string& set : s->textureSets())
        {
            std::string label = set;
            label[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(label[0])));
            if (item(label.c_str(), "", shown == set))
                run("EditorView.textureSet " + set, "view");
        }
        ImGui::EndMenu();
    }
    ImGui::Separator();

    static const EditSession::OverlayOptions kNone;
    const EditSession::OverlayOptions& o = s ? s->overlays() : kNone;
    const auto set = [&](const std::string& name, int value) {
        run("EditorView.overlay " + name + " " + std::to_string(value), "overlay");
    };
    const auto overlay = [&](const char* label, const char* name, bool on) {
        if (item(label, "", on, s != 0))
            set(name, on ? 0 : 1);
    };
    // One of several, "Off" first.
    const auto choice = [&](const char* label, const char* name, const char* const* values, int count, int current,
                            const char* area = 0, bool areaOn = false) {
        if (!submenu(label))
            return;
        for (int i = 0; i < count; ++i)
            if (item(values[i], "", current == i, s != 0))
                set(name, i);
        if (area)
        {
            ImGui::Separator();
            overlay("Area", area, areaOn);
        }
        ImGui::EndMenu();
    };
    // A part of the world the renderer draws or leaves out.
    const auto part = [&](const char* label, const std::string& property) {
        const bool on = std::atoi(runConsoleLine(property).output.c_str()) != 0;
        if (item(label, "", on, s != 0))
            run(property + (on ? " 0" : " 1"), "view");
    };
    if (item("Toggle Draw Splines", "", s && s->splinesShown(), s != 0))
        s->setSplinesShown(!s->splinesShown());
    part("Toggle Draw Roads", "renderer.drawRoads");
    const bool finished = s && s->hasFinishedRoads();
    if (item("Toggle Draw Roads Without Spline", "", finished && s->finishedRoadsShown(), finished))
        s->showFinishedRoads(!s->finishedRoadsShown());
    ImGui::Separator();
    part("Toggle Draw Bundle Meshes", "renderer.drawBundledMeshes");
    part("Toggle Draw Static Meshes", "renderer.drawStaticMeshes");
    part("Toggle Draw Undergrowth", "undergrowth.enabled");
    part("Toggle Draw Overgrowth", "renderer.drawOvergrowth");
    part("Toggle Draw Particles", "renderer.drawParticles");
    ImGui::Separator();
    overlay("Draw Control Point Radius", "controlPointRadius", o.controlPointRadius);
    if (submenu("Toggle Draw Gameplay Objects"))
    {
        const bool areas = s && s->combatAreasShown();
        const auto all = [&](int value) {
            static const char* const kKinds[] = { "controlPoints", "connections", "spawnPoints", "spawners", "ambient" };
            for (size_t i = 0; i < sizeof(kKinds) / sizeof(kKinds[0]); ++i)
                set(kKinds[i], value);
            run("EditorView.combatAreas " + std::to_string(value), "combat areas");
        };
        if (item("Off", "", false, s != 0))
            all(0);
        overlay("Control Points", "controlPoints", o.controlPoints);
        overlay("Control Points Connections", "connections", o.connections);
        overlay("Spawn Points", "spawnPoints", o.spawnPoints);
        overlay("Object Spawner", "spawners", o.spawners);
        overlay("Ambient", "ambient", o.ambient);
        if (item("Combat Area", "", areas, s != 0))
            run(areas ? "EditorView.combatAreas 0" : "EditorView.combatAreas 1", "combat areas");
        if (item("On", "", false, s != 0))
            all(1);
        ImGui::EndMenu();
    }
    if (submenu("Draw Capture Routes"))
    {
        static const char* const kRoutes[] = { "Off", "One Route", "All Routes" };
        for (int i = 0; i < 3; ++i)
            if (item(kRoutes[i], "", o.captureRoutes == i, s != 0))
                set("captureRoutes", i);
        ImGui::Separator();
        if (item("Next Route", keys("view.nextCaptureRoute"), false, o.captureRoutes == 1))
            set("captureRoute", s->nextCaptureRoute());
        ImGui::EndMenu();
    }
    ImGui::SetItemTooltip("The order Project Reality's flags are taken in, from their supply group ids. Not in the original editor.");
    if (submenu("Toggle Draw Supply Line"))
    {
        static const char* const kLines[] = { "Off", "Groups", "Team 1", "Team 2" };
        for (int i = 0; i < 4; ++i)
        {
            if (item(kLines[i], "", o.supplyLines == i, s != 0))
                set("supplyLines", i);
            if (i == 1)
                ImGui::SetItemTooltip("With both teams' lines.");
        }
        ImGui::EndMenu();
    }
    ImGui::Separator();
    overlay("Toggle Draw Bounding Spheres", "boundingSpheres", o.boundingSpheres);
    overlay("Toggle Draw Light Sources", "lightSources", o.lightSources);
    static const char* const kSizes[] = { "Off", "Small", "Medium", "Large" };
    choice("Toggle Draw Sound", "soundMarkers", kSizes, 4, o.soundMarkers);
    static const char* const kReaches[] = { "Off", "Selected", "All", "Ambient" };
    choice("Toggle Draw Min Distance", "soundReach", kReaches, 4, o.soundReach, "soundReachOnGround", o.soundReachOnGround);
    part("Toggle Draw Water", "terrain.drawWater");
    ImGui::Separator();
    if (submenu("Toggle Draw Stats/Debug Text"))
    {
        static const char* const kStats[] = { "Render Stats", "Effect Stats", "Animation Debug", "Engine Debug" };
        unavailable(kStats);
        ImGui::EndMenu();
    }
    ImGui::Separator();
    part("Toggle Draw Terrain", "renderer.drawTerrain");
    part("Toggle Draw Sky", "renderer.drawSky");
    part("Toggle Draw Fog", "renderer.drawFog");
    if (submenu("Toggle Draw Surrounding Terrain"))
    {
        const struct { const char* label; int x, z; } sectors[] = {
            { "NorthWest", -1, 1 }, { "North", 0, 1 }, { "NorthEast", 1, 1 }, { "East", 1, 0 },
            { "SouthEast", 1, -1 }, { "South", 0, -1 }, { "SouthWest", -1, -1 }, { "West", -1, 0 },
        };
        const size_t count = sizeof(sectors) / sizeof(sectors[0]);
        const bool terrain = technique >= 0;
        bool any = false;
        for (size_t i = 0; i < count; ++i)
            any = any || (terrain && s->editableTerrain().sectorShown(sectors[i].x, sectors[i].z));
        if (item("Toggle Draw All", "", false, terrain))
            m_shell.panels().terrainPanel().showSurrounding(*s, !any);
        ImGui::Separator();
        for (size_t i = 0; i < count; ++i)
        {
            const bool shown = terrain && s->editableTerrain().sectorShown(sectors[i].x, sectors[i].z);
            if (item((std::string("Toggle Draw ") + sectors[i].label).c_str(), "", shown, terrain))
                run("EditorTerrain.showSector " + std::to_string(sectors[i].x) + " " + std::to_string(sectors[i].z)
                        + (shown ? " 0" : " 1"), "terrain");
        }
        ImGui::EndMenu();
    }
    ImGui::Separator();
    static const char* const kMeshes[] = { "Off", "Decal Mesh", "Physic Mesh", "Soldier Mesh", "AI Mesh" };
    choice("Toggle Draw Collision Meshes", "collisionMeshes", kMeshes, 5, o.collisionMeshes);
    ImGui::Separator();
    unavailable("Post Production");
    ImGui::Separator();
    if (submenu("Hud"))
    {
        const bool hud = m_shell.m_hud && m_shell.m_hud->previewing();
        if (item("Toggle Draw Hud", "", hud, m_shell.m_hud != 0))
            run(hud ? "EditorHud.preview 0" : "EditorHud.preview 1", "hud");
        unavailable("Toggle Draw Reference Cross");
        ImGui::EndMenu();
    }
    ImGui::Separator();
    if (submenu("AI"))
    {
        unavailable("Toggle Draw AI");
        ImGui::Separator();
        unavailable("Toggle Draw Infantry Navmesh");
        unavailable("Toggle Draw Vehicle Navmesh");
        ImGui::EndMenu();
    }
    ImGui::Separator();
    if (submenu("View Distance"))
    {
        if (item("Editor", "", !m_shell.m_levelViewDistance, s != 0))
            m_shell.m_levelViewDistance = false;
        if (item("Level", "", m_shell.m_levelViewDistance, s != 0))
            m_shell.m_levelViewDistance = true;
        ImGui::Separator();
        static const char* const kDistances[] = { "200 m", "500 m", "1000 m", "All" };
        choice("Collision Meshes", "collisionDistance", kDistances, 4, o.collisionDistance);
        ImGui::EndMenu();
    }
    if (more())
    {
        overlay("Water level", "seaLevel", o.seaLevel);
        ImGui::Separator();
        if (item("Pause the renderer", "", m_shell.m_renderPaused, s != 0))
            m_shell.setRenderPaused(!m_shell.m_renderPaused);
        if (item("Render one frame", "", false, s && m_shell.m_renderPaused))
            m_shell.m_renderOneFrame = true;
        m_shell.drawRecordItem();
        ImGui::EndMenu();
    }
    ImGui::EndMenu();
}

void ClassicLayout::cameraMenus()
{
    EditSession* const s = session();
    if (ImGui::BeginMenu("Camera"))
    {
        const bool soldier = playTestActive();
        const struct { const char* label; const char* action; CameraMode mode; } modes[] = {
            { "Normal Mode", "camera.free", CameraMode::Free }, { "Top-Down Mode", "camera.topDown", CameraMode::TopDown },
            { "Orbit", "camera.orbit", CameraMode::Orbit }, { "Snap to Terrain Mode", 0, CameraMode::FollowTerrain },
        };
        for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i)
            if (item(modes[i].label, modes[i].action ? keys(modes[i].action) : std::string(),
                     s && !soldier && s->camera().mode() == modes[i].mode, s != 0))
            {
                if (soldier)
                    run("EditorPlayTest.leave", "camera");
                run("EditorCamera.mode " + std::to_string(static_cast<int>(modes[i].mode)), "camera");
            }
        if (item("Soldier", "Ctrl+F8", soldier, s != 0))
            run(soldier ? "EditorPlayTest.leave" : "EditorPlayTest.soldier", "camera");
        if (more())
        {
            if (ImGui::MenuItem("Vehicle", 0, false, s != 0))
                run("EditorPlayTest.drive", "camera");
            ImGui::SetItemTooltip("The selected object spawner's vehicle.");
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Movement"))
    {
        if (item("Reset Speed", keys("camera.resetSpeed"), false, s != 0))
            run("EditorCamera.resetSpeed", "camera");
        if (item("Reset Position", "", false, s != 0))
            run("EditorCamera.resetPosition", "camera");
        if (s)
            m_shell.drawCameraPositionMenu("Set Position...");
        const struct { const char* label; float factor; } speeds[] = { { "Increase Speed", 1.25f }, { "Decrease Speed", 0.8f } };
        for (size_t i = 0; i < sizeof(speeds) / sizeof(speeds[0]); ++i)
            if (item(speeds[i].label, "Mouse wheel", false, s != 0))
                run("EditorCamera.setSpeed " + formatConsoleFloat(s->camera().speed() * speeds[i].factor), "camera");
        ImGui::Separator();
        if (s)
            m_shell.drawBookmarkMenu("Position Bookmark");
        ImGui::EndMenu();
    }
}

void ClassicLayout::layersMenu()
{
    if (!ImGui::BeginMenu("Layers"))
        return;
    // They work on the layer chosen in the Layers section.
    EditSession* const s = session();
    const bool model = s && s->layerModel().active();
    if (model)
        m_layer = s->layerModel().activeLayer;
    const bool selected = s && !s->selection().empty();
    const std::string number = std::to_string(m_layer);
    const GameplayLayer* const layer = model ? s->layerModel().layer(m_layer) : 0;
    const bool own = layer && m_layer != 1;         // the Default stays as it is
    const bool disabled = layer && layer->disabled; // read before a command below replaces the list
    if (item("Create Layer", "", false, model))
    {
        askLayer(LayerAsk::Name);
        m_sections["Layers"] = m_showEditor = true;
    }
    if (item("Add to Layer", "", false, selected))
        run("EditorSelection.setLayer " + number, "layers");
    if (item("Remove from Layer", "", false, selected))
        run("EditorSelection.setLayer 1", "layers");
    if (item("Select all in Layer", "", false, s != 0))
        run("EditorLayer.select " + number, "layers");
    if (item("Delete", "", false, own))
        askLayer(LayerAsk::Delete, m_layer);
    const bool locked = s && s->isLayerLocked(m_layer);
    if (item("Lock Layer", "", locked, s != 0))
        run((locked ? "EditorLayer.unlock " : "EditorLayer.lock ") + number, "layers");
    if (item("Disable Layer", "", disabled, own))
        run("EditorLayer.disable " + number + (disabled ? " 0" : " 1"), "layers");
    if (more())
    {
        if (ImGui::MenuItem("Names, game modes and what a click can select...", 0, false, s != 0))
            m_shell.setPanelVisible("Layers", true);
        ImGui::EndMenu();
    }
    ImGui::EndMenu();
}

void ClassicLayout::snapMenu()
{
    if (!ImGui::BeginMenu("Snap"))
        return;
    EditSession* const s = session();
    static const EditSession::SnapModes kNone = EditSession::SnapModes();
    const EditSession::SnapModes& snap = s ? s->snapModes() : kNone;
    if (item("Snap To Ground", "", snap.ground, s != 0))
        run(snap.ground ? "EditorSnap.ground 0" : "EditorSnap.ground 1", "snap");
    if (item("Snap To Objects", "", snap.objects, s != 0))
        run(snap.objects ? "EditorSnap.objects 0" : "EditorSnap.objects 1", "snap");
    if (submenu("Snap To Terrain Grid"))
    {
        const char* const steps[] = { "Off", "Terrain Grid", "1/2 Terrain Grid" };
        for (int i = 0; i < 3; ++i)
            if (item(steps[i], "", snap.grid == i, s != 0))
                run("EditorSnap.grid " + std::to_string(i), "snap");
        ImGui::EndMenu();
    }
    ViewportTools* const tools = m_shell.m_tools;
    if (tools && more())
    {
        // This editor's own step for the move and rotate handles.
        bool on = tools->snap();
        float move = tools->moveSnap(), rotate = tools->rotateSnap();
        bool changed = ImGui::MenuItem("Move and rotate in steps", 0, &on);
        ImGui::SetNextItemWidth(110.0f);
        changed = ImGui::DragFloat("Move step", &move, 0.05f, 0.05f, 100.0f, "%.2f m") || changed;
        ImGui::SetNextItemWidth(110.0f);
        changed = ImGui::DragFloat("Rotate step", &rotate, 0.5f, 1.0f, 90.0f, "%.0f deg") || changed;
        if (changed)
            tools->setSnap(on, move, rotate);
        ImGui::EndMenu();
    }
    ImGui::EndMenu();
}

void ClassicLayout::compileMenu()
{
    if (!ImGui::BeginMenu("Compile"))
        return;
    if (submenu("Lightmaps"))
    {
        if (item("Generate Lightmaps...", "", false, levelOpen()))
            m_shell.openLightmaps();
        if (item("Generate Atlas Lightmaps...", "", false, levelOpen()))
            m_shell.openLightmapAtlas();
        if (item("Clean Lightmap Folder", "", false, levelOpen()))
            run("EditorLighting.cleanLightmaps 1", "lighting");
        ImGui::SetItemTooltip("Moves unused object lightmaps into Lightmaps/Objects/Unused; nothing is deleted.");
        ImGui::EndMenu();
    }
    EditSession* const ground = m_shell.m_session;
    const bool rebuild = ground && ground->editableTerrain().compileAll();
    if (item("Rebuild All Ground", "", rebuild, ground && ground->editableTerrain().active()))
        run(rebuild ? "EditorTerrain.rebuildAll 0" : "EditorTerrain.rebuildAll 1", "terrain");
    ImGui::SetItemTooltip("The next save makes the ground the game draws again from the level's heightmap and painted maps, "
                          "for a level another program changed.");
    if (submenu("Envmaps"))
    {
        if (item("Generate Envmaps", "", false, levelOpen()))
            m_shell.panels().generateEnvMaps(*m_shell.m_session);
        unavailable("Create Default Envmaps");
        ImGui::EndMenu();
    }
    ImGui::Separator();
    static const char* const kAtlases[] = { "Generate Particle Atlas", "Generate Decal Atlas", "Generate Overgrowth Atlas" };
    unavailable(kAtlases);
    ImGui::Separator();
    if (item("Make Ground Hemi...", "", false, levelOpen()))
        run("EditorLighting.groundHemi 1024 0/200/0 2048", "lighting");
    ImGui::EndMenu();
}

void ClassicLayout::listShortcuts()
{
    const std::vector<ShortcutAction>& actions = Shortcuts::actions();
    for (size_t i = 0; i < actions.size(); ++i)
        logLine(LogLevel::Info, "%s: %s", actions[i].label, keys(actions[i].id).c_str());
    logLine(LogLevel::Info, "Move tool in the Level Editor: %s", levelToolKeys(LevelTool::Move).c_str());
    logLine(LogLevel::Info, "Rotate tool in the Level Editor: %s", levelToolKeys(LevelTool::Rotate).c_str());
}

void ClassicLayout::toolsMenu()
{
    if (!ImGui::BeginMenu("Tools"))
        return;
    unavailable("Add-in Manager...");
    if (item("Shortcut Manager...", "Ctrl+Alt+D"))
        m_shell.m_showShortcuts = !m_shell.m_showShortcuts;
    ImGui::Separator();
    if (item("ListAllShortcuts", "Ctrl+G"))
        listShortcuts();
    if (item("ListSelectionManager", "", false, levelOpen()))
        run("EditorSelection.info", "selection");
    unavailable("ListImporters");
    if (item("FlushUndoManager", "", false, levelOpen()))
        run("EditorHistory.clear", "history");
    ImGui::Separator();
    if (submenu("Custom Action"))
    {
        m_shell.drawCustomCommandItems();
        ImGui::EndMenu();
    }
    ImGui::Separator();
    if (item("Options"))
        m_shell.m_showOptions = !m_shell.m_showOptions;
    ImGui::EndMenu();
}

void ClassicLayout::lightMenu()
{
    if (!ImGui::BeginMenu("Light"))
        return;
    const bool level = m_shell.m_session && m_shell.m_session->document() && m_shell.m_session->document()->isOpen();
    if (item("Reset to Level Light Settings", "", false, level))
        run("EditorLight.resetToLevel", "light");
    if (item("Save Current Light Settings As Preset", "", false, level))
        m_shell.m_openLightPreset = true;
    if (submenu("LightPreset", level))
    {
        const std::vector<std::string> presets = EditSession::lightPresetNames();
        for (size_t i = 0; i < presets.size(); ++i)
            if (item(presets[i].c_str()))
                run("EditorLight.apply " + presets[i], "light");
        ImGui::EndMenu();
    }
    ImGui::Separator();
    if (submenu("Set Sun(flare) Direction", level))
    {
        const struct { const char* label; const char* command; } directions[] = {
            { "Sun along the view", "EditorLight.sunFromCamera 1" },
            { "Sun towards the camera", "EditorLight.sunFromCamera -1" },
            { "Sun flare along the view", "EditorLight.flareFromCamera 1" },
            { "Sun flare towards the camera", "EditorLight.flareFromCamera -1" },
        };
        for (size_t i = 0; i < sizeof(directions) / sizeof(directions[0]); ++i)
            if (item(directions[i].label))
                run(directions[i].command, "light");
        ImGui::EndMenu();
    }
    if (more())
    {
        if (ImGui::BeginMenu("Another level's light", level))
        {
            const std::vector<std::string> levels = session()->lightLevelNames();
            for (size_t i = 0; i < levels.size(); ++i)
                if (ImGui::MenuItem(levels[i].c_str()))
                    run("EditorLight.applyLevel " + levels[i], "light");
            ImGui::EndMenu();
        }
        ImGui::MenuItem("Lightmap light setups", 0, &m_shell.m_showLightSetups, level);
        ImGui::EndMenu();
    }
    ImGui::EndMenu();
}

void ClassicLayout::modMenu()
{
    if (!ImGui::BeginMenu("Mod"))
        return;
    if (item("Mod Manager...", "", false, levelOpen()))
        m_shell.setPanelVisible("Mod", true);
    unavailable("Package MOD");
    if (more())
    {
        if (ImGui::MenuItem("Package the level for the game...", 0, false, levelOpen()))
            m_shell.openPack();
        ImGui::EndMenu();
    }
    ImGui::EndMenu();
}

void ClassicLayout::helpMenu()
{
    if (!ImGui::BeginMenu("Help"))
        return;
    const std::vector<HelpDocument> documents = helpDocuments(kHelpFolder);
    // Those whose name starts with `group`; the others for "".
    const auto list = [&](const std::string& group) {
        for (size_t i = 0; i < documents.size(); ++i)
        {
            const std::string& label = documents[i].label;
            const size_t colon = label.find(": ");
            if (group.empty() ? colon != std::string::npos : label.compare(0, group.size(), group) != 0)
                continue;
            if (!item(label.substr(group.size()).c_str()))
                continue;
            std::string result;
            const bool opened = openHelpDocument(documents[i], result);
            logLine(opened ? LogLevel::Info : LogLevel::Warning, "help: %s", result.c_str());
        }
    };
    list("");
    if (submenu("Workshop"))
    {
        list("Workshop: ");
        ImGui::EndMenu();
    }
    ImGui::Separator();
    if (submenu("Tutorial"))
    {
        list("Tutorial: ");
        ImGui::EndMenu();
    }
    ImGui::Separator();
    if (item("About BF2Editor..."))
        m_shell.m_showAbout = true;
    if (more())
    {
        ImGui::MenuItem("Retail command catalogue", 0, &m_shell.m_showCatalogue);
        ImGui::EndMenu();
    }
    ImGui::EndMenu();
}

std::vector<ClassicLayout::LevelCommand> ClassicLayout::levelCommands()
{
    EditSession* const s = session();
    const bool open = s != 0;
    const bool selected = s && !s->selection().empty();
    const bool roadTool = s && s->roadToolActive();
    const std::string road = roadTool ? s->roads().roadOnSpline(s->activeSpline()) : std::string();
    const std::string resource = ResourceBrowser::templateOf(m_shell.resources().selected());
    const auto tool = [&](LevelTool wanted) { return [this, wanted] { chooseLevelTool(wanted); }; };
    const auto command = [&](const std::string& line) { return [this, line] { run(line, "level editor"); }; };
    const auto panel = [&](const char* name) { return [this, name] { m_shell.setPanelVisible(name, true); }; };
    const bool box = s && s->overlays().hoverBox;
    return {
        { "AlignObject", selected, command("EditorSelection.align") },
        { "AlignToStamp", selected, command("EditorSelection.alignStamp") },
        { "ApplySpline", !road.empty(), command("EditorRoad.apply " + road) },
        { "CleanLightmapFolder", open, command("EditorLighting.cleanLightmaps 1") },
        { "ConnectRoad", roadTool, [=] { askRoad(RoadAsk::Connect); } },
        { "CopyTransformation", selected, command("EditorSelection.copyTransform") },
        { "CreateRoadTemplate", open && s->roads().isOpen(), [=] { askRoad(RoadAsk::NewTemplate); } },
        { "DefineLevelBrush", open, panel("Bundles and brushes") },
        { "DisconnectRoad", !road.empty(), command("EditorRoad.disconnect") },
        { "GenerateAtlasLightmaps", open, [this] { m_shell.openLightmapAtlas(); } },
        { "GroupObjects", selected, command("EditorSelection.groupNew") },
        { "LastOffsetCopy", s && s->selection().size() == 2, command("EditorClipboard.lastOffsetCopy") },
        { "PasteInPlace", s && s->clipboardSize() != 0 && !s->lastOffsetArmed(), command("EditorClipboard.pasteInPlace") },
        { "PasteTransformation", selected && s->hasCopiedTransform(), command("EditorSelection.pasteTransform") },
        { "RaiseUsingAnchor", selected, command("EditorSelection.raiseByAnchor") },
        { "RePositionObjects", open, command("EditorLevel.repositionObjects") },
        { "RefreshRoads", open, command("EditorRoad.refresh") },
        { "ReloadAllObjects", open, command("EditorLevel.reloadObjects") },
        { "ReloadMinimap", open, [=] { s->reloadMinimap(); } },
        { "ReloadSelectedObjects", selected, command("EditorSelection.reload") },
        { "RenameRoad", !road.empty(), [=] { askRoad(RoadAsk::Rename); } },
        { "ReplaceObjects", selected && !resource.empty(), command("EditorSelection.replace " + resource) },
        { "ResetAnchor", selected, command("EditorSelection.resetAnchor") },
        { "SaveMaterialList", open, command("EditorLevel.saveLists") },
        { "SaveObjectList", open, command("EditorLevel.saveLists") },
        { "SelectAllOfType", selected, [=] { selectSameType(*s); } },
        { "SetAnchorMoveMode", open, command("EditorGizmo.anchorMode 1") },
        { "SetCameraBeforeSpawn", open, command("EditorLevelSettings.spawnCameraFromView") },
        { "SetNormalMoveMode", open, command("EditorGizmo.anchorMode 0") },
        { "SetRotateAroundAnchor", open, command("EditorGizmo.pivot 1") },
        { "SetRotateAroundCenter", open, command("EditorGizmo.pivot 0") },
        { "ShowLevelSettingsDlg", open, panel("Level settings") },
        { "ShowObjectList", open, panel("Objects") },
        { "SnapAllObjects", open, [=] { m_shell.panels().confirmSnapAll(); } },
        { "SnapAnchorToBoundingBox", selected && s->anchorMoveMode(), command("EditorSelection.anchorToBox bottom") },
        { "SnapObjects", selected, [=] { s->runSnapToGround(); } },
        { "ToggleCombatArea", open, tool(LevelTool::CombatArea) },
        { "ToggleDrawSelectionBox", open, command(box ? "EditorView.overlay hoverBox 0" : "EditorView.overlay hoverBox 1") },
        { "ToggleMeasure", open, tool(LevelTool::Measure) },
        { "ToggleMinimap", open, [=] { m_shell.m_showMinimap = !m_shell.m_showMinimap; } },
        { "ToggleMove", open, tool(LevelTool::Move), levelToolKeys(LevelTool::Move) },
        { "TogglePaint", open, tool(LevelTool::Paint) },
        { "ToggleRoad", open, tool(LevelTool::Road) },
        { "ToggleRotate", open, tool(LevelTool::Rotate), levelToolKeys(LevelTool::Rotate) },
        { "ToggleScale", false, 0 },
        { "ToggleSelect", open, tool(LevelTool::Select) },
        { "ToggleSpline", open, [=] { s->setSplinesShown(!s->splinesShown()); } },
        { "UnGroupObjects", selected, command("EditorSelection.ungroup") },
    };
}

void ClassicLayout::levelEditorKeys()
{
    for (const ShortcutAction& action : Shortcuts::actions())
    {
        if (std::strncmp(action.id, kLevelCommand, std::strlen(kLevelCommand)) != 0 || !shortcutPressed(action.id))
            continue;
        for (const LevelCommand& command : levelCommands())
            if (command.enabled && command.action && std::strcmp(command.label, action.label) == 0)
                command.action();
    }
}

void ClassicLayout::commandEntry(const LevelCommand& command, const std::string& keys)
{
    if (!command.action)
        unavailable(command.label);
    else if (item(command.label, keys, false, command.enabled))
        command.action();
}

void ClassicLayout::levelEditorMenu()
{
    if (!ImGui::BeginMenu("LevelEditor"))
        return;
    for (const LevelCommand& command : levelCommands())
        commandEntry(command, command.keys.empty() ? keys((kLevelCommand + std::string(command.label)).c_str()) : command.keys);
    if (session() && more())
    {
        m_shell.panels().newGameplayMenu(ResourceBrowser::templateOf(m_shell.resources().selected()));
        ImGui::EndMenu();
    }
    ImGui::EndMenu();
}

// The original's road entries, with its keys.
void ClassicLayout::roadMenu(EditSession& session)
{
    const int active = session.activeSpline();
    SplineRecord spline;
    const bool insertable = active >= 0 && session.roads().splineRecord(active, spline) && spline.points.size() >= 2;
    const int under = m_menuOnGround ? ViewportTools::splineNear(session, m_menuPoint) : -1;
    const bool open = m_menuOnGround && session.roads().isOpen();
    if (item("Create New Spline", active < 0 ? "Alt+Click" : "", false, open))
    {
        session.setActiveSpline(-1, -1);
        ViewportTools::addSplinePoint(session, m_menuPoint);
    }
    if (active >= 0 && item("Add Control Point", "Alt+Click", false, open))
        ViewportTools::addSplinePoint(session, m_menuPoint);
    if (item("Insert Control Point", "Ctrl+Click", false, m_menuOnGround && insertable))
        ViewportTools::insertSplinePoint(session, m_menuPoint);
    ImGui::Separator();
    const int whole = under >= 0 ? under : active;
    if (item("Select Spline", "Double-click", false, whole >= 0))
        ViewportTools::selectWholeSpline(session, whole);
    if (item("Deselect Spline", "Enter", false, active >= 0))
        session.setActiveSpline(-1, -1);
    ImGui::Separator();
    unavailable("Create Triggerable Path File from Spline");
    ImGui::Separator();
    // The original asks for the object's file; here the objects beside the road templates are the choices.
    if (submenu("Create Intersection", open))
    {
        char at[96];
        std::snprintf(at, sizeof(at), " %.3f/%.3f/%.3f 0/0/0 1", m_menuPoint[0], m_menuPoint[1], m_menuPoint[2]);
        for (const std::string& name : m_shell.resources().roadObjects())
            if (item(name.c_str()))
                run("EditorObject.create " + name + at, "roads");
        ImGui::EndMenu();
    }
}

// The original's three entries; closing and deleting, which it has on keys only, are [CHOSEN, not recovered].
void ClassicLayout::combatAreaMenu(EditSession& session)
{
    const std::string& active = session.activeCombatArea();
    char line[96];
    std::snprintf(line, sizeof(line), "EditorCombatArea.outlineAdd %.3f %.3f", m_menuPoint[0], m_menuPoint[2]);
    if (item("Add Control Point", "Alt+Click", false, m_menuOnGround))
        run(line, "combat area tool");
    ImGui::Separator();
    if (item("Copy Combat Area", "", false, !active.empty()))
        run("EditorCombatArea.copy " + active, "combat area tool");
    if (item("Paste Combat Area", "", false, session.hasCopiedCombatArea()))
        run("EditorCombatArea.paste " + EditSession::freeCombatAreaName(), "combat area tool");
    ImGui::Separator();
    if (item("Close Combat Area", "Enter", false, session.combatOutline().size() >= 3))
        run("EditorCombatArea.outlineClose", "combat area tool");
    if (item("Delete Combat Area", "Delete", false, !active.empty()))
        run("EditorCombatArea.delete " + active, "combat area tool");
}

// The original's entries for a selected spawn point or object spawner.
void ClassicLayout::spawnerEntries(EditSession& session, const std::vector<EditSession::LevelObjectRow>& controlPoints)
{
    dice::hfe::world::IObject* const object = EditSession::object(session.selection().primary());
    if (!object || !object->getTemplate())
        return;
    const std::string name = object->getTemplate()->getName();
    size_t file = 0;
    std::string kind;
    if (!session.document() || !session.document()->templateFile(name, file, kind))
        return;
    const bool spawner = _stricmp(kind.c_str(), "ObjectSpawner") == 0;
    if (!spawner && _stricmp(kind.c_str(), "SpawnPoint") != 0)
        return;
    const std::string label = spawner ? "ObjectSpawner" : "SpawnPoint";
    if (item(("Rename " + label + " [" + name + "]").c_str()))
        m_shell.panels().askRename(name);
    const EditSession::LevelObjectRow* const owner =
        session.nearestOwner(controlPoints, m_menuPoint, static_cast<int>(object->getLayer()));
    if (item(("Reassign " + label + (owner ? " to [" + owner->name + "]" : std::string())).c_str(), "", false,
             m_menuOnGround && owner))
        run("EditorGameplay.reassign " + owner->name, "spawners");
    if (!spawner)
    {
        if (item("Enter Spawn Point"))
            run("EditorCamera.fromSelection", "camera");
    }
    else if (item("Change Vehicle Type..."))
        m_shell.panels().askVehicle(session, name);
    ImGui::Separator();
}

// [CHOSEN]: which moving parts the selected switch moves; the original's way to choose them is not known.
void ClassicLayout::triggerableEntries(EditSession& session)
{
    dice::hfe::world::IObject* const object = EditSession::object(session.selection().primary());
    size_t file = 0;
    std::string kind;
    if (!object || !object->getTemplate() || !session.document()
        || !session.document()->templateFile(object->getTemplate()->getName(), file, kind)
        || _stricmp(kind.c_str(), "Triggerable") != 0)
        return;
    const std::string name = object->getTemplate()->getName();
    if (submenu("Triggerable Targets"))
    {
        for (const std::string& target : session.document()->objects(file).templateNamesOf("TriggerableTarget"))
        {
            const std::vector<std::string> switches = session.switchesOf(target);
            const bool moved = std::find(switches.begin(), switches.end(), name) != switches.end();
            if (item(target.c_str(), "", moved))
                run("EditorGameplay.triggerableTarget " + name + " " + target + (moved ? " 0" : " 1"), "triggerables");
        }
        ImGui::EndMenu();
    }
    if (item("Test Triggerable"))
        run("EditorGameplay.testTriggerable " + name, "triggerables");
    ImGui::Separator();
}

// The supply line from the selected control point to the one right-clicked, for either team.
void ClassicLayout::connectEntries(EditSession& session, const std::vector<EditSession::LevelObjectRow>& controlPoints,
                                   const std::vector<EditSession::SupplyPoint>& supply,
                                   const EditSession::SupplyPoint& selected)
{
    const EditSession::LevelObjectRow* const other =
        m_menuOnGround ? session.nearestOwner(controlPoints, m_menuPoint, selected.layer) : 0;
    if (!other || selected.group < 0 || other->name == selected.name)
        return;
    for (size_t i = 0; i < supply.size(); ++i)
    {
        if (supply[i].name != other->name || supply[i].group < 0 || supply[i].group == selected.group)
            continue;
        if (!submenu(("Connect Supply Line: [" + selected.name + "] with [" + other->name + "]").c_str()))
            return;
        for (int team = 1; team <= 2; ++team)
            if (item(("Team " + std::to_string(team)).c_str()))
                run("EditorGameplay.connectSupply " + std::to_string(team) + " " + std::to_string(selected.group) + " "
                    + std::to_string(supply[i].group), "supply");
        ImGui::EndMenu();
        return;
    }
}

void ClassicLayout::viewportMenu()
{
    EditSession* const s = session();
    if (!s || playTestActive())
        return;
    // With the Paint tool the right button erases, also while no brush is chosen. On a ring of the rotate gizmo it turns.
    if (s->camera().menuClicked() && m_levelTool != LevelTool::Paint
        && (!m_shell.m_tools || m_shell.m_tools->ringUnderMouse(*s) < 0))
    {
        const ImVec2 at = ImGui::GetIO().MouseClickedPos[ImGuiMouseButton_Right];
        std::string detail;
        m_menuOnGround = s->surfaceAt(at.x, at.y, m_menuPoint, detail);
        ImGui::OpenPopup("view menu");
    }
    if (!ImGui::BeginPopup("view menu"))
        return;
    if (s->roadToolActive() || s->combatAreaToolActive())
    {
        if (s->roadToolActive())
            roadMenu(*s);
        else
            combatAreaMenu(*s);
        ImGui::EndPopup();
        return;
    }
    SessionPanels& panels = m_shell.panels();
    const std::string resource = ResourceBrowser::templateOf(m_shell.resources().selected());
    const auto create = [&](const std::string& label, const char* kind) {
        if (item(label.c_str(), "", false, m_menuOnGround))
            panels.askNewGameplay(kind, resource, m_menuPoint);
    };
    // A new effect area belongs to the trigger nearest to it, of a layer it meets.
    const int activeLayer = s->layerModel().active() ? s->layerModel().activeLayer : 1;
    const auto nearest = [&](const std::vector<EditSession::LevelObjectRow>& owners) {
        const EditSession::LevelObjectRow* const found = s->nearestOwner(owners, m_menuPoint, activeLayer);
        return found ? " [" + found->name + "]" : std::string();
    };
    const std::vector<EditSession::LevelObjectRow> controlPoints = s->controlPoints();
    const EditSession::LevelObjectRow* const owner = s->ownerOfNew(controlPoints, m_menuPoint);
    const std::string point = owner ? " [" + owner->name + "]" : std::string();
    create("Create ControlPoint", "ControlPoint");
    ImGui::Separator();
    create("Create SpawnPoint" + point, "SpawnPoint");
    create("Create ObjectSpawner" + point, "ObjectSpawner");
    ImGui::Separator();

    const std::vector<EditSession::SupplyPoint> supply = s->supplyPoints();
    for (size_t i = 0; i < supply.size(); ++i)
    {
        if (supply[i].object == 0 || supply[i].object != s->selection().primary())
            continue;
        if (item("Select All Connected Spawners"))
            run("EditorGameplay.selectSpawners", "spawners");
        ImGui::Separator();
        if (item(("Rename ControlPoint [" + supply[i].name + "]").c_str()))
            panels.askRename(supply[i].name);
        ImGui::Separator();
        const bool grouped = supply[i].group >= 0;
        if (item("Group Controlpoint(s)"))
            run("EditorGameplay.groupControlPoints", "supply");
        if (item("Ungroup Controlpoint(s)", "", false, grouped))
            run("EditorGameplay.ungroupControlPoints", "supply");
        if (item("Disconnect All Supply Lines", "", false, grouped))
            run("EditorGameplay.disconnectSupply " + std::to_string(supply[i].group), "supply");
        connectEntries(*s, controlPoints, supply, supply[i]);
        ImGui::Separator();
        break;
    }

    spawnerEntries(*s, controlPoints);
    triggerableEntries(*s);
    if (EditSession::propertiesOf(EditSession::object(s->selection().primary())).isTarget)
    {
        if (item("Set Secondary POSITION"))
            run("EditorSelection.setProperty absolutePositionSecondary here", "triggerables");
        if (item("Set Secondary ROTATION"))
            run("EditorSelection.setProperty rotationSecondary here", "triggerables");
        ImGui::Separator();
    }

    if (submenu("Duplicate Layer"))
    {
        const std::vector<GameplayLayer>& layers = s->layerModel().layers();
        for (size_t i = 0; i < layers.size(); ++i)
            if (item(("Duplicate layer [" + layers[i].name + "]").c_str(), "", false, layers[i].id != s->layerModel().activeLayer))
                run("EditorLayer.duplicate " + std::to_string(layers[i].id), "layers");
        ImGui::EndMenu();
    }
    ImGui::Separator();
    create("Create AmbientTrigger", "Trigger");
    create("Create AmbientEffect" + nearest(s->levelObjectsOf("Trigger", "triggerid")), "AmbientEffectArea");
    create("Create Stand Alone AmbientEffect", "StandAloneEffectArea");
    if (item("Create AmbientSound"))
        m_shell.setPanelVisible("Sounds", true);
    dice::hfe::world::IObject* const chosen = EditSession::object(s->selection().primary());
    if (chosen && chosen->getTemplate() && chosen->getTemplate()->getClassID() == dice::hfe::world::CID_TriggerTemplate
        && item("Trigger Ambient Effect"))
        run("EditorEffect.trigger", "effects");
    ImGui::Separator();
    create("Create Triggerable", "Triggerable");
    create("Create TriggerableTarget", "TriggerableTarget");
    ImGui::Separator();
    if (submenu("Object Bundles"))
    {
        const std::vector<std::string> bundles = s->library().bundleNames();
        for (size_t i = 0; i < bundles.size(); ++i)
            if (item(bundles[i].c_str(), "", false, m_menuOnGround))
            {
                char at[96];
                std::snprintf(at, sizeof(at), " %.3f/%.3f/%.3f 0", m_menuPoint[0], m_menuPoint[1], m_menuPoint[2]);
                run("EditorBundle.place " + bundles[i] + at, "bundle");
            }
        ImGui::EndMenu();
    }
    const bool selected = !s->selection().empty();
    if (item("Save Object Bundle", "", false, s->selection().size() >= 2))
        m_shell.setPanelVisible("Bundles and brushes", true);
    ImGui::Separator();
    if (item("Group Objects", "", false, selected))
        run("EditorSelection.groupNew", "group");
    if (item("Ungroup Objects", "", false, selected))
        run("EditorSelection.ungroup", "group");
    if (selected)
    {
        ImGui::Separator();
        if (item("Copy Transformation"))
            run("EditorSelection.copyTransform", "transformation");
        if (item("Paste Transformation", "", false, s->hasCopiedTransform()))
            run("EditorSelection.pasteTransform", "transformation");
    }
    ImGui::EndPopup();
}

std::vector<ClassicLayout::LevelCommand> ClassicLayout::terrainCommands()
{
    EditSession* const s = session();
    const bool open = s != 0;
    const bool paint = s && s->editableTerrain().active();
    const std::string mode = s ? terrainPaintModeName(s->terrainBrush().paintMode) : "";
    const HistoryEntry* const last = s ? s->history().nextUndo() : 0;
    const bool heights = last && last->undoScript.compare(0, 25, "EditorTerrain.applyChange") == 0;
    const auto tool = [&](TerrainTool wanted) { return [this, wanted] { chooseTerrainTool(wanted); }; };
    const auto command = [&](const std::string& line) { return [this, line] { run(line, "terrain"); }; };
    const auto picked = [&](const char* filter, const char* line) { return [=] { runOnPicked(filter, line); }; };
    const auto paintMode = [&](TerrainPaintMode wanted) { return [=] { s->terrainBrush().paintMode = wanted; }; };
    return {
        { "AddColorMap", paint, picked(kTargaFilter, "EditorTerrain.importColorMap ") },
        { "ClearEditable", paint, command("EditorTerrain.clearEdits " + mode) },
        { "GenerateLowDetailmaps", paint, command("terrain.generateLowDetailmaps") },
        { "ImportColorMap", paint, command("EditorTerrain.importColorMap -") },
        { "ImportSurroundingTerrain", open, picked("Raw heightmaps (*.raw)\0*.raw\0", "EditorTerrain.importSurrounding ") },
        { "MergeEditableAndStatic", paint, command("EditorTerrain.merge " + mode) },
        { "ResetMarker", false, 0 },
        { "SetColorMode", open, [this] { m_showColorTextures = true; } },
        { "SetDetailMode", open, [this] { m_showColorTextures = false; } },
        { "SetLevel", open, tool(TerrainTool::Level) },
        { "SetLowDetailTexture", paint, picked(kDdsFilter, "EditorTerrain.lowDetailTexture ") },
        { "SetModify", open, tool(TerrainTool::Modify) },
        { "SetOvergrowth", open, tool(TerrainTool::Overgrowth) },
        { "SetPaintModeBoth", open, paintMode(TerrainPaintMode::Both) },
        { "SetPaintModeColor", open, paintMode(TerrainPaintMode::Color) },
        { "SetPaintModeDetail", open, paintMode(TerrainPaintMode::Detail) },
        { "SetPlatform", open, tool(TerrainTool::Platform) },
        { "SetRandom", open, tool(TerrainTool::Random) },
        { "SetSmooth", open, tool(TerrainTool::Smooth) },
        { "SetTexture", open, tool(TerrainTool::Texture) },
        { "SetUndergrowth", open, tool(TerrainTool::Undergrowth) },
        { "SetWater", false, 0 },
        { "SmoothEdges", open, command("EditorTerrain.smoothEdges 32 0.5 2") },     // the original's values
        { "ToggleMinimapNavigator", false, 0 },
        { "UndoModifyTerrain", heights, command("EditorHistory.undo") },
    };
}

void ClassicLayout::terrainEditorMenu()
{
    if (!ImGui::BeginMenu("TerrainEditor"))
        return;
    for (const LevelCommand& command : terrainCommands())
        commandEntry(command, command.keys);
    if (levelOpen() && more())
    {
        if (item("Generate Overgrowth"))
            run("EditorTerrain.generateOvergrowth", "terrain");
        if (item("All terrain settings..."))
            m_shell.setPanelVisible("Terrain", true);
        ImGui::EndMenu();
    }
    ImGui::EndMenu();
}

} // namespace bf2editor
