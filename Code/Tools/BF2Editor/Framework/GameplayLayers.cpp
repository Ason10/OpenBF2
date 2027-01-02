// Code/Tools/BF2Editor/Framework/GameplayLayers.cpp - see GameplayLayers.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "Framework/GameplayLayers.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

namespace bf2editor
{

namespace
{

const char kSpawnerBanner[] = "rem ********** Object Spawner **********";
const char kSpawnPointBanner[] = "rem ********** Spawn Points **********";
const char kControlPointBanner[] = "rem ********** Control Points **********";
const char kHost[] = "if v_arg1 == host";
const char kEndIf[] = "endIf";

std::string lower(std::string text)
{
    for (size_t i = 0; i < text.size(); ++i)
        if (text[i] >= 'A' && text[i] <= 'Z')
            text[i] = static_cast<char>(text[i] - 'A' + 'a');
    return text;
}

std::string trimmed(const std::string& text)
{
    const size_t begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos)
        return std::string();
    return text.substr(begin, text.find_last_not_of(" \t\r\n") - begin + 1);
}

bool blank(const std::string& line)
{
    return trimmed(line).empty();
}

std::vector<std::string> wordsOf(const std::string& text)
{
    std::vector<std::string> words;
    size_t i = 0;
    while (i < text.size())
    {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t'))
            ++i;
        size_t j = i;
        while (j < text.size() && text[j] != ' ' && text[j] != '\t')
            ++j;
        if (j > i)
            words.push_back(text.substr(i, j - i));
        i = j;
    }
    return words;
}

// "rem [<kind>: <name>]" -> name ("" when the line is no such banner).
std::string bannerName(const std::string& line, const char* kind)
{
    const std::string text = trimmed(line);
    const std::string head = std::string("rem [") + kind + ": ";
    if (text.size() <= head.size() + 1 || _strnicmp(text.c_str(), head.c_str(), head.size()) != 0 || text[text.size() - 1] != ']')
        return std::string();
    return text.substr(head.size(), text.size() - head.size() - 1);
}

std::string unquoted(const std::string& value)
{
    if (value.size() >= 2 && value[0] == '"' && value[value.size() - 1] == '"')
        return value.substr(1, value.size() - 2);
    return value;
}

int layerOf(const std::vector<std::string>& lines, bool area)
{
    const char* key = area ? "CombatArea.layer" : "Object.layer";
    for (size_t i = 0; i < lines.size(); ++i)
    {
        const std::vector<std::string> words = wordsOf(lines[i]);
        if (words.size() >= 2 && _stricmp(words[0].c_str(), key) == 0)
            return std::atoi(words[1].c_str());
    }
    return 1;
}

std::string bucketName(const std::string& mode, const std::string& players)
{
    return mode + " " + players;
}

} // namespace

// Filters and Layer.con

GameplayFilters GameplayFilters::defaults()
{
    GameplayFilters f;
    const char* const modes[6][2] = { { "gpm_cq", "Conquest" }, { "gpm_sl", "SupplyLine" }, { "gpm_coop", "Coop" },
                                      { "sp1", "SP1" }, { "sp2", "SP2" }, { "sp3", "SP3" } };
    for (int i = 0; i < 6; ++i)
        f.addMode(modes[i][0], modes[i][1]);
    f.addPlayers("16");
    f.addPlayers("32");
    f.addPlayers("64");
    return f;
}

void GameplayFilters::addMode(const std::string& id, const std::string& label)
{
    for (size_t i = 0; i < modes.size(); ++i)
        if (_stricmp(modes[i].c_str(), id.c_str()) == 0)
            return;
    modes.push_back(id);
    modeLabels.push_back(label.empty() ? id : label);
}

void GameplayFilters::addPlayers(const std::string& count)
{
    if (std::find(players.begin(), players.end(), count) == players.end())
        players.push_back(count);
}

bool GameplayFilters::parse(const std::string& text)
{
    GameplayFilters f;
    size_t start = 0;
    while (start < text.size())
    {
        size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        const std::vector<std::string> words = wordsOf(trimmed(text.substr(start, end - start)));
        start = end + 1;
        if (words.size() >= 2 && _stricmp(words[0].c_str(), "LayerManager.CreateDefaultFilter") == 0)
        {
            std::string label;
            for (size_t i = 2; i < words.size(); ++i)
                label += (i > 2 ? " " : "") + words[i];
            f.addMode(unquoted(words[1]), unquoted(label));
        }
        else if (words.size() >= 2 && _stricmp(words[0].c_str(), "LayerManager.CreateDefaultPlayerFilter") == 0)
            f.addPlayers(unquoted(words[1]));
    }
    if (f.modes.empty() && f.players.empty())
        return false;
    *this = f;
    return true;
}

bool GameplayLayer::takes(const std::string& mode, const std::string& count) const
{
    bool modeHit = false, playersHit = false;
    for (size_t i = 0; i < modes.size() && !modeHit; ++i)
        modeHit = _stricmp(modes[i].c_str(), mode.c_str()) == 0;
    for (size_t i = 0; i < players.size() && !playersHit; ++i)
        playersHit = players[i] == count;
    return modeHit && playersHit;
}

bool parseLayerFile(const std::string& text, std::vector<GameplayLayer>& layers, std::string& error)
{
    layers.clear();
    GameplayLayer* current = 0;
    size_t start = 0;
    int lineNumber = 0;
    while (start < text.size())
    {
        size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        const std::string line = trimmed(text.substr(start, end - start));
        start = end + 1;
        ++lineNumber;
        if (line.empty() || _strnicmp(line.c_str(), "rem", 3) == 0)
            continue;
        // AddUserLayer takes a quoted name with spaces: the words after it.
        if (_strnicmp(line.c_str(), "LayerManager.AddUserLayer", 25) == 0)
        {
            const size_t open = line.find('"');
            const size_t close = open == std::string::npos ? std::string::npos : line.find('"', open + 1);
            const std::vector<std::string> rest = wordsOf(close == std::string::npos ? std::string() : line.substr(close + 1));
            if (close == std::string::npos || rest.size() < 3)
            {
                char text2[96];
                std::snprintf(text2, sizeof(text2), "Layer.con line %d: AddUserLayer \"<name>\" <mask> <id> <visible> <no filters>",
                              lineNumber);
                error = text2;
                return false;
            }
            GameplayLayer layer;
            layer.name = line.substr(open + 1, close - open - 1);
            layer.id = std::atoi(rest[1].c_str());
            layer.visible = rest[2] != "0";
            layers.push_back(layer);
            current = &layers.back();
            continue;
        }
        const std::vector<std::string> words = wordsOf(line);
        if (!current || words.size() < 2)
            continue;       // the retail loader skips what it cannot place
        if (_stricmp(words[0].c_str(), "LayerManager.SetLocked") == 0)
            current->locked = words[1] != "0";
        else if (_stricmp(words[0].c_str(), "LayerManager.SetDisabled") == 0)
            current->disabled = words[1] != "0";
        else if (_stricmp(words[0].c_str(), "LayerManager.AddGameModeFilter") == 0)
            current->modes.push_back(unquoted(words[1]));
        else if (_stricmp(words[0].c_str(), "LayerManager.AddPlayerFilter") == 0)
            current->players.push_back(unquoted(words[1]));
    }
    return true;
}

