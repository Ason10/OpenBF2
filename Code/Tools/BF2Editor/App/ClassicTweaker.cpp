// Code/Tools/BF2Editor/App/ClassicTweaker.cpp - the original layout's TweakerBar: every property of the selected
// object, road, road template, ground layer or level in one list, edited in place; see ClassicLayout.h. The original
// builds its list from the console's own description of each property (Console.getActiveMethods, getCategory,
// getArgumentTypes), and so does this one. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/ClassicLayout.h"

#include "App/ClassicList.h"
#include "App/EditSession.h"
#include "App/EditableTerrain.h"
#include "App/LevelDocument.h"
#include "App/LevelSettings.h"
#include "App/ObjectTemplatePanel.h"
#include "App/PropertyPickers.h"
#include "App/ShortcutKeys.h"
#include "App/TexturePalette.h"
#include "Framework/EditorConsole.h"
#include "Framework/EditorLog.h"

#include "Game/Objects/IObject.h"
#include "Game/Objects/IObjectTemplate.h"
#include "Geom/ITerrainEditable.h"

#include "imgui.h"
#include "imgui_internal.h"     // GetActiveID

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <sstream>

using dice::hfe::world::IObject;

namespace bf2editor
{

namespace
{

// What a value cell edits.
enum class Kind
{
    Text,
    Number,
    Numbers,        // a/b[/c[/d]]: shown whole, edited in the rows it opens into, one a number
    Check,
    Color,          // r/g/b in 0..1
    Color255,       // r/g/b in 0..255
    Choice          // one of ObjectTemplatePanel::choicesOf
};

// "maxTesselatedError" -> "MaxTesselatedError", as the original shows a console name.
std::string shownName(std::string name)
{
    if (!name.empty())
        name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
    return name;
}

std::string quoted(const std::string& text)
{
    return text.find_first_of(" \t") == std::string::npos ? text : "\"" + text + "\"";
}

std::vector<std::string> numbersOf(const std::string& value)
{
    std::vector<std::string> parts(1);
    for (size_t i = 0; i < value.size(); ++i)
        if (value[i] == '/')
            parts.push_back(std::string());
        else
            parts.back() += value[i];
    return parts;
}

bool isNumber(const std::string& text)
{
    char* end = 0;
    std::strtod(text.c_str(), &end);
    return !text.empty() && end && !*end;
}

Kind kindOf(const std::string& type, const std::string& property, const std::string& value)
{
    if (type == "bool")
        return Kind::Check;
    if (type == "Vec2" || type == "Vec3" || type == "Vec4")
    {
        std::string name = property;
        for (size_t i = 0; i < name.size(); ++i)
            name[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(name[i])));
        const std::vector<std::string> parts = numbersOf(value);
        bool unit = parts.size() == 3 && name.find("color") != std::string::npos;
        for (size_t i = 0; i < parts.size(); ++i)
            unit = unit && std::atof(parts[i].c_str()) >= 0.0 && std::atof(parts[i].c_str()) <= 1.0;
        return unit ? Kind::Color : Kind::Numbers;
    }
    if (type == "int" || type == "unsigned int" || type == "U32" || type == "long" || type == "float")
        return Kind::Number;
    return ObjectTemplatePanel::choicesOf(property) ? Kind::Choice : Kind::Text;
}

// The text field of a value: true when it was changed and left (Enter or a click elsewhere; Escape puts it back).
bool textCell(const std::string& value, float width, std::string& typed)
{
    char buffer[512];
    std::snprintf(buffer, sizeof(buffer), "%s", value.c_str());
    ImGui::SetNextItemWidth(width);
    // White while it is typed in.
    const bool typing = ImGui::GetActiveID() == ImGui::GetID("##value");
    ImGui::PushStyleColor(ImGuiCol_FrameBg, typing ? IM_COL32_WHITE : IM_COL32(0, 0, 0, 0));
    ImGui::InputText("##value", buffer, sizeof(buffer), ImGuiInputTextFlags_AutoSelectAll);
    ImGui::PopStyleColor();
    typed = buffer;
    return ImGui::IsItemDeactivatedAfterEdit() && typed != value;
}

// A colour's swatch, which opens Windows' own colour dialog as the original did; true when a colour was chosen there.
bool colorCell(const std::string& value, float scale, std::string& typed)
{
    static COLORREF custom[16] = {};
    const std::vector<std::string> parts = numbersOf(value);
    int color[3] = { 0, 0, 0 };
    for (size_t i = 0; i < 3 && i < parts.size(); ++i)
        color[i] = std::min(std::max(static_cast<int>(std::atof(parts[i].c_str()) * 255.0 / scale + 0.5), 0), 255);
    const ImVec4 shown(color[0] / 255.0f, color[1] / 255.0f, color[2] / 255.0f, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    const bool pressed = ImGui::ColorButton("##color", shown, ImGuiColorEditFlags_NoAlpha | ImGuiColorEditFlags_NoTooltip,
                                            ImVec2(15.0f, 15.0f));
    ImGui::PopStyleVar();
    if (!pressed)
        return false;
    CHOOSECOLORA dialog = {};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = static_cast<HWND>(ImGui::GetMainViewport()->PlatformHandleRaw);
    dialog.rgbResult = RGB(color[0], color[1], color[2]);
    dialog.lpCustColors = custom;
    dialog.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (!ChooseColorA(&dialog) || dialog.rgbResult == RGB(color[0], color[1], color[2]))
        return false;
    const float part = scale / 255.0f;
    char text[96];
    std::snprintf(text, sizeof(text), "%.4g/%.4g/%.4g", GetRValue(dialog.rgbResult) * part,
                  GetGValue(dialog.rgbResult) * part, GetBValue(dialog.rgbResult) * part);
    typed = text;
    return true;
}

// The list: groups of rows, a name and a value to a row.
class Grid
{
public:
    // `subject` names what is edited: a value being typed never lands on the next object.
    Grid(EditSession& session, const std::string& subject) : m_session(session), m_subject(subject) {}

    void begin()
    {
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(1.0f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
        m_list.begin("values", true);
    }

    void end()
    {
        closeGroup();
        m_list.end();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
    }

    // A group's header row; its rows are wanted when true. `id` keeps the group open or closed from one object to the
    // next.
    bool group(const std::string& title, const char* id, bool openAtFirst)
    {
        closeGroup();
        m_groupOpen = m_list.branch(id, title, RetailIcons::Small::Documents, false, true, openAtFirst);
        return m_groupOpen;
    }

    // A group inside the open group; closeSubgroup() after its rows when true.
    bool subgroup(const std::string& title) { return m_list.branch(title.c_str(), title, RetailIcons::Small::Documents); }
    void closeSubgroup() { m_list.close(); }

    bool visible() const { return m_list.visible(); }

    // One property; true when the user gave it a new value, in `typed`. `key` is the property's console name.
    bool row(const std::string& key, const std::string& value, Kind kind, std::string& typed, bool readOnly = false)
    {
        return row(shownName(key), key, value, kind, typed, readOnly);
    }

    bool row(const std::string& label, const std::string& key, const std::string& value, Kind kind, std::string& typed,
             bool readOnly = false)
    {
        const std::vector<std::string> parts = numbersOf(value);
        const bool grouped = kind == Kind::Numbers && parts.size() > 1;
        const std::string id = key + "|" + label;
        bool open = false;
        if (grouped)
            open = m_list.branch(id.c_str(), label, RetailIcons::Small::Document);
        else
            m_list.leaf(id.c_str(), label, RetailIcons::Small::Document);
        bool changed = cell(id, key, value, kind, typed, readOnly || grouped);
        if (!open)
            return changed;
        static const char* const kNames[] = { "X", "Y", "Z", "W" };
        for (size_t i = 0; i < parts.size() && i < 4; ++i)
        {
            m_list.leaf(kNames[i], kNames[i], RetailIcons::Small::Document);
            std::string part;
            if (cell(id + kNames[i], key, parts[i], Kind::Number, part, readOnly))
            {
                typed.clear();
                for (size_t k = 0; k < parts.size(); ++k)
                    typed += (k ? "/" : "") + (k == i ? part : parts[k]);
                changed = true;
            }
        }
        m_list.close();
        return changed;
    }

    // A property the original has and this editor cannot edit yet.
    void unavailable(const char* label)
    {
        m_list.leaf(label, label, RetailIcons::Small::Document);
        if (!m_list.value())
            return;
        ImGui::TextDisabled("-");
        ImGui::SetItemTooltip("Not available yet.");
        m_list.endValue();
    }

private:
    void closeGroup()
    {
        if (m_groupOpen)
            m_list.close();
        m_groupOpen = false;
    }

    bool cell(const std::string& id, const std::string& key, const std::string& value, Kind kind, std::string& typed,
              bool readOnly)
    {
        if (!m_list.value())
            return false;
        bool changed = false;
        if (readOnly && kind != Kind::Check && kind != Kind::Color && kind != Kind::Color255)
        {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(value.c_str());
        }
        else
        {
            ImGui::PushID(m_subject.c_str());
            ImGui::PushID(id.c_str());
            ImGui::BeginDisabled(readOnly);
            changed = field(key, value, kind, typed) && !readOnly;
            ImGui::EndDisabled();
            ImGui::PopID();
            ImGui::PopID();
        }
        m_list.endValue();
        return changed;
    }

    bool field(const std::string& key, const std::string& value, Kind kind, std::string& typed)
    {
        if (kind == Kind::Check)
        {
            // A small square, green when it is on.
            const bool on = std::atoi(value.c_str()) != 0;
            const float side = 11.0f, height = ImGui::GetFrameHeight();
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const bool clicked = ImGui::InvisibleButton("##value", ImVec2(side, height));
            const ImVec2 corner(at.x, at.y + (height - side) * 0.5f), opposite(at.x + side, corner.y + side);
            ImGui::GetWindowDrawList()->AddRectFilled(corner, opposite, on ? IM_COL32(169, 192, 172, 255) : IM_COL32_WHITE);
            ImGui::GetWindowDrawList()->AddRect(corner, opposite, IM_COL32(51, 51, 53, 255));
            typed = on ? "0" : "1";
            return clicked;
        }
        if (kind == Kind::Color || kind == Kind::Color255)
            return colorCell(value, kind == Kind::Color ? 1.0f : 255.0f, typed);
        if (kind == Kind::Choice)
        {
            bool chosen = false;
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::BeginCombo("##value", value.c_str()))
            {
                for (const char* const* choice = ObjectTemplatePanel::choicesOf(key); choice && *choice; ++choice)
                    if (ImGui::Selectable(*choice, _stricmp(*choice, value.c_str()) == 0))
                    {
                        typed = *choice;
                        chosen = typed != value;
                    }
                ImGui::EndCombo();
            }
            return chosen;
        }
        const bool palette = TexturePalette::serves(key);
        const bool picker = kind == Kind::Text && PropertyPickers::serves(key);
        bool changed = textCell(value, palette || picker ? -26.0f : -1.0f, typed);
        if (changed && (kind == Kind::Number || kind == Kind::Numbers))
        {
            const std::vector<std::string> parts = numbersOf(typed);
            for (size_t i = 0; i < parts.size(); ++i)
                changed = changed && isNumber(parts[i]);
            changed = changed && parts.size() == numbersOf(value).size();
            if (!changed)
            {
                const std::string refused = shownName(key) + " stays " + value + ": '" + typed + "' is not "
                                          + (kind == Kind::Number ? "a number" : "numbers like " + value)
                                          + (typed.find(',') == std::string::npos ? "" : " (decimals take a point)");
                logLine(LogLevel::Warning, "tweaker: %s", refused.c_str());
                announce(refused);
            }
        }
        if (palette || picker)
        {
            ImGui::SameLine();
            std::string picked;
            if (palette ? TexturePalette::button("pick", key, value, picked)
                        : PropertyPickers::button("pick", key, value, m_session, picked))
            {
                typed = picked;
                changed = true;
            }
        }
        return changed;
    }

    EditSession& m_session;
    std::string  m_subject;
    ClassicList  m_list;
    bool         m_groupOpen = false;
};

std::string pairText(const float v[2])
{
    return formatConsoleFloat(v[0] + 0.0f) + "/" + formatConsoleFloat(v[1] + 0.0f);     // + 0.0f: no "-0"
}

std::string tripleText(const float v[3])
{
    return pairText(v) + "/" + formatConsoleFloat(v[2] + 0.0f);
}

// "2048.000000" -> "2048", and the same for numbers with / between them.
std::string plainNumbers(const std::string& text)
{
    std::string out;
    for (const std::string& number : numbersOf(text))
        out += (out.empty() ? "" : "/") + formatConsoleFloat(static_cast<float>(std::atof(number.c_str())) + 0.0f);
    return out;
}

// What of a level setting one of the original's rows shows.
enum Part
{
    Whole,
    OnOff,
    ColorOf,        // the first three of its four numbers
    AlphaOf,        // the fourth
    PlaceOf,        // a camera's position
    DirectionOf,    // and its direction
    HemiPosition,   // the second word of the hemi map
    HemiSize,       // the third
    HemiAltitude    // the fourth
};

// The original's rows for the level, in its order. `key`: the level setting (App/LevelSettings); 0 for the terrain's height.
struct LevelRow
{
    const char* group;
    const char* label;
    const char* key;
    int         part;
};
const LevelRow kLevelRows[] = {
    { "LevelSettings", "DefaultPosition", "spawnCamera", PlaceOf },
    { "LevelSettings", "DefaultDirection", "spawnCamera", DirectionOf },
    { "LevelSettings", "ViewDistance", "viewDistance", Whole },
    { "LevelSettings", "TerrainHeight", 0, Whole },
    { "LevelSettings", "CustomTextureSuffix", "textureSuffix", Whole },
    { "LevelSettings", "GlobalStaticMeshLodDistanceScale", "lod.staticMesh", Whole },
    { "LevelSettings", "GlobalBundleMeshLodDistanceScale", "lod.bundleMesh", Whole },
    { "LevelSettings", "GlobalSkinnedMeshLodDistanceScale", "lod.skinnedMesh", Whole },
    { "LevelSettings", "IsNightMap", "nightMap", OnOff },
    { "LightSettings", "FogColor", "fog.color", Whole },
    { "LightSettings", "FogRange", "fog.range", Whole },
    { "LightSettings", "SunColor", "light.sun", Whole },
    { "LightSettings", "SunSpecColor", "light.sunSpecular", Whole },
    { "LightSettings", "SkyColor", "light.sky", Whole },
    { "LightSettings", "AmbientColor", "light.ambient", Whole },
    { "LightSettings", "TerrainSunColor", "light.terrainSun", Whole },
    { "LightSettings", "TerrainSkyColor", "light.terrainSky", Whole },
    { "LightSettings", "StaticSunColor", "light.staticSun", Whole },
    { "LightSettings", "StaticSkyColor", "light.staticSky", Whole },
    { "LightSettings", "StaticSpecularColor", "light.staticSpecular", Whole },
    { "LightSettings", "SinglePointColor", "light.singlePoint", Whole },
    { "LightSettings", "DefaultEffectLightAffectionFactor", "light.effectAffection", Whole },
    { "LightSettings", "EffectSunColor", "light.effectSun", Whole },
    { "LightSettings", "EffectShadowColor", "light.effectShadow", Whole },
    { "LightSettings", "SunDirection", "light.sunDirection", Whole },
    { "LightSettings", "HemiLerpBias", "light.hemiLerpBias", Whole },
    { "LightSettings", "HemiMapSize", "hemiMap", HemiSize },
    { "LightSettings", "HemiMapPosition", "hemiMap", HemiPosition },
    { "LightSettings", "HemiMapShadowAltitude", "hemiMap", HemiAltitude },
    { "LightSettings", "SunIsEnabled", "light.sunEnabled", OnOff },
    { "LightSettings", "SkyRotation", "sky.rotation", Whole },
    { "LightSettings", "FadeCloudsDistances", "sky.cloudFade", Whole },
    { "LightSettings", "HasCloudLayer", "sky.cloudLayer", OnOff },
    { "LightSettings", "ScrollDirection", "sky.scroll", Whole },
    { "LightSettings", "CloudTexture", "sky.cloudTexture", Whole },
    { "LightSettings", "HasCloudLayer2", "sky.cloudLayer2", OnOff },
    { "LightSettings", "ScrollDirection2", "sky.scroll2", Whole },
    { "LightSettings", "CloudTexture2", "sky.cloudTexture2", Whole },
    { "LightSettings", "SkyTexture", "sky.texture", Whole },
    { "LightSettings", "CloudLerpFactors", "sky.cloudLerp", Whole },
    { "LightSettings", "FlareTexture", "sky.flareTexture", Whole },
    { "LightSettings", "FlareDirection", "sky.flareDirection", Whole },
    { "LightSettings", "TreeAmbientColor", "light.treeAmbient", Whole },
    { "LightSettings", "TreeSunColor", "light.treeSun", Whole },
    { "LightSettings", "TreeSkyColor", "light.treeSky", Whole },
    { "WaterSettings", "WaterScroll", "water.scroll", Whole },
    { "WaterSettings", "WaterAnimSpeed", "water.animSpeed", Whole },
    { "WaterSettings", "WaterNormalMap", "water.normalMap", Whole },
    { "WaterSettings", "WaterFogColor", "water.fogColor", Whole },
    { "WaterSettings", "WaterFogRange", "water.fogRange", Whole },
    { "WaterSettings", "WaterColor", "water.color", Whole },
    { "WaterSettings", "WaterSpecularColor", "water.specular", ColorOf },
    { "WaterSettings", "WaterSpecularAlpha", "water.specular", AlphaOf },
    { "WaterSettings", "WaterSpecularPower", "water.specularPower", Whole },
};
const size_t kLevelRowCount = sizeof(kLevelRows) / sizeof(kLevelRows[0]);

// The rows under Gameplay Settings: "General", and one pair for each number of players.
const LevelRow kGameplayRows[] = {
    { "General", "DefaultTimeToNextAIWave", "aiWave", Whole },
    { "General", "TicketLossAtEndPerMin", "ticketLossAtEnd", Whole },
    { "General", "TicketLossPerMinTeam1", "ticketLoss.team1", Whole },
    { "General", "TicketLossPerMinTeam2", "ticketLoss.team2", Whole },
};
const char kTicketsKey[] = "tickets";       // "tickets64.team1"

// The original's rows for the lightmap light setup, in its order.
const struct { const char* label; const char* setting; } kSetupRows[] = {
    { "GILightsBaseDir", "GILightsBaseDir" }, { "GILightsIntensity", "GILightsIntensity" },
    { "GILightsShadowIntensity", "GILightsShadowIntensity" }, { "GILightsFov", "GILightsFov" },
    { "GILightsViewDistance", "GILightsViewDistance" }, { "GIFillIntensity", "skyWhite" },
    { "NumberOfGILights", "numberOfGILights" }, { "UseGITopLight", "UseGITopLight" },
    { "GITopLightIntensity", "GITopLightIntensity" }, { "SunLightShadowIntensity", "sunLightShadowIntensity" },
    { "SunLightFov", "sunLightFov" }, { "SunLightIntensity", "sunLightIntensity" },
};

// Whether the original shows the setting in one of its own rows.
bool inOriginal(const std::string& key)
{
    for (size_t i = 0; i < kLevelRowCount; ++i)
        if (kLevelRows[i].key && key == kLevelRows[i].key)
            return true;
    for (size_t i = 0; i < sizeof(kGameplayRows) / sizeof(kGameplayRows[0]); ++i)
        if (key == kGameplayRows[i].key)
            return true;
    return key == "water.sunIntensity" || key.compare(0, sizeof(kTicketsKey) - 1, kTicketsKey) == 0;
}

} // namespace

void ClassicLayout::drawTweak(EditSession& session)
{
    // A road picked in the view shows its settings, as one picked in Resources.
    const int spline = session.activeSpline();
    if (spline != m_seenSpline)
    {
        m_seenSpline = spline;
        if (!session.roads().roadOnSpline(spline).empty())
        {
            m_target = Target::Road;
            m_showRoad = true;
        }
    }
    const unsigned object = session.selection().primary();
    if (object != m_seenObject)
    {
        m_seenObject = object;
        if (object && m_target == Target::GameplaySettings)
            m_target = Target::Selection;
    }
    if (m_module == Module::Terrain)
        switch (m_target)
        {
        case Target::GroundGeneral:
        case Target::GroundLayer:
            tweakGround(session);
            break;
        case Target::UndergrowthGeneral:
        case Target::UndergrowthMaterial:
        case Target::UndergrowthType:
            tweakUndergrowth(session);
            break;
        case Target::OvergrowthGeneral:
        case Target::OvergrowthType:
            tweakOvergrowth(session);
            break;
        case Target::OvergrowthShadow:
        {
            Grid grid(session, "overgrowthShadow");
            std::string typed;
            grid.begin();
            if (grid.group("Default", "overgrowth", true)
                && grid.row("ShadowMapColor", "shade", std::to_string(session.terrainBrush().overgrowthShade), Kind::Number, typed))
                run("EditorTerrain.brush shadow " + typed, "overgrowth");
            grid.end();
            break;
        }
        default:
            break;
        }
    else if (m_target == Target::GameplaySettings)
        tweakGameplay(session);
    else if (m_levelTool != LevelTool::Road)
        tweakSelection(session);
    else if (m_target == Target::Road && !session.roads().roadOnSpline(spline).empty())
        tweakRoad(session);
    else
        tweakRoadTemplate(session);
}

void ClassicLayout::tweakSelection(EditSession& session)
{
    const unsigned id = session.selection().primary();
    IObject* const object = EditSession::object(id);
    const std::string name = object && object->getTemplate() ? object->getTemplate()->getName() : std::string();
    Grid grid(session, std::to_string(id));
    grid.begin();
    if (object)
    {
        // A control point, spawner, trigger and the like has all of its rows in one group.
        const ObjectProperties p = EditSession::propertiesOf(object);
        const std::string set = "EditorSelection.setProperty ";
        const auto flag = [](bool on) { return std::string(on ? "1" : "0"); };
        const bool gameplay = session.markerKind(object) != EditSession::MarkerNone;
        std::string typed;
        if (grid.group("Default", "object", true))
        {
            const dice::hfe::Mat4 transform = object->getAbsoluteTransformation();
            const dice::hfe::Vec3 angles = EditSession::rotationOf(transform);
            const float position[3] = { transform.m[12], transform.m[13], transform.m[14] };
            const float rotation[3] = { angles.x, angles.y, angles.z };
            const auto property = [&](const char* key, const std::string& value, Kind kind) {
                if (grid.row(key, value, kind, typed))
                    run(set + key + " " + typed, "tweaker");
            };
            const auto fixed = [&](const char* key, const std::string& value, Kind kind) { grid.row(key, value, kind, typed, true); };
            const auto secondary = [&](const char* key, const dice::hfe::Vec3& v) {
                const float parts[3] = { v.x, v.y, v.z };
                fixed(key, tripleText(parts), Kind::Numbers);
            };
            const unsigned flags = object->getFlags();
            // A spawner belongs to the control point its object names, not its template.
            if (p.isSpawner)
                property("controlPointId", std::to_string(p.controlPointId), Kind::Number);
            else if (gameplay)
                tweakTemplate(session, name, grid, TemplateRows::ControlPointId);
            if (grid.row("absolutePosition", tripleText(position), Kind::Numbers, typed))
                run("EditorSelection.setPosition " + typed, "tweaker");
            if (!gameplay)
            {
                secondary("absolutePositionSecondary", object->getAbsolutePositionSecondary());
                property("isOvergrowth", flag(p.isOvergrowth), Kind::Check);
                property("notInAI", flag(p.notInAI), Kind::Check);
                property("disableChildren", flag(p.disableChildren), Kind::Check);
            }
            if (grid.row("layer", std::to_string(static_cast<int>(object->getLayer())), Kind::Number, typed))
                run("EditorSelection.setLayer " + typed, "tweaker");
            if (gameplay)
                tweakTemplate(session, name, grid, TemplateRows::Others);
            else
            {
                property("group", std::to_string(p.group), Kind::Number);
                if (grid.row("rotation", tripleText(rotation), Kind::Numbers, typed))
                    run("EditorSelection.setRotation " + typed, "tweaker");
                secondary("rotationSecondary", object->getRotationSecondary());
                LevelDocument::RecordRef record;
                fixed("isVisible", flag((flags & IObject::OFIsVisible) != 0), Kind::Check);
                fixed("hasUpdate", flag((flags & IObject::OFHasUpdates) != 0), Kind::Check);
                fixed("hasCollision", flag((flags & IObject::OFHasCollision) != 0), Kind::Check);
                fixed("isInGrid", flag((flags & IObject::OFHasGrid) != 0), Kind::Check);
                fixed("isSaveable", flag(session.document() && session.document()->recordOf(id, record)), Kind::Check);
            }
        }
        if (!gameplay && grid.group("Geometry [Component]", "geometry", true))
        {
            int shown = 0, count = 0;
            if (!VisibleShapes::subGeometry(object, shown, count))
                grid.unavailable("SubGeometry");
            else if (grid.row("SubGeometry", "subGeometry", std::to_string(shown), Kind::Number, typed))
                VisibleShapes::showSubGeometry(object, std::atoi(typed.c_str()));
            if (!p.hasLightmapFlag)
                grid.unavailable("GenerateLightmapForThisInstance");
            else if (grid.row("GenerateLightmapForThisInstance", "generateLightmap", flag(p.generateLightmap), Kind::Check, typed))
                run(set + "generateLightmap " + typed, "tweaker");
        }
        // [CHOSEN]: what the original changed in its Object editor.
        if (!gameplay && !name.empty() && grid.group("Other properties", "other", false))
        {
            if (grid.row("lightSourceMask", std::to_string(p.lightSourceMask), Kind::Number, typed))
                run(set + "lightSourceMask " + typed, "tweaker");
            tweakTemplate(session, name, grid, TemplateRows::Grouped);
        }
    }
    grid.end();
}

template <class List>
void ClassicLayout::tweakTemplate(EditSession& session, const std::string& name, List& grid, TemplateRows rows)
{
    // Asked for again after every change, undo and redo included.
    const unsigned revision = session.history().revision();
    if (m_templateShown != name || m_templateRevision != revision)
    {
        m_templateShown = name;
        m_templateRevision = revision;
        m_templateProperties = session.templateProperties(name, m_templateReadOnly);
    }
    size_t file = 0;
    std::string className;
    const bool levels = session.document() && session.document()->templateFile(name, file, className);
    const std::string set = (levels ? "EditorTemplate.set " : "EditorObjectTemplate.set ") + name + " ";
    std::string line;       // run after the list: it changes what is being drawn
    for (size_t i = 0; i < m_templateProperties.size();)
    {
        const std::string group = m_templateProperties[i].group;
        const bool grouped = rows == TemplateRows::Grouped;
        const bool open = !grouped || grid.subgroup(group);
        for (; i < m_templateProperties.size() && m_templateProperties[i].group == group; ++i)
        {
            const EditSession::TemplateProperty& p = m_templateProperties[i];
            std::string typed;
            const bool ownId = _stricmp(p.name.c_str(), "controlPointId") == 0;
            if (!grouped && ownId != (rows == TemplateRows::ControlPointId))
                continue;
            // A spawner's vehicles of all teams in one text; setting it changes that of no team. Change Vehicle Type sets them.
            if (levels && _stricmp(p.name.c_str(), "objectTemplate") == 0)
                continue;
            if (open && grid.row(shownName(p.label), p.name, p.value, kindOf(p.type, p.name, p.value), typed, m_templateReadOnly))
                line = set + p.name + " " + (levels ? "\"" + p.index + typed + "\"" : quoted(typed));
        }
        if (grouped && open)
            grid.closeSubgroup();
    }
    if (!line.empty())
        run(line, "tweaker");
}

void ClassicLayout::tweakGround(EditSession& session)
{
    const EditableTerrain& editable = session.editableTerrain();
    if (!editable.active())
    {
        ImGui::TextWrapped("The editable terrain is not open, so there are no ground properties to change.");
        return;
    }
    const GroundProperties& ground = editable.ground();
    const bool general = m_target == Target::GroundGeneral;
    const int layer = general ? -1 : m_groundLayer;
    const std::string set = "EditorGround.set " + std::to_string(layer) + " ";
    Grid grid(session, "ground" + std::to_string(layer));
    grid.begin();
    if (grid.group("Default", "ground", true))
    {
        std::string value, typed;
        if (general)
        {
            const std::vector<std::string>& settings = GroundProperties::miscSettings();
            for (size_t i = 0; i < settings.size(); ++i)
            {
                ground.getMisc(settings[i], value);
                const Kind kind = numbersOf(value).size() > 1 ? Kind::Numbers : Kind::Number;
                if (grid.row(settings[i], value, kind, typed))
                    run(set + settings[i] + " " + typed, "tweaker");
            }
        }
        else
        {
            const struct { const char* label; const char* setting; Kind kind; } rows[] = {
                { "DetailTexture", "detailTexture", Kind::Text }, { "ColorTexture", "colorTexture", Kind::Text },
                { "Color", "color", Kind::Color255 }, { "Material", "material", Kind::Text },
                { "TopTiling", "topTiling", Kind::Number }, { "SideTiling", "sideTiling", Kind::Numbers },
                { "Yoffset", "yOffset", Kind::Number }, { "PlaneMap", "planeMap", Kind::Number },
                { "ColorTiling", "colorTiling", Kind::Numbers }, { "LowDetailType", "lowDetailType", Kind::Number },
                { "EnvMap", "envMap", Kind::Check },
            };
            for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); ++i)
            {
                ground.getLayer(layer, rows[i].setting, value);
                if (grid.row(rows[i].label, rows[i].setting, value, rows[i].kind, typed))
                    run(set + rows[i].setting + " \"" + typed + "\"", "tweaker");
            }
        }
    }
    grid.end();
}

