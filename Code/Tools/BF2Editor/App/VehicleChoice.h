// The list an object spawner's vehicles are chosen from, with a search field and a box for each team. Drawn inside the
// dialog that asks for it.
#ifndef BF2EDITOR_APP_VEHICLECHOICE_H
#define BF2EDITOR_APP_VEHICLECHOICE_H

#include "Framework/EditorConfig.h"

#include <string>
#include <vector>

namespace bf2editor
{

class EditSession;

class VehicleChoice
{
public:
    // Reads the list again: the mod's own pairs (ObjectSpawnerDef.con) whose templates are loaded, then every vehicle.
    // Nothing is chosen at first; `team1` and `team2` tell which boxes are ticked.
    void open(EditSession& session, bool team1, bool team2);
    // True on a double click on a vehicle.
    bool draw();
    // Whether a vehicle and at least one team are chosen.
    bool chosen() const { return m_chosen >= 0 && (m_team[0] || m_team[1]); }
    // The chosen entry's name, a pair's own or the vehicle's; empty without one.
    std::string name() const { return chosen() ? m_entries[static_cast<size_t>(m_chosen)].name : std::string(); }
    // The two arguments EditorGameplay.spawnerVehicles takes: "<team 1> <team 2>", "-" for a team that is not chosen.
    std::string arguments() const;

private:
    struct Entry
    {
        std::string name;
        std::string label;
        std::string vehicle[2];     // for team 1 and team 2
    };

    std::vector<Entry> m_entries;
    int                m_chosen = -1;
    bool               m_team[2] = { true, true };
    char               m_filter[96] = "";
};

} // namespace bf2editor

#endif // BF2EDITOR_APP_VEHICLECHOICE_H
