// Loads Editor/GamePlayObjects.con and Layer.con, or imports game-mode files that round-trip byte-for-byte.
// If the loaded mode cannot be represented, edits its file directly instead of enabling the layer model.
// Instantiates objects from other layers for editing. Saves editor metadata and represented mode buckets;
// unmatched imports remain untouched.
#ifndef BF2EDITOR_APP_GAMEPLAYLAYERMODEL_H
#define BF2EDITOR_APP_GAMEPLAYLAYERMODEL_H

#include "Framework/EditorConfig.h"

#include "Framework/GameplayLayers.h"

#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace bf2editor
{

class SavePlan;

// The mod's filters: the retail editor's LayerInit.con beside the game, else stock bf2's.
GameplayFilters modGameplayFilters(const std::string& mod);

class GameplayLayerModel
{
public:
    // `levelDirectory`: the level's folder as it is spelled on disk, ending in '/'; `mod`: for LayerInit.con.
    bool open(const std::string& levelDirectory, const std::string& mod, const std::string& gameMode, int layerSize,
              std::string& report);
    void close();
    bool active() const { return m_active; }
    bool editorFileExists() const { return m_editorFileExists; }
    const std::string& editorText() const { return m_editorText; }
    const std::string& editorPath() const { return m_editorPath; }     // on disk (it may not exist yet)
    // Whether the level's own editor file has the game mode's objects: a layer other than the Default takes it.
    bool editorFileCovers(const std::string& gameMode, int layerSize) const;
    // The lines that make the objects the engine has not got (`present` answers for a template's or an area's name).
    // `placed` false: no object of the level's gameplay stands yet, so every object is placed and the combat area
    // settings are set, and `present` only spares the templates.
    std::vector<std::string> missingObjectLines(const std::function<bool(const std::string&, bool)>& present,
                                                bool placed) const;
    std::vector<GameplayLayer>& layers() { return m_layers; }
    const std::vector<GameplayLayer>& layers() const { return m_layers; }
    const GameplayLayer* layer(int id) const;
    const GameplayFilters& filters() const { return m_filters; }
    const std::vector<std::pair<std::string, std::string> >& unmanaged() const { return m_unmanaged; }
    const std::vector<std::string>& notes() const { return m_notes; }
    // A game-mode file of the level, with the objects it places and those of them the layers do not make.
    struct ModeFile
    {
        std::string               mode, players, path;
        std::vector<PlacedObject> objects;
        std::vector<PlacedObject> notMade;
    };
    const std::vector<ModeFile>& modeFiles() const { return m_modeFiles; }
    std::string layerFileText() const { return renderLayerFile(m_layers); }
    bool layersChanged() const { return layerFileText() != m_savedLayerText; }
    // After the editor file's text is final (`editorText`, as saved or as it stands), into `plan` (Framework/SavePlan):
    // the editor file when it does not exist yet, the edits since the open in every game-mode file they reach,
    // and Layer.con when it changed; the model takes them as saved once they are written. `editorFilePlanned`: the
    // level document's part writes the editor file already. False, with the part refused, when the editor file is not
    // in the retail layout.
    bool planGenerated(const std::string& editorText, SavePlan& plan, bool editorFilePlanned);
    int  activeLayer = 1;           // where new gameplay objects go, and pasted and painted ones
    // A free layer id: the smallest of 2..19 no layer holds (retail refuses 20 and more).
    int  freeLayerId() const;

private:
    void rememberMade(const GameplaySet& set);

    typedef std::map<std::pair<std::string, std::string>, std::string> ModeTexts;    // by (mode, players)
    bool                                             m_active = false;
    bool                                             m_editorFileExists = false;
    std::string                                      m_levelDirectory;
    std::string                                      m_editorPath;
    std::string                                      m_editorText;
    std::string                                      m_savedLayerText;
    GameplayFilters                                  m_filters;
    std::vector<GameplayLayer>                       m_layers;
    std::vector<std::pair<std::string, std::string> > m_unmanaged;
    std::vector<ModeFile>                            m_modeFiles;  // on disk
    ModeTexts                                        m_madeTexts;  // what the layers made for them at the open or save
    std::vector<std::string>                         m_notes;
};

} // namespace bf2editor

#endif // BF2EDITOR_APP_GAMEPLAYLAYERMODEL_H