void ClassicLayout::tweakUndergrowth(EditSession& session)
{
    const UndergrowthConfig* const config = session.undergrowthConfig();
    if (!config)
        return;
    const std::string id = std::to_string(m_growthMaterial);
    const UndergrowthMaterial* material = 0;
    for (size_t i = 0; i < config->materials.size(); ++i)
        if (config->materials[i].id == m_growthMaterial)
            material = &config->materials[i];
    const UndergrowthType* type = 0;
    for (size_t i = 0; material && i < material->types.size(); ++i)
        if (material->types[i].name == m_growthType)
            type = &material->types[i];
    std::string line, typed;       // the line runs after the list: it changes what is being drawn
    Grid grid(session, "undergrowth" + id + m_growthType);
    grid.begin();
    if (grid.group("Default", "undergrowth", true))
    {
        if (m_target == Target::UndergrowthGeneral)
        {
            static const char* const kRows[] = { "ViewDistance", "ViewDistanceFadeScale", "ViewDistanceHeightScale",
                                                 "ViewDistanceHeight2Scale", "ViewDistanceStreamingScale", "PatchSubdivide",
                                                 "SwayScale", "SwayScaleDiff", "SwaySpeed", "SwaySpeedDiff", "LightingScale",
                                                 "AlphaRef" };
            for (size_t i = 0; i < sizeof(kRows) / sizeof(kRows[0]); ++i)
            {
                const auto setting = std::find_if(config->settings.begin(), config->settings.end(),
                                                  [&](const std::pair<std::string, float>& s) { return s.first == kRows[i]; });
                if (setting == config->settings.end())
                    grid.unavailable(kRows[i]);
                else if (grid.row(kRows[i], formatConsoleFloat(setting->second), Kind::Number, typed))
                    line = "EditorUndergrowth.setting " + setting->first + " " + typed;
            }
        }
        else if (m_target == Target::UndergrowthMaterial && material)
        {
            if (grid.row("GeneralHeight", formatConsoleFloat(material->generalHeight), Kind::Number, typed))
                line = "EditorUndergrowth.materialHeight " + id + " " + typed;
        }
        else if (m_target == Target::UndergrowthType && type)
        {
            const struct { const char* label; const char* key; std::string value; Kind kind; const char* picker; } rows[] = {
                { "Mesh", "mesh", type->mesh, Kind::Text, "undergrowth mesh" },
                { "Texture", "texture", type->texture, Kind::Text, "undergrowth texture" },
                { "CrossSize", "crossSize", pairText(type->crossSize), Kind::Numbers },
                { "RandomSizeScale", "randomSizeScale", pairText(type->randomSizeScale), Kind::Numbers },
                { "Density", "density", formatConsoleFloat(type->density), Kind::Number },
                { "Variation", "variation", formatConsoleFloat(type->variation), Kind::Number },
                { "Skew", "skew", type->skew ? "1" : "0", Kind::Check },
                { "TerrainColorScale", "terrainColorScale", formatConsoleFloat(type->terrainColorScale), Kind::Number },
                { "SwayScale", "typeSwayScale", formatConsoleFloat(type->typeSwayScale), Kind::Number },
            };
            for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); ++i)
                if (grid.row(rows[i].label, rows[i].picker ? rows[i].picker : rows[i].label, rows[i].value, rows[i].kind, typed))
                    line = "EditorUndergrowth.type " + id + " " + type->name + " " + rows[i].key + " " + (typed.empty() ? "-" : typed);
        }
    }
    grid.end();
    if (!line.empty())
        run(line, "undergrowth");
}