std::string renderLayerFile(const std::vector<GameplayLayer>& layers)
{
    std::vector<const GameplayLayer*> ordered;
    for (size_t i = 0; i < layers.size(); ++i)
        if (layers[i].id != 1)
            ordered.push_back(&layers[i]);
    std::sort(ordered.begin(), ordered.end(), [](const GameplayLayer* a, const GameplayLayer* b) { return a->id < b->id; });
    std::string out;
    for (size_t i = 0; i < ordered.size(); ++i)
    {
        const GameplayLayer& l = *ordered[i];
        char head[160];
        out += "rem ******** " + l.name + " ********\r\n";
        std::snprintf(head, sizeof(head), " %u %d %d 1\r\n", 1u << (l.id & 31), l.id, l.visible ? 1 : 0);
        out += "LayerManager.AddUserLayer \"" + l.name + "\"" + head;
        out += std::string("LayerManager.SetLocked ") + (l.locked ? "1" : "0") + "\r\n";
        out += std::string("LayerManager.SetDisabled ") + (l.disabled ? "1" : "0") + "\r\n";
        for (size_t k = 0; k < l.modes.size(); ++k)
            out += "LayerManager.AddGameModeFilter \"" + l.modes[k] + "\"\r\n";
        for (size_t k = 0; k < l.players.size(); ++k)
            out += "LayerManager.AddPlayerFilter \"" + l.players[k] + "\"\r\n";
        out += "\r\n";
    }
    return out;
}

// The gameplay file

const char* gameplaySectionBanner(const std::string& className)
{
    const std::string name = lower(className);
    return name == "objectspawner" ? kSpawnerBanner : name == "spawnpoint" ? kSpawnPointBanner
         : name == "controlpoint" ? kControlPointBanner : 0;
}

int GameplaySet::find(GameplaySection section, const std::string& name) const
{
    for (size_t i = 0; i < m_objects.size(); ++i)
        if (m_objects[i].section == section && _stricmp(m_objects[i].name.c_str(), name.c_str()) == 0)
            return static_cast<int>(i);
    return -1;
}

