// Code/Tools/BF2Editor/Framework/OvergrowthScript.cpp - see OvergrowthScript.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "Framework/OvergrowthScript.h"

#include <cstdlib>
#include <cstring>
#include <sstream>

namespace bf2editor
{

namespace
{

bool same(const std::string& a, const char* b)
{
    return _stricmp(a.c_str(), b) == 0;
}

} // namespace

OvergrowthScript OvergrowthScript::parse(const std::string& text)
{
    OvergrowthScript script;
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line))
    {
        std::istringstream words(line);
        std::string command, value, id;
        words >> command >> value >> id;
        const size_t dot = command.find('.');
        if (dot == std::string::npos || value.empty())
            continue;
        const std::string object = command.substr(0, dot), name = command.substr(dot + 1);
        std::vector<OvergrowthType>* const types = script.materials.empty() ? 0 : &script.materials.back().types;
        if (same(object, "OvergrowthType"))
        {
            if (types && !types->empty())
                types->back().values.push_back(std::make_pair(name, value));
        }
        else if (!same(object, "Overgrowth"))
            continue;
        else if (same(name, "addMaterial"))
        {
            OvergrowthMaterial material;
            material.name = value;
            material.id = std::atoi(id.c_str());
            script.materials.push_back(material);
        }
        else if (same(name, "addType"))
        {
            OvergrowthType type;
            type.name = value;
            if (types)
                types->push_back(type);
        }
        else if (!same(name, "setActiveMaterial") && !same(name, "setActiveType"))
            script.settings.push_back(std::make_pair(name, value));
    }
    return script;
}

const OvergrowthMaterial* OvergrowthScript::material(int id) const
{
    for (size_t i = 0; i < materials.size(); ++i)
        if (materials[i].id == id)
            return &materials[i];
    return 0;
}

std::string overgrowthValue(const OvergrowthValues& values, const std::string& name)
{
    for (size_t i = 0; i < values.size(); ++i)
        if (same(values[i].first, name.c_str()))
            return values[i].second;
    return std::string();
}

} // namespace bf2editor