// Each change grows the plants again.
void ClassicLayout::tweakOvergrowth(EditSession& session)
{
    const OvergrowthScript& script = session.overgrowth();
    const OvergrowthMaterial* const material = script.material(m_growthMaterial);
    const OvergrowthType* type = 0;
    for (size_t i = 0; material && i < material->types.size(); ++i)
        if (material->types[i].name == m_growthType)
            type = &material->types[i];
    static const char* const kGeneral[] = { "ViewDistance", "ViewDistanceScale", "CloseDistPercentage" };
    static const char* const kType[] = { "Geometry", "Density", "NormalScale", "RotationScale", "MinRadiusToSame",
                                         "MinRadiusToOthers", "RandomScale" };
    std::string line, typed;       // the line runs after the list: it changes what is being drawn
    Grid grid(session, "overgrowth" + std::to_string(m_growthMaterial) + m_growthType);
    grid.begin();
    if (grid.group("Default", "overgrowth", true))
    {
        // A value the level's file does not have is shown empty and stays as the game has it.
        const auto edited = [&](const OvergrowthValues& values, const char* name) {
            const bool geometry = std::strcmp(name, "Geometry") == 0;
            const std::string value = overgrowthValue(values, name);
            return grid.row(name, geometry ? "overgrowth geometry" : name, value, geometry ? Kind::Text : Kind::Number, typed,
                            value.empty());
        };
        if (m_target == Target::OvergrowthGeneral)
            for (size_t i = 0; i < sizeof(kGeneral) / sizeof(kGeneral[0]); ++i)
            {
                if (edited(script.settings, kGeneral[i]))
                    line = std::string("EditorOvergrowth.set ") + kGeneral[i] + " " + typed;
            }
        else if (type)
            for (size_t i = 0; i < sizeof(kType) / sizeof(kType[0]); ++i)
            {
                if (edited(type->values, kType[i]))
                    line = "EditorOvergrowth.type " + std::to_string(m_growthMaterial) + " " + type->name + " " + kType[i]
                         + " " + typed;
            }
    }
    grid.end();
    if (!line.empty())
        run(line, "overgrowth");
}