bool GameplaySet::parse(const std::string& text, std::string& error)
{
    m_objects.clear();
    m_manager.clear();
    m_preamble.clear();
    for (int s = 0; s < 4; ++s)
    {
        templateOrder[s].clear();
        instanceOrder[s].clear();
    }
    newline = text.find("\r\n") != std::string::npos || text.empty() ? "\r\n" : "\n";
    std::vector<std::string> lines;
    size_t start = 0;
    while (start < text.size())
    {
        size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        std::string line = text.substr(start, end - start);
        if (!line.empty() && line[line.size() - 1] == '\r')
            line.erase(line.size() - 1);
        lines.push_back(line);
        start = end + 1;
    }
    size_t i = 0;
    char where[64];
    const auto fail = [&](const char* what) {
        std::snprintf(where, sizeof(where), " (line %u)", static_cast<unsigned>(i + 1));
        error = std::string(what) + where;
        return false;
    };
    const auto expect = [&](const char* line) {
        if (i >= lines.size() || trimmed(lines[i]) != line)
            return false;
        ++i;
        return true;
    };
    // A block: its lines up to the next blank line (which it consumes).
    const auto block = [&](std::vector<std::string>& out) {
        while (i < lines.size() && !blank(lines[i]))
            out.push_back(lines[i++]);
        if (i < lines.size())
            ++i;
    };
    // The same name can stand on several layers, with a template block for each: the n-th template and the n-th instance
    // of a name are one object.
    const auto object = [&](GameplaySection section, const std::string& name, bool instance) {
        for (size_t k = 0; k < m_objects.size(); ++k)
            if (m_objects[k].section == section && _stricmp(m_objects[k].name.c_str(), name.c_str()) == 0
                && (instance ? m_objects[k].instanceLines : m_objects[k].templateLines).empty())
                return static_cast<int>(k);
        GameplayObject o;
        o.section = section;
        o.name = name;
        m_objects.push_back(o);
        return static_cast<int>(m_objects.size()) - 1;
    };
    const char* const templateKind[3] = { "ObjectSpawnerTemplate", "SpawnPointTemplate", "ControlPointTemplate" };
    const char* const instanceKind[3] = { "ObjectSpawner", "SpawnPoint", "ControlPoint" };

    // Lines a level keeps above the sections (Gulf_of_Oman's gameLogic.setTeamDropVehicle), as they are.
    while (i < lines.size() && trimmed(lines[i]) != kSpawnerBanner)
        m_preamble.push_back(lines[i++]);
    // Object spawners: templates, then their instances inside the host block.
    if (!expect(kSpawnerBanner))
        return fail("no object spawner banner");
    for (int s = 0; s < 3; s += 2)
    {
        const GameplaySection section = static_cast<GameplaySection>(s);
        if (s == 2 && !expect(kControlPointBanner))
            return fail("no control point banner");
        while (i < lines.size() && trimmed(lines[i]) != kHost)
        {
            const std::string name = bannerName(lines[i], templateKind[s]);
            if (name.empty())
                return fail("a template block without its banner");
            const int at = object(section, name, false);
            block(m_objects[static_cast<size_t>(at)].templateLines);
            templateOrder[s].push_back(at);
        }
        if (!expect(kHost) || i >= lines.size() || !blank(lines[i]))
            return fail("no host block");
        ++i;
        while (i < lines.size() && trimmed(lines[i]) != kEndIf)
        {
            const std::string name = bannerName(lines[i], instanceKind[s]);
            if (name.empty())
                return fail("an instance block without its banner");
            const int at = object(section, name, true);
            block(m_objects[static_cast<size_t>(at)].instanceLines);
            instanceOrder[s].push_back(at);
        }
        if (!expect(kEndIf) || i >= lines.size() || !blank(lines[i]))
            return fail("no end of the host block");
        ++i;
        // Spawn points: template and instance pairs, between the spawner and control point sections.
        if (s == 0)
        {
            if (!expect(kSpawnPointBanner))
                return fail("no spawn point banner");
            while (i < lines.size() && trimmed(lines[i]) != kControlPointBanner)
            {
                const std::string templateName = bannerName(lines[i], templateKind[1]);
                if (!templateName.empty())
                {
                    const int at = object(GameplaySection::SpawnPoint, templateName, false);
                    block(m_objects[static_cast<size_t>(at)].templateLines);
                    templateOrder[1].push_back(at);
                    continue;
                }
                const std::string instanceName = bannerName(lines[i], instanceKind[1]);
                if (instanceName.empty())
                    return fail("a spawn point block without its banner");
                const int at = object(GameplaySection::SpawnPoint, instanceName, true);
                block(m_objects[static_cast<size_t>(at)].instanceLines);
                instanceOrder[1].push_back(at);
            }
        }
    }
    // The combat-area manager's lines, then the areas.
    while (i < lines.size() && _strnicmp(trimmed(lines[i]).c_str(), "CombatAreaManager.", 18) == 0)
        m_manager.push_back(lines[i++]);
    while (i < lines.size())
    {
        if (blank(lines[i]) && i + 1 == lines.size())
            break;      // the final line end
        const std::vector<std::string> words = wordsOf(lines[i]);
        if (words.size() < 2 || _stricmp(words[0].c_str(), "CombatArea.create") != 0)
            return fail("a line that is no combat area");
        const int at = object(GameplaySection::CombatArea, words[1], true);
        block(m_objects[static_cast<size_t>(at)].instanceLines);
        templateOrder[3].push_back(at);
        instanceOrder[3].push_back(at);
    }
    for (size_t k = 0; k < m_objects.size(); ++k)
    {
        GameplayObject& o = m_objects[k];
        o.layer = layerOf(o.instanceLines, o.section == GameplaySection::CombatArea);
        const size_t first = static_cast<size_t>(find(o.section, o.name));
        if (first == k || o.section == GameplaySection::CombatArea)
            continue;
        std::vector<int>& order = templateOrder[static_cast<int>(o.section)];
        // On another layer than the one template of its name: its game modes' files take that template too.
        if (o.templateLines.empty() && !m_objects[first].templateLines.empty() && o.layer != m_objects[first].layer)
        {
            o.templateLines = m_objects[first].templateLines;
            order.insert(std::find(order.begin(), order.end(), static_cast<int>(first)), static_cast<int>(k));
        }
        if (!o.instanceLines.empty())
            continue;
        // A further template whose instance is gone goes into no game mode's file.
        o.layer = m_objects[first].layer;
        order.erase(std::remove(order.begin(), order.end(), static_cast<int>(k)), order.end());
    }
    return true;
}

std::string GameplaySet::render(const std::set<int>& include, bool all) const
{
    const auto in = [&](int index) {
        return all || include.count(m_objects[static_cast<size_t>(index)].layer) != 0;
    };
    std::vector<std::string> out(m_preamble);
    const auto lines = [&](const std::vector<std::string>& block) {
        out.insert(out.end(), block.begin(), block.end());
        out.push_back(std::string());
    };
    out.push_back(kSpawnerBanner);
    for (int s = 0; s < 3; s += 2)
    {
        if (s == 2)
            out.push_back(kControlPointBanner);
        for (size_t k = 0; k < templateOrder[s].size(); ++k)
            if (in(templateOrder[s][k]))
                lines(m_objects[static_cast<size_t>(templateOrder[s][k])].templateLines);
        out.push_back(kHost);
        out.push_back(std::string());
        for (size_t k = 0; k < instanceOrder[s].size(); ++k)
            if (in(instanceOrder[s][k]))
                lines(m_objects[static_cast<size_t>(instanceOrder[s][k])].instanceLines);
        out.push_back(kEndIf);
        out.push_back(std::string());
        if (s == 0)
        {
            out.push_back(kSpawnPointBanner);
            // Each spawn point's template, then its instance (the writer's pairs).
            for (size_t k = 0; k < templateOrder[1].size(); ++k)
            {
                const int at = templateOrder[1][k];
                if (!in(at))
                    continue;
                lines(m_objects[static_cast<size_t>(at)].templateLines);
                if (!m_objects[static_cast<size_t>(at)].instanceLines.empty())
                    lines(m_objects[static_cast<size_t>(at)].instanceLines);
            }
        }
    }
    out.insert(out.end(), m_manager.begin(), m_manager.end());
    for (size_t k = 0; k < templateOrder[3].size(); ++k)
        if (in(templateOrder[3][k]))
            lines(m_objects[static_cast<size_t>(templateOrder[3][k])].instanceLines);
    std::string text;
    for (size_t k = 0; k < out.size(); ++k)
        text += out[k] + newline;
    return text;
}

// The game-mode files

std::string renderBucket(const GameplaySet& set, const std::vector<GameplayLayer>& layers, const std::string& mode,
                         const std::string& players)
{
    std::set<int> include;
    for (size_t i = 0; i < layers.size(); ++i)
        if (!layers[i].disabled && layers[i].takes(mode, players))
            include.insert(layers[i].id);
    return set.render(include, false);
}

bool bucketWritten(const GameplaySet& set, const std::vector<GameplayLayer>& layers, const std::string& mode,
                   const std::string& players, bool exists)
{
    if (exists)
        return true;
    for (size_t i = 0; i < layers.size(); ++i)
    {
        if (layers[i].id == 1 || layers[i].disabled || !layers[i].takes(mode, players))
            continue;
        for (size_t k = 0; k < set.objects().size(); ++k)
            if (set.objects()[k].layer == layers[i].id)
                return true;
    }
    return false;
}

