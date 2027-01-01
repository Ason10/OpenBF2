// Code/Tools/BF2Editor/Framework/ObjectIndex.cpp - see ObjectIndex.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "Framework/ObjectIndex.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <unordered_map>

namespace bf2editor
{

namespace
{

const char* const kFirstLine = "object list 1";

std::string lowered(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

// A position, a colour or a fraction: never the name of anything.
bool isMeasure(const std::string& word)
{
    return word.find_first_not_of("0123456789.-/") == std::string::npos && word.find_first_of("./") != std::string::npos;
}

unsigned int checksum(const std::string& text, size_t length)
{
    unsigned int sum = 2166136261u;
    for (size_t i = 0; i < length; ++i)
        sum = (sum ^ static_cast<unsigned char>(text[i])) * 16777619u;
    return sum;
}

} // namespace

void ObjectIndex::clear()
{
    m_scripts.clear();
    m_current.clear();
    m_named = false;
}

void ObjectIndex::beginScript(const std::string& path)
{
    m_current = lowered(path);
    Script script;
    script.path = path;
    m_scripts[m_current] = script;
    m_named = false;
}

void ObjectIndex::addFile(const std::string& path)
{
    Script& script = m_scripts[m_current];
    if (std::find(script.files.begin(), script.files.end(), path) == script.files.end())
        script.files.push_back(path);
}

void ObjectIndex::addMade(Kind kind, const std::string& type, const std::string& name)
{
    Made made = { kind, type, name };
    m_scripts[m_current].made.push_back(made);
    m_named = false;
}

void ObjectIndex::addWord(const std::string& word)
{
    if (!word.empty() && word.find_first_of("\r\n") == std::string::npos && !isMeasure(word))
        m_scripts[m_current].words.insert(lowered(word));
}

void ObjectIndex::removeScript(const std::string& path)
{
    m_scripts.erase(lowered(path));
    m_named = false;
}

void ObjectIndex::indexNames() const
{
    if (m_named)
        return;
    m_named = true;
    m_byName.clear();
    for (Scripts::const_iterator s = m_scripts.begin(); s != m_scripts.end(); ++s)
        for (size_t i = 0; i < s->second.made.size(); ++i)
        {
            std::vector<std::string>& paths = m_byName[lowered(s->second.made[i].name)];
            if (paths.empty() || paths.back() != s->first)
                paths.push_back(s->first);
        }
}

std::vector<std::string> ObjectIndex::scriptsOf(const std::string& name) const
{
    indexNames();
    std::vector<std::string> paths;
    const auto found = m_byName.find(lowered(name));
    if (found != m_byName.end())
        for (size_t i = 0; i < found->second.size(); ++i)
            paths.push_back(m_scripts.find(found->second[i])->second.path);
    return paths;
}

std::vector<std::string> ObjectIndex::close(std::set<std::string> scripts) const
{
    indexNames();
    std::vector<std::string> open(scripts.begin(), scripts.end());
    while (!open.empty())
    {
        const Script& script = m_scripts.find(open.back())->second;
        open.pop_back();
        const auto take = [&](const std::string& name) {
            const auto makers = m_byName.find(name);
            if (makers == m_byName.end())
                return;
            for (size_t i = 0; i < makers->second.size(); ++i)
                if (scripts.insert(makers->second[i]).second)
                    open.push_back(makers->second[i]);
        };
        for (std::set<std::string>::const_iterator w = script.words.begin(); w != script.words.end(); ++w)
            take(*w);
        for (size_t i = 0; i < script.made.size(); ++i)
            take(lowered(script.made[i].name));
    }
    std::vector<std::string> paths;
    for (std::set<std::string>::const_iterator s = scripts.begin(); s != scripts.end(); ++s)
        paths.push_back(m_scripts.find(*s)->second.path);
    return paths;
}

std::vector<std::string> ObjectIndex::needed(const std::vector<std::string>& names, std::vector<std::string>* unknown) const
{
    indexNames();
    std::set<std::string> scripts;
    for (size_t i = 0; i < names.size(); ++i)
    {
        const auto makers = m_byName.find(lowered(names[i]));
        if (makers != m_byName.end())
            scripts.insert(makers->second.begin(), makers->second.end());
        else if (unknown)
            unknown->push_back(names[i]);
    }
    return close(scripts);
}

std::vector<std::string> ObjectIndex::neededByScript(const std::string& path) const
{
    std::set<std::string> scripts;
    if (m_scripts.count(lowered(path)) != 0)
        scripts.insert(lowered(path));
    return close(scripts);
}

std::string ObjectIndex::serialize() const
{
    // Each word is written once; the scripts give its number.
    std::unordered_map<std::string, size_t> numbers;
    std::string words, scripts;
    for (Scripts::const_iterator s = m_scripts.begin(); s != m_scripts.end(); ++s)
    {
        const Script& script = s->second;
        scripts += "S" + script.path + "\n";
        for (size_t i = 0; i < script.files.size(); ++i)
            scripts += "F" + script.files[i] + "\n";
        for (size_t i = 0; i < script.made.size(); ++i)
            scripts += "M" + std::to_string(script.made[i].kind) + "\t" + script.made[i].type + "\t" + script.made[i].name + "\n";
        if (script.words.empty())
            continue;
        scripts += "N";
        for (std::set<std::string>::const_iterator w = script.words.begin(); w != script.words.end(); ++w)
        {
            const auto added = numbers.insert(std::make_pair(*w, numbers.size()));
            if (added.second)
                words += "W" + *w + "\n";
            scripts += std::to_string(added.first->second) + " ";
        }
        scripts += "\n";
    }
    std::string text = std::string(kFirstLine) + "\n" + words + scripts;
    text += "E" + std::to_string(checksum(text, text.size())) + "\n";
    return text;
}

bool ObjectIndex::parse(const std::string& text, std::string& error)
{
    clear();
    const size_t last = text.size() < 2 ? std::string::npos : text.rfind('\n', text.size() - 2);
    if (text.compare(0, std::string(kFirstLine).size() + 1, std::string(kFirstLine) + "\n") != 0)
    {
        error = "the list is missing or of another version";
        return false;
    }
    if (last == std::string::npos || text[last + 1] != 'E'
        || std::strtoul(text.c_str() + last + 2, 0, 10) != checksum(text, last + 1))
    {
        error = "the list is damaged";
        return false;
    }
    std::vector<std::string> words;
    Script* script = 0;
    for (size_t at = text.find('\n') + 1; at <= last; )
    {
        const size_t end = text.find('\n', at);
        const char letter = text[at];
        const std::string value = text.substr(at + 1, end - at - 1);
        at = end + 1;
        if (letter == 'W')
            words.push_back(value);
        else if (letter == 'S')
        {
            beginScript(value);
            script = &m_scripts[m_current];
        }
        else if (letter == 'F')
            script->files.push_back(value);
        else if (letter == 'M')
        {
            const size_t type = value.find('\t'), name = value.find('\t', type + 1);
            Made made = { static_cast<Kind>(std::atoi(value.c_str())), value.substr(type + 1, name - type - 1), value.substr(name + 1) };
            script->made.push_back(made);
        }
        else if (letter == 'N')
            for (const char* c = value.c_str(); *c; )
            {
                char* next = 0;
                script->words.insert(words[std::strtoul(c, &next, 10)]);
                c = *next ? next + 1 : next;
            }
    }
    return true;
}

} // namespace bf2editor