void ClassicLayout::tweakRoad(EditSession& session)
{
    RoadRecord road;
    if (!session.roads().roadRecord(session.roads().roadOnSpline(session.activeSpline()), road))
        return;
    const struct { const char* key; std::string value; Kind kind; } rows[] = {
        { "textureScaleOffset", pairText(road.textureScaleOffset), Kind::Numbers },
        { "persistance", formatConsoleFloat(road.persistence), Kind::Number },
        { "range", pairText(road.range), Kind::Numbers },
        { "octaves", std::to_string(road.octaves), Kind::Number },
        { "prio", std::to_string(road.priority), Kind::Number },
        { "fadeDistAtStartLeft", pairText(road.fadeStartLeft), Kind::Numbers },
        { "fadeDistAtStartRight", pairText(road.fadeStartRight), Kind::Numbers },
        { "fadeDistAtEndLeft", pairText(road.fadeEndLeft), Kind::Numbers },
        { "fadeDistAtEndRight", pairText(road.fadeEndRight), Kind::Numbers },
    };
    Grid grid(session, road.name);
    std::string typed;
    grid.begin();
    if (grid.group("Road [" + road.name + "]", "road", true))
        for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); ++i)
            if (grid.row(rows[i].key, rows[i].value, rows[i].kind, typed))
                run("EditorRoad.set " + road.name + " " + rows[i].key + " " + typed, "tweaker");
    grid.end();
}