// One object edited in a game-mode file on disk

namespace
{

// A template or instance block of the file on disk: its lines [begin, end), without the comments after them.
struct DiskBlock
{
    GameplaySection section = GameplaySection::Spawner;
    bool            instance = false;
    std::string     name;
    size_t          begin = 0;
    size_t          end = 0;
    std::string     context;    // the conditions it stands in ("" for none)
    bool            split = false;  // lines of it follow a line of something else
};

std::vector<std::string> splitLines(const std::string& text)
{
    std::vector<std::string> lines;
    size_t start = 0;
    for (size_t end = text.find('\n'); end != std::string::npos; end = text.find('\n', start))
    {
        lines.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    lines.push_back(text.substr(start));
    return lines;
}

// What a line sets: its command, with the team of a spawner's object.
std::string lineKey(const std::string& line)
{
    const std::vector<std::string> words = wordsOf(trimmed(line));
    if (words.empty())
        return std::string();
    const std::string command = lower(words[0]);
    return command == "objecttemplate.setobjecttemplate" && words.size() > 1 ? command + " " + words[1] : command;
}

// The file on disk by lines, each kept as it is unless an edit names it.
class DiskFile
{
public:
    explicit DiskFile(const std::string& text)
        : m_lines(splitLines(text)), m_comment(m_lines.size(), false), m_dropped(m_lines.size(), false), m_before(m_lines.size() + 1),
          m_lineEnd(text.find("\r\n") != std::string::npos ? "\r" : "")
    {
    }

    bool scan(std::string& error);
    std::string text() const;
    // The block, or 0; `count` its copies.
    const DiskBlock* find(GameplaySection section, bool instance, const std::string& name, int& count) const;
    // Lines `from` edited into `to`, where the file may hold other values and lines of its own.
    bool edit(const DiskBlock& block, const std::vector<std::string>& from, const std::vector<std::string>& to, std::string& error);
    bool editManager(const std::vector<std::string>& from, const std::vector<std::string>& to, std::string& error);
    bool holds(const DiskBlock& block, const std::vector<std::string>& lines) const;
    void remove(const DiskBlock& block);
    // A new block after the nearest one before it in `order` (else before the next one, else where its section starts).
    bool insert(const GameplaySet& set, const std::vector<int>& order, size_t at, bool instance, std::string& error);

private:
    bool editLines(const std::vector<size_t>& at, const std::vector<std::string>& from, const std::vector<std::string>& to,
                   std::string& error);
    bool sectionStart(GameplaySection section, bool instance, size_t& line) const;
    size_t pastBlank(size_t line) const { return line < m_lines.size() && blank(m_lines[line]) ? line + 1 : line; }

    std::vector<std::string>               m_lines;
    std::vector<bool>                      m_comment;   // inside beginRem ... endRem
    std::vector<bool>                      m_dropped;
    std::vector<std::vector<std::string> > m_before;    // lines put in before each line
    std::string                            m_lineEnd;
    std::vector<DiskBlock>                 m_blocks;
    std::vector<size_t>                    m_manager;
    size_t                                 m_heading[3] = { std::string::npos, std::string::npos, std::string::npos };
};

bool DiskFile::scan(std::string& error)
{
    const char* const templateKind[3] = { "ObjectSpawnerTemplate", "SpawnPointTemplate", "ControlPointTemplate" };
    const char* const instanceKind[3] = { "ObjectSpawner", "SpawnPoint", "ControlPoint" };
    const char* const headings[3] = { kSpawnerBanner, kSpawnPointBanner, kControlPointBanner };
    std::vector<std::string> conditions;
    bool comment = false, open = false, created = false, unnamed = false;
    for (size_t i = 0; i < m_lines.size(); ++i)
    {
        const std::string line = trimmed(m_lines[i]);
        const std::vector<std::string> words = wordsOf(line);
        const std::string command = words.empty() ? std::string() : lower(words[0]);
        if (command == "beginrem")
            comment = true;
        m_comment[i] = comment;
        if (command == "endrem")
            comment = false;
        if (m_comment[i] || words.empty())
            continue;
        std::string context;
        for (size_t c = 0; c < conditions.size(); ++c)
            context += conditions[c] + "\n";
        DiskBlock block;
        block.begin = i;
        block.end = i + 1;
        block.context = context;
        for (int s = 0; s < 3 && block.name.empty(); ++s)
        {
            if (line == headings[s] && m_heading[s] == std::string::npos && context.empty())
                m_heading[s] = i;
            block.section = static_cast<GameplaySection>(s);
            block.name = bannerName(line, templateKind[s]);
            block.instance = block.name.empty();
            if (block.instance)
                block.name = bannerName(line, instanceKind[s]);
        }
        if (command == "combatarea.create" && words.size() > 1)
        {
            block.section = GameplaySection::CombatArea;
            block.instance = true;
            block.name = words[1];
        }
        if (!block.name.empty())
        {
            m_blocks.push_back(block);
            open = true;
            created = block.section == GameplaySection::CombatArea;
            unnamed = false;
            continue;
        }
        if (command == "rem")
            continue;
        if (command == "if")
            conditions.push_back(lower(line));
        else if (command == "endif")
        {
            if (conditions.empty())
            {
                error = "an endIf without its if (line " + std::to_string(i + 1) + ")";
                return false;
            }
            conditions.pop_back();
        }
        else if (command == "else" || command == "elseif")
        {
            if (!conditions.empty())
                conditions.back() += " " + lower(line);
        }
        else if (command.compare(0, 18, "combatareamanager.") == 0)
        {
            m_manager.push_back(i);     // also inside an area's block
            continue;
        }
        else if (open && command.compare(0, 17, "combatareapython.") != 0)
        {
            const bool create = command.size() > 7 && command.compare(command.size() - 7, 7, ".create") == 0;
            DiskBlock& last = m_blocks.back();
            if (!create || !created)
            {
                if (create)
                    last.name = words.back();   // its banner may be out of date
                created = created || create;
                last.end = i + 1;
                continue;
            }
            unnamed = true;     // an object without its banner: it and its lines stay as they are
        }
        else if (!open && !unnamed && !m_blocks.empty()
                 && (command.compare(0, 6, "object") == 0 || command.compare(0, 11, "combatarea.") == 0))
            m_blocks.back().split = true;
        open = false;   // no line of the block above
    }
    if (comment)
        error = "a beginRem without its endRem";
    return !comment;
}

std::string DiskFile::text() const
{
    std::string out;
    bool first = true;
    const auto line = [&](const std::string& text) {
        out += (first ? "" : "\n") + text;
        first = false;
    };
    for (size_t i = 0; i < m_before.size(); ++i)
    {
        for (size_t k = 0; k < m_before[i].size(); ++k)
            line(m_before[i][k]);
        if (i < m_lines.size() && !m_dropped[i])
            line(m_lines[i]);
    }
    return out;
}

const DiskBlock* DiskFile::find(GameplaySection section, bool instance, const std::string& name, int& count) const
{
    const DiskBlock* found = 0;
    count = 0;
    for (size_t i = 0; i < m_blocks.size(); ++i)
        if (m_blocks[i].section == section && m_blocks[i].instance == instance && _stricmp(m_blocks[i].name.c_str(), name.c_str()) == 0)
        {
            found = &m_blocks[i];
            ++count;
        }
    return found;
}

bool DiskFile::holds(const DiskBlock& block, const std::vector<std::string>& lines) const
{
    if (block.end - block.begin != lines.size())
        return false;
    for (size_t i = 0; i < lines.size(); ++i)
        if (trimmed(m_lines[block.begin + i]) != trimmed(lines[i]))
            return false;
    return true;
}

void DiskFile::remove(const DiskBlock& block)
{
    for (size_t i = block.begin; i < pastBlank(block.end); ++i)
        m_dropped[i] = std::find(m_manager.begin(), m_manager.end(), i) == m_manager.end();
}

bool DiskFile::edit(const DiskBlock& block, const std::vector<std::string>& from, const std::vector<std::string>& to, std::string& error)
{
    std::vector<size_t> at;
    for (size_t i = block.begin; i < block.end; ++i)
        if (!m_comment[i])
            at.push_back(i);
    return editLines(at, from, to, error);
}

bool DiskFile::editManager(const std::vector<std::string>& from, const std::vector<std::string>& to, std::string& error)
{
    if (m_manager.empty())
    {
        error = "it has no CombatAreaManager lines";
        return false;
    }
    return editLines(m_manager, from, to, error);
}

bool DiskFile::editLines(const std::vector<size_t>& at, const std::vector<std::string>& from, const std::vector<std::string>& to,
                         std::string& error)
{
    const auto keyed = [](const std::vector<std::string>& lines, const std::string& key) {
        std::vector<std::string> found;
        for (size_t i = 0; i < lines.size(); ++i)
            if (lineKey(lines[i]) == key)
                found.push_back(trimmed(lines[i]));
        return found;
    };
    const auto onDisk = [&](const std::string& key) {
        std::vector<size_t> found;
        for (size_t i = 0; i < at.size(); ++i)
            if (lineKey(m_lines[at[i]]) == key)
                found.push_back(at[i]);
        return found;
    };
    std::vector<std::string> both(to);
    both.insert(both.end(), from.begin(), from.end());
    std::set<std::string> done;
    size_t after = at.front();  // the last line on disk that sets what a line before this one sets
    for (size_t i = 0; i < both.size(); ++i)
    {
        const std::string key = lineKey(both[i]);
        if (key.empty() || key == "rem")
            continue;
        const std::vector<size_t> disk = onDisk(key);
        if (done.insert(key).second)
        {
            const std::vector<std::string> was = keyed(from, key), now = keyed(to, key);
            if (was != now)
            {
                std::vector<std::string> held;
                for (size_t d = 0; d < disk.size(); ++d)
                    held.push_back(trimmed(m_lines[disk[d]]));
                // A single value takes the edit whatever it was; a list only when it is the list that was edited.
                if (held != was && (held.size() > 1 || was.size() > 1 || now.size() > 1))
                {
                    error = "its " + key + " lines are not the ones edited";
                    return false;
                }
                for (size_t d = 0; d < disk.size(); ++d)
                {
                    const std::string old = m_lines[disk[d]];
                    if (d >= now.size())
                        m_dropped[disk[d]] = true;
                    else if (held[d] != now[d])
                        m_lines[disk[d]] = old.substr(0, old.find_first_not_of(" \t")) + now[d] + m_lineEnd;
                }
                const size_t anchor = disk.empty() ? after : disk.back();
                const std::string& like = m_lines[anchor];
                for (size_t n = disk.size(); n < now.size(); ++n)
                    m_before[anchor + 1].push_back(like.substr(0, like.find_first_not_of(" \t")) + now[n] + m_lineEnd);
            }
        }
        if (!disk.empty())
            after = disk.back();
    }
    return true;
}

bool DiskFile::sectionStart(GameplaySection section, bool instance, size_t& line) const
{
    if (section == GameplaySection::CombatArea)
    {
        line = m_manager.empty() ? 0 : m_manager.back() + 1;
        return !m_manager.empty();
    }
    const size_t heading = m_heading[static_cast<int>(section)];
    if (heading == std::string::npos)
        return false;
    line = heading + 1;
    if (!instance || section == GameplaySection::SpawnPoint)
        return true;
    const size_t next = section == GameplaySection::Spawner ? m_heading[1] : m_lines.size();
    for (; line < m_lines.size() && line < next; ++line)
        if (!m_comment[line] && lower(trimmed(m_lines[line])) == kHost)
        {
            line = pastBlank(line + 1);
            return true;
        }
    return false;
}

bool DiskFile::insert(const GameplaySet& set, const std::vector<int>& order, size_t at, bool instance, std::string& error)
{
    const GameplayObject& object = set.objects()[static_cast<size_t>(order[at])];
    const bool pairs = object.section == GameplaySection::SpawnPoint;
    const std::string context = instance && !pairs && object.section != GameplaySection::CombatArea ? std::string(kHost) + "\n" : "";
    const auto standing = [&](size_t k, bool half) {
        int count = 0;
        const DiskBlock* block = find(object.section, half, set.objects()[static_cast<size_t>(order[k])].name, count);
        return count == 1 && block->context == context ? block : 0;
    };
    size_t line = std::string::npos;
    bool gap = false;
    for (size_t k = at; k-- > 0 && line == std::string::npos;)
    {
        // A spawn point's template is followed by its instance.
        const DiskBlock* block = standing(k, instance || pairs);
        if (block)
        {
            line = pastBlank(block->end);
            gap = line == block->end;
        }
    }
    for (size_t k = at + 1; k < order.size() && line == std::string::npos; ++k)
        if (const DiskBlock* block = standing(k, instance && !pairs))
            line = block->begin;
    if (line == std::string::npos && !sectionStart(object.section, instance, line))
    {
        error = "no place for " + object.name;
        return false;
    }
    std::vector<std::string>& out = m_before[line];
    if (gap && out.empty())
        out.push_back(m_lineEnd);
    const std::vector<std::string>& lines = instance ? object.instanceLines : object.templateLines;
    for (size_t i = 0; i < lines.size(); ++i)
        out.push_back(lines[i] + m_lineEnd);
    out.push_back(m_lineEnd);
    return true;
}

// The objects of each name, more than one where the name stands on several layers.
typedef std::map<std::pair<GameplaySection, std::string>, std::vector<const GameplayObject*> > NamedObjects;

NamedObjects namedObjects(const GameplaySet& set)
{
    NamedObjects named;
    for (const GameplayObject& object : set.objects())
        named[std::make_pair(object.section, lower(object.name))].push_back(&object);
    return named;
}

bool sameObjects(const std::vector<const GameplayObject*>& a, const std::vector<const GameplayObject*>& b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const GameplayObject* x, const GameplayObject* y) {
        return x->templateLines == y->templateLines && x->instanceLines == y->instanceLines;
    });
}

} // namespace

