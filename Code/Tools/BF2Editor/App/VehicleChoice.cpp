// Code/Tools/BF2Editor/App/VehicleChoice.cpp - see VehicleChoice.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/VehicleChoice.h"

#include "App/EditSession.h"

#include "Scene/Object/ObjectTypes/Base/ObjectTemplateManager.h"

#include "imgui.h"

namespace bf2editor
{

void VehicleChoice::open(EditSession& session, bool team1, bool team2)
{
    m_entries.clear();
    m_chosen = -1;
    m_team[0] = team1;
    m_team[1] = team2;
    m_filter[0] = 0;
    const std::vector<SpawnerPreset>& pairs = session.levelEditorLists().spawnerPresets();
    for (size_t i = 0; i < pairs.size(); ++i)
    {
        if (!dice::hfe::world::objectTemplateManager->getTemplate(pairs[i].team1)
            || !dice::hfe::world::objectTemplateManager->getTemplate(pairs[i].team2))
            continue;
        Entry entry;
        entry.name = pairs[i].name;
        entry.label = entry.name + "  (" + pairs[i].team1 + " / " + pairs[i].team2 + ")";
        entry.vehicle[0] = pairs[i].team1;
        entry.vehicle[1] = pairs[i].team2;
        m_entries.push_back(entry);
    }
    const std::vector<std::string> vehicles = EditSession::vehicleTemplates();
    for (size_t i = 0; i < vehicles.size(); ++i)
    {
        Entry entry;
        entry.name = entry.label = entry.vehicle[0] = entry.vehicle[1] = vehicles[i];
        m_entries.push_back(entry);
    }
}

bool VehicleChoice::draw()
{
    ImGui::SetNextItemWidth(420.0f);
    ImGui::InputTextWithHint("##vehicle filter", "Search", m_filter, sizeof(m_filter));
    ImGuiTextFilter filter(m_filter);
    bool accepted = false;
    ImGui::BeginChild("vehicles", ImVec2(420.0f, 260.0f), ImGuiChildFlags_Borders);
    for (size_t i = 0; i < m_entries.size(); ++i)
    {
        if (!filter.PassFilter(m_entries[i].label.c_str()))
            continue;
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::Selectable(m_entries[i].label.c_str(), m_chosen == static_cast<int>(i), ImGuiSelectableFlags_AllowDoubleClick))
        {
            m_chosen = static_cast<int>(i);
            accepted = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("For");
    ImGui::SameLine();
    ImGui::Checkbox("Team 1", &m_team[0]);
    ImGui::SameLine();
    ImGui::Checkbox("Team 2", &m_team[1]);
    return accepted && chosen();
}

std::string VehicleChoice::arguments() const
{
    std::string text;
    for (int team = 0; team < 2; ++team)
        text += (team ? " " : "") + (chosen() && m_team[team] ? m_entries[static_cast<size_t>(m_chosen)].vehicle[team] : std::string("-"));
    return text;
}

} // namespace bf2editor