void ClassicLayout::tweakRoadTemplate(EditSession& session)
{
    RoadTemplateRecord t;
    if (!session.roads().templateRecord(session.activeRoadTemplate(), t))
        return;
    const std::string set = "EditorRoad.templateSet " + t.name + " ";
    Grid grid(session, t.name);
    std::string typed;
    grid.begin();
    if (m_target == Target::RoadTexture)
    {
        // One of the template's two textures, its rows under the template in Resources.
        const std::string n = std::to_string(m_roadTexture);
        const struct { const char* key; std::string value; Kind kind; } rows[] = {
            { "texture", t.textures[m_roadTexture], Kind::Text },
            { "mirror", t.mirror[m_roadTexture] ? "1" : "0", Kind::Check },
            { "scale", pairText(t.scale[m_roadTexture]), Kind::Numbers },
        };
        if (grid.group("Texture " + std::to_string(m_roadTexture + 1) + " [" + t.name + "]", "texture", true))
            for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); ++i)
                if (grid.row(rows[i].key, rows[i].value, rows[i].kind, typed))
                    run(set + rows[i].key + n + " \"" + typed + "\"", "tweaker");
    }
    else if (grid.group("RoadTemplate [" + t.name + "]", "template", true))
    {
        const struct { const char* key; std::string value; Kind kind; } rows[] = {
            { "width", formatConsoleFloat(t.width), Kind::Number },
            { "maxTesselatedError", formatConsoleFloat(t.maxTesselatedError), Kind::Number },
            { "blendFactor", formatConsoleFloat(t.blendFactor), Kind::Number },
            { "fadeOffDistance", pairText(t.fadeOffDistance), Kind::Numbers },
            { "prio", std::to_string(t.priority), Kind::Number },
            { "material", t.material, Kind::Text },
        };
        for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); ++i)
            if (grid.row(rows[i].key, rows[i].value, rows[i].kind, typed))
                run(set + rows[i].key + " \"" + typed + "\"", "tweaker");
    }
    grid.end();
}