bool mergeBucket(const std::string& before, const std::string& after, const std::string& disk, BucketMerge& result)
{
    result = BucketMerge();
    result.text = after;
    if (disk == before || disk == after)
        return true;
    GameplaySet was, now;
    DiskFile file(disk);
    std::string& error = result.error;
    if (!was.parse(before, error) || !now.parse(after, error) || !file.scan(error))
        return false;
    if (was.preamble() != now.preamble())
    {
        error = "the lines above the sections were edited";
        return false;
    }
    if (was.manager() != now.manager() && !file.editManager(was.manager(), now.manager(), error))
        return false;
    // Several objects of one name in the file: which of them an edit is for is not certain.
    NamedObjects named = namedObjects(was);
    NamedObjects edited = namedObjects(now);
    for (const NamedObjects::value_type& object : edited)
        named[object.first];
    for (const NamedObjects::value_type& object : named)
    {
        const std::vector<const GameplayObject*>& left = edited[object.first];
        const size_t count = std::max(object.second.size(), left.size());
        if (count > 1 && !sameObjects(object.second, left))
        {
            error = "it holds " + (left.empty() ? object.second : left).front()->name + " " + std::to_string(count) + " times";
            return false;
        }
    }
    const std::vector<std::string> none;
    const auto linesOf = [&](const GameplaySet& set, const GameplayObject& object, bool instance) -> const std::vector<std::string>& {
        const int at = set.find(object.section, object.name);
        if (at < 0)
            return none;
        const GameplayObject& found = set.objects()[static_cast<size_t>(at)];
        return instance ? found.instanceLines : found.templateLines;
    };
    const auto unsure = [&](const GameplayObject& object, const DiskBlock* block, int count) {
        if (count > 1)
            error = "it holds " + object.name + " " + std::to_string(count) + " times";
        else if (block && block->split)
            error = object.name + "'s lines are not in one block";
        return !error.empty();
    };
    for (size_t i = 0; i < was.objects().size(); ++i)
        for (int half = 0; half < 2; ++half)
        {
            const GameplayObject& object = was.objects()[i];
            const std::vector<std::string>& from = linesOf(was, object, half == 1);
            const std::vector<std::string>& to = linesOf(now, object, half == 1);
            if (from == to || from.empty())
                continue;
            int count = 0;
            const DiskBlock* block = file.find(object.section, half == 1, object.name, count);
            if (unsure(object, block, count))
                return false;
            if (to.empty() && block)
                file.remove(*block);
            else if (!to.empty() && !block)
            {
                if (result.absent.empty() || result.absent.back() != object.name)
                    result.absent.push_back(object.name);
            }
            else if (block && !file.edit(*block, from, to, error))
            {
                error = object.name + ": " + error;
                return false;
            }
        }
    for (int s = 0; s < 4; ++s)
    {
        const bool area = s == static_cast<int>(GameplaySection::CombatArea);
        const bool pairs = s == static_cast<int>(GameplaySection::SpawnPoint);
        for (int pass = area ? 1 : 0; pass < (pairs ? 1 : 2); ++pass)
        {
            const std::vector<int>& order = pass ? now.instanceOrder[s] : now.templateOrder[s];
            for (size_t k = 0; k < order.size(); ++k)
                for (int half = pass; half < (pairs ? 2 : pass + 1); ++half)
                {
                    const GameplayObject& object = now.objects()[static_cast<size_t>(order[k])];
                    const std::vector<std::string>& to = linesOf(now, object, half == 1);
                    if (to.empty() || !linesOf(was, object, half == 1).empty())
                        continue;
                    int count = 0;
                    const DiskBlock* block = file.find(object.section, half == 1, object.name, count);
                    if (unsure(object, block, count))
                        return false;
                    if (block && !file.holds(*block, to))
                    {
                        error = "it holds another " + object.name + " already";
                        return false;
                    }
                    if (!block && !file.insert(now, order, k, half == 1, error))
                        return false;
                }
        }
    }
    result.text = file.text();
    return true;
}

bool bucketGains(const std::string& before, const std::string& after)
{
    GameplaySet was, now;
    std::string error;
    if (!was.parse(before, error) || !now.parse(after, error))
        return true;
    NamedObjects had = namedObjects(was);
    for (const NamedObjects::value_type& object : namedObjects(now))
        if (object.second.size() > had[object.first].size()
            && std::any_of(object.second.begin(), object.second.end(), [](const GameplayObject* one) { return one->layer != 1; }))
            return true;
    return false;
}

namespace
{

// Every object the game-mode file `text` places, and where in `text` its height stands.
std::vector<PlacedObject> placedObjects(const std::string& text, std::vector<size_t>& heightAt)
{
    std::vector<PlacedObject> objects;
    std::map<std::string, size_t> count;
    for (size_t start = 0; start < text.size();)
    {
        const size_t newline = text.find('\n', start);
        const size_t end = newline == std::string::npos ? text.size() : newline;
        const std::string line = text.substr(start, end - start);
        const std::vector<std::string> words = wordsOf(trimmed(line));
        if (words.size() >= 2 && lower(words[0]) == "object.create")
        {
            PlacedObject object;
            object.name = lower(words[1]);
            object.nth = count[object.name]++;
            objects.push_back(object);
            heightAt.push_back(std::string::npos);
        }
        else if (words.size() >= 2 && lower(words[0]) == "object.absoluteposition" && !objects.empty() && objects.back().height.empty())
        {
            float* const p = objects.back().position;
            const size_t first = words[1].find('/'), second = words[1].find('/', first + 1);
            if (second != std::string::npos && std::sscanf(words[1].c_str(), "%f/%f/%f", p, p + 1, p + 2) == 3)
            {
                objects.back().height = words[1].substr(first + 1, second - first - 1);
                heightAt.back() = start + line.find(words[1]) + first + 1;
            }
        }
        start = end + 1;
    }
    return objects;
}

} // namespace