template <class List>
void ClassicLayout::tweakSetting(EditSession& session, List& grid, const char* label, const SettingSpec& spec, int part,
                                 std::string& line)
{
    Kind kind = Kind::Text;
    switch (spec.kind)
    {
    case SettingKind::Integer:  kind = part == OnOff ? Kind::Check : Kind::Number; break;
    case SettingKind::Number:   kind = Kind::Number; break;
    case SettingKind::Numbers:  kind = part == ColorOf ? Kind::Color : part == AlphaOf ? Kind::Number : Kind::Numbers; break;
    case SettingKind::Color:    kind = Kind::Color; break;
    case SettingKind::Color255: kind = Kind::Color255; break;
    case SettingKind::Camera:   kind = part == Whole ? Kind::Text : Kind::Numbers; break;
    default: break;
    }
    std::string value, typed, ignored;
    // A setting the level does not have yet takes its first value as text.
    const bool known = session.levelSetting(spec.key, value, ignored) && !value.empty();
    if (spec.kind == SettingKind::HemiMap)
    {
        // Three rows share the setting, a word each. Without the level's line there is no texture to go with them.
        std::istringstream text(value);
        std::vector<std::string> parts{ std::istream_iterator<std::string>(text), std::istream_iterator<std::string>() };
        const size_t at = part == HemiPosition ? 1 : part == HemiSize ? 2 : 3;
        if (parts.size() == 3)
            parts.push_back("500");      // what the command takes for a missing altitude
        if (!known || at >= parts.size())
            grid.unavailable(label);
        else if (grid.row(label, spec.key, plainNumbers(parts[at]), part == HemiPosition ? Kind::Numbers : Kind::Number, typed))
        {
            parts[at] = typed;
            line = "EditorLevelSettings.set " + std::string(spec.key) + " \"" + parts[0] + " " + parts[1] + " " + parts[2] + " "
                 + parts[3] + "\"";
        }
        return;
    }
    if (!known && kind != Kind::Check)
        kind = Kind::Text;
    if (!known && spec.live && EditSession::engineHasSetting(spec))
    {
        const ConsoleLineResult now = runConsoleLine(spec.command);
        value = now.failed ? std::string() : now.output;
    }
    // Two rows share the setting: this one is the text before or after `last`.
    const size_t last = value.rfind(spec.kind == SettingKind::Camera ? ' ' : '/');
    const bool split = known && part != Whole && part != OnOff && last != std::string::npos;
    const bool first = part == ColorOf || part == PlaceOf;
    const std::string shown = !split ? value : first ? value.substr(0, last) : value.substr(last + 1);
    if (!grid.row(label, spec.key, shown, kind, typed))
        return;
    if (split)
        typed = first ? typed + value.substr(last) : value.substr(0, last + 1) + typed;
    line = "EditorLevelSettings.set " + std::string(spec.key) + " \"" + typed + "\"";
}