std::vector<PlacedObject> placedObjectsNotIn(const std::string& text, const std::string& made)
{
    std::vector<size_t> places;
    std::set<std::string> known;
    for (const PlacedObject& object : placedObjects(made, places))
        known.insert(object.name);
    std::vector<PlacedObject> left;
    for (const PlacedObject& object : placedObjects(text, places))
        if (!known.count(object.name))
            left.push_back(object);
    return left;
}

std::string withHeights(const std::string& text, const std::vector<PlacedObject>& objects)
{
    std::map<std::pair<std::string, size_t>, std::string> wanted;
    for (const PlacedObject& object : objects)
        if (!object.height.empty())
            wanted[std::make_pair(object.name, object.nth)] = object.height;
    std::vector<size_t> heightAt;
    const std::vector<PlacedObject> placed = placedObjects(text, heightAt);
    std::string result = text;
    for (size_t i = placed.size(); i-- > 0;)
    {
        const std::map<std::pair<std::string, size_t>, std::string>::const_iterator found =
            wanted.find(std::make_pair(placed[i].name, placed[i].nth));
        if (found != wanted.end() && heightAt[i] != std::string::npos)
            result.replace(heightAt[i], placed[i].height.size(), found->second);
    }
    return result;
}

std::vector<std::string> editedObjects(const std::string& before, const std::string& after)
{
    GameplaySet was, now;
    std::string error;
    std::vector<std::string> names;
    if (!was.parse(before, error) || !now.parse(after, error))
        return names;
    const auto changedIn = [&names](const GameplaySet& from, const GameplaySet& to) {
        NamedObjects had = namedObjects(from);
        NamedObjects has = namedObjects(to);
        for (const GameplayObject& object : from.objects())
        {
            const std::pair<GameplaySection, std::string> key(object.section, lower(object.name));
            if (!sameObjects(had[key], has[key]) && std::find(names.begin(), names.end(), object.name) == names.end())
                names.push_back(object.name);
        }
    };
    changedIn(was, now);
    changedIn(now, was);
    return names;
}

namespace
{

// The sequence `order` of `from`'s objects merged into `into`'s order for that section; false on a contradiction.
bool mergeOrder(std::vector<int>& into, const std::vector<int>& order, const std::vector<int>& remap)
{
    int last = -1;
    for (size_t k = 0; k < order.size(); ++k)
    {
        const int global = remap[static_cast<size_t>(order[k])];
        const std::vector<int>::iterator found = std::find(into.begin(), into.end(), global);
        int position = found == into.end() ? -1 : static_cast<int>(found - into.begin());
        if (position < 0)
        {
            position = last + 1;
            into.insert(into.begin() + position, global);
        }
        else if (position <= last)
            return false;
        last = position;
    }
    return true;
}

std::string firstDifference(const std::string& a, const std::string& b)
{
    size_t i = 0;
    while (i < a.size() && i < b.size() && a[i] == b[i])
        ++i;
    const size_t lineStart = a.rfind('\n', i == 0 ? 0 : i - 1);
    const size_t from = lineStart == std::string::npos ? 0 : lineStart + 1;
    int line = 1;
    for (size_t k = 0; k < from; ++k)
        line += a[k] == '\n';
    char text[64];
    std::snprintf(text, sizeof(text), "line %d", line);
    const size_t end = b.find_first_of("\r\n", from);
    return std::string(text) + ": " + (from < b.size() ? b.substr(from, end == std::string::npos ? std::string::npos : end - from)
                                                       : std::string("(end of file)"));
}

} // namespace