void ClassicLayout::tweakGameplay(EditSession& session)
{
    const std::string size = std::to_string(m_gameplaySize);
    std::string line;
    Grid grid(session, "gameplay" + size);
    grid.begin();
    if (grid.group("Default", "gameplay", true))
    {
        if (m_gameplaySize == 0)
            for (size_t i = 0; i < sizeof(kGameplayRows) / sizeof(kGameplayRows[0]); ++i)
                tweakSetting(session, grid, kGameplayRows[i].label, *findLevelSetting(kGameplayRows[i].key), Whole, line);
        else
            for (int team = 1; team <= 2; ++team)
            {
                const std::string number = std::to_string(team);
                const SettingSpec* const spec = findLevelSetting(kTicketsKey + size + ".team" + number);
                if (spec)
                    tweakSetting(session, grid, ("DefaultNumberOfTicketsTeam" + number).c_str(), *spec, Whole, line);
            }
    }
    grid.end();
    if (!line.empty())
        run(line, "tweaker");
}

void ClassicLayout::lightmapModeMenu(EditSession& session)
{
    if (!ImGui::BeginPopupContextItem("lightmap mode"))
        return;
    const bool objects = session.lightSetupMode() == 0;
    if (item(objects ? "Switch To Terrain Mode" : "Switch To Object Mode"))
        run(objects ? "EditorLighting.lightSetupMode terrain" : "EditorLighting.lightSetupMode object", "lightmap settings");
    if (item(objects ? "Save Object Mode" : "Save Terrain Mode"))
        run("EditorLighting.lightSetupSave", "lightmap settings");
    ImGui::EndPopup();
}