bool importBuckets(const std::vector<GameplayBucket>& buckets, const GameplayFilters& filters, GameplayImport& result)
{
    std::vector<GameplaySet> parsed(buckets.size());
    std::vector<bool> managed(buckets.size(), true);
    result = GameplayImport();
    for (size_t b = 0; b < buckets.size(); ++b)
    {
        std::string error;
        if (!parsed[b].parse(buckets[b].text, error))
        {
            managed[b] = false;
            result.notes.push_back(bucketName(buckets[b].mode, buckets[b].players) + ": not in the retail layout - " + error);
        }
    }
    // The filter universe: the mod's, plus what the files hold.
    GameplayFilters universe = filters;
    for (size_t b = 0; b < buckets.size(); ++b)
    {
        universe.addMode(buckets[b].mode, std::string());
        universe.addPlayers(buckets[b].players);
    }
    for (int pass = 0; pass < 64; ++pass)
    {
        GameplaySet set;
        bool changed = false;
        // The union, each object once; every copy must be the same.
        std::vector<std::vector<int> > remaps(buckets.size());
        std::map<int, std::set<size_t> > holders;       // global object -> the buckets holding it
        for (size_t b = 0; b < buckets.size() && !changed; ++b)
        {
            if (!managed[b])
                continue;
            const std::vector<GameplayObject>& objects = parsed[b].objects();
            remaps[b].assign(objects.size(), -1);
            for (size_t k = 0; k < objects.size() && !changed; ++k)
            {
                int at = set.find(objects[k].section, objects[k].name);
                if (at < 0)
                {
                    set.objects().push_back(objects[k]);
                    at = static_cast<int>(set.objects().size()) - 1;
                }
                else if (set.objects()[static_cast<size_t>(at)].templateLines != objects[k].templateLines
                         || set.objects()[static_cast<size_t>(at)].instanceLines != objects[k].instanceLines)
                {
                    managed[b] = false;
                    changed = true;
                    result.notes.push_back(bucketName(buckets[b].mode, buckets[b].players) + ": its " + objects[k].name
                                           + " differs from another game mode's (an older save)");
                    break;
                }
                remaps[b][k] = at;
                holders[at].insert(b);
            }
            if (changed)
                break;
            if (set.manager().empty() && set.preamble().empty())
            {
                set.manager() = parsed[b].manager();
                set.preamble() = parsed[b].preamble();
            }
            else if (set.manager() != parsed[b].manager() || set.preamble() != parsed[b].preamble())
            {
                managed[b] = false;
                changed = true;
                result.notes.push_back(bucketName(buckets[b].mode, buckets[b].players)
                                       + ": its combat-area manager lines (or the lines above its sections) differ from "
                                         "another game mode's");
                break;
            }
            set.newline = parsed[b].newline;
            for (int s = 0; s < 4 && !changed; ++s)
                if (!mergeOrder(set.templateOrder[s], parsed[b].templateOrder[s], remaps[b])
                    || !mergeOrder(set.instanceOrder[s], parsed[b].instanceOrder[s], remaps[b]))
                {
                    managed[b] = false;
                    changed = true;
                    result.notes.push_back(bucketName(buckets[b].mode, buckets[b].players)
                                           + ": its objects come in another order than another game mode's");
                }
        }
        if (changed)
            continue;
        size_t managedCount = 0;
        for (size_t b = 0; b < buckets.size(); ++b)
            managedCount += managed[b] ? 1 : 0;
        // The Default layer's objects are in every game mode's file: one that holds some the others lack is from
        // another save.
        for (std::map<int, std::set<size_t> >::const_iterator h = holders.begin(); h != holders.end() && !changed; ++h)
        {
            if (set.objects()[static_cast<size_t>(h->first)].layer != 1 || h->second.size() == managedCount)
                continue;
            for (std::set<size_t>::const_iterator b = h->second.begin(); b != h->second.end(); ++b)
            {
                managed[*b] = false;
                result.notes.push_back(bucketName(buckets[*b].mode, buckets[*b].players) + ": it holds Default-layer objects ("
                                       + set.objects()[static_cast<size_t>(h->first)].name + ") the other game modes lack");
            }
            changed = true;
        }
        if (changed)
            continue;
        // The layers: the Default with every filter; another with the game modes and player counts its objects
        // are in, which must be one filter set of files that exist.
        std::map<int, GameplayLayer> layers;
        for (std::map<int, std::set<size_t> >::const_iterator h = holders.begin(); h != holders.end(); ++h)
        {
            const int id = set.objects()[static_cast<size_t>(h->first)].layer;
            GameplayLayer& layer = layers[id];
            layer.id = id;
            for (std::set<size_t>::const_iterator b = h->second.begin(); b != h->second.end(); ++b)
            {
                if (std::find(layer.modes.begin(), layer.modes.end(), buckets[*b].mode) == layer.modes.end())
                    layer.modes.push_back(buckets[*b].mode);
                if (std::find(layer.players.begin(), layer.players.end(), buckets[*b].players) == layer.players.end())
                    layer.players.push_back(buckets[*b].players);
            }
        }
        for (std::map<int, GameplayLayer>::iterator l = layers.begin(); l != layers.end() && !changed; ++l)
        {
            GameplayLayer& layer = l->second;
            if (layer.id == 1)
            {
                layer.name = "Default";
                layer.modes = universe.modes;
                layer.players = universe.players;
                continue;
            }
            std::sort(layer.players.begin(), layer.players.end(),
                      [](const std::string& a, const std::string& b) { return std::atoi(a.c_str()) < std::atoi(b.c_str()); });
            layer.name.clear();
            for (size_t k = 0; k < layer.modes.size(); ++k)
                layer.name += (k ? " " : "") + layer.modes[k];
            for (size_t k = 0; k < layer.players.size(); ++k)
                layer.name += " " + layer.players[k];
            for (size_t m = 0; m < layer.modes.size() && !changed; ++m)
                for (size_t p = 0; p < layer.players.size() && !changed; ++p)
                {
                    bool present = false;
                    for (size_t b = 0; b < buckets.size(); ++b)
                        present = present || (managed[b] && buckets[b].mode == layer.modes[m] && buckets[b].players == layer.players[p]);
                    if (present)
                        continue;
                    // The filter set would make a file that does not exist: the layer's files are not one save.
                    for (size_t b = 0; b < buckets.size(); ++b)
                        if (managed[b] && layer.takes(buckets[b].mode, buckets[b].players))
                        {
                            managed[b] = false;
                            result.notes.push_back(bucketName(buckets[b].mode, buckets[b].players) + ": layer " + std::to_string(layer.id)
                                                   + "'s game modes and player counts are no one filter set");
                        }
                    changed = true;
                }
        }
        if (changed)
            continue;
        // Each file kept must come back byte for byte.
        std::vector<GameplayLayer> list;
        if (layers.find(1) == layers.end())
        {
            GameplayLayer defaults;
            defaults.name = "Default";
            defaults.modes = universe.modes;
            defaults.players = universe.players;
            list.push_back(defaults);
        }
        for (std::map<int, GameplayLayer>::const_iterator l = layers.begin(); l != layers.end(); ++l)
            list.push_back(l->second);
        for (size_t b = 0; b < buckets.size(); ++b)
        {
            if (!managed[b])
                continue;
            const std::string again = renderBucket(set, list, buckets[b].mode, buckets[b].players);
            if (again != buckets[b].text)
            {
                managed[b] = false;
                changed = true;
                result.notes.push_back(bucketName(buckets[b].mode, buckets[b].players) + ": regenerated it differs at "
                                       + firstDifference(again, buckets[b].text));
            }
        }
        if (changed)
            continue;
        result.set = set;
        result.layers = list;
        for (size_t b = 0; b < buckets.size(); ++b)
            (managed[b] ? result.managed : result.unmanaged).push_back(std::make_pair(buckets[b].mode, buckets[b].players));
        return !result.managed.empty();
    }
    result.notes.push_back("no stable set of game-mode files");
    return false;
}

} // namespace bf2editor