void ClassicLayout::tweakLevel(EditSession& session)
{
    std::string line;       // run after the list: it changes what is being drawn
    std::string typed;
    Grid grid(session, "level");
    grid.begin();
    for (size_t i = 0; i < kLevelRowCount;)
    {
        const char* const group = kLevelRows[i].group;
        const bool open = grid.group(group, group, i == 0);
        if (grid.visible())
            lightmapModeMenu(session);
        float sea = 0.0f;
        if (open && std::strcmp(group, "WaterSettings") == 0 && session.terrain().seaLevel(sea)
            && grid.row("SeaWaterLevel", "seaLevel", formatConsoleFloat(sea), Kind::Number, typed))
            line = "EditorTerrain.seaLevel " + typed;
        for (; i < kLevelRowCount && std::strcmp(group, kLevelRows[i].group) == 0; ++i)
        {
            const SettingSpec* const spec = kLevelRows[i].key ? findLevelSetting(kLevelRows[i].key) : 0;
            if (open && spec)
                tweakSetting(session, grid, kLevelRows[i].label, *spec, kLevelRows[i].part, line);
            else if (open && grid.row(kLevelRows[i].label, "terrainHeight", formatConsoleFloat(session.terrain().heightRange()),
                                      Kind::Number, typed))
                line = "EditorTerrain.heightRange " + typed;
        }
        const dice::hfe::geom::ITerrainEditable* const terrain = session.editableTerrain().editable();
        if (open && terrain && std::strcmp(group, "WaterSettings") == 0)
            grid.row("TerrainWaterColor", "terrainWaterColor", tripleText(&terrain->getTerrainWaterColor().x), Kind::Color,
                     typed, true);
    }
    const LightSetup* const setup = session.lightSetup();
    const char* const mode = session.lightSetupMode() == 0 ? "LightmapSettings [ObjectMode]" : "LightmapSettings [TerrainMode]";
    const bool lightmap = setup && grid.group(mode, "lightmap", false);
    if (setup && grid.visible())
        lightmapModeMenu(session);
    if (lightmap)
    {
        for (size_t i = 0; i < sizeof(kSetupRows) / sizeof(kSetupRows[0]); ++i)
        {
            std::string value;
            if (!setup->get(kSetupRows[i].setting, value))
            {
                grid.unavailable(kSetupRows[i].label);
                continue;
            }
            const Kind kind = std::strcmp(kSetupRows[i].label, "UseGITopLight") == 0 ? Kind::Check
                            : numbersOf(value).size() > 1 ? Kind::Numbers : Kind::Number;
            if (grid.row(kSetupRows[i].label, kSetupRows[i].setting, value, kind, typed))
                line = std::string("EditorLighting.lightSetupSet ") + kSetupRows[i].setting + " " + typed;
        }
        tweakSetting(session, grid, "WaterSunIntensity", *findLevelSetting("water.sunIntensity"), Whole, line);
    }
    // [CHOSEN]: the settings the original kept in its Level Settings dialog.
    if (grid.group("Other settings", "other", false))
    {
        const std::vector<SettingSpec>& specs = levelSettingSpecs();
        for (size_t i = 0; i < specs.size(); ++i)
            if (!inOriginal(specs[i].key))
                tweakSetting(session, grid, specs[i].label, specs[i], Whole, line);
    }
    grid.end();
    if (!line.empty())
        run(line, "tweaker");
}
} // namespace bf2editor
