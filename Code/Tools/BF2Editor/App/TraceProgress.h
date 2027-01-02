// Code/Tools/BF2Editor/App/TraceProgress.h
//
// The window of a lightmap trace: a bar, the finished squares or objects, the time used and a rough time left, and Stop.
// The trace runs inside one frame of the editor, so the window is a native one and keeps the messages going itself.
// Editor-only code (D3).
#ifndef BF2EDITOR_APP_TRACEPROGRESS_H
#define BF2EDITOR_APP_TRACEPROGRESS_H

#include <windows.h>

#include <functional>
#include <string>

namespace dice { namespace hfe { namespace geom {
class ILightmapGeneration;
struct LightmapGenerationProgress;
} } }

namespace bf2editor
{

class EditorWindow;

class TraceProgress
{
public:
    // Hooks the lightmap generator, which must exist, and holds the editor's window until the destruction. The window
    // stays hidden with a hidden editor.
    explicit TraceProgress(EditorWindow& owner);
    ~TraceProgress();

    // Starts a part of the trace: its title, what its parts are ("squares"), and whether the generator's percentage
    // covers the whole part or only the piece in work. `onLightmap` hears of each object lightmap before it is written: the
    // object's number in the trace and the file, without ".dds".
    void begin(const char* title, const char* pieces, bool percentOfAll,
               const std::function<void(int, const std::string&)>& onLightmap = std::function<void(int, const std::string&)>());
    // Stop, Esc, the window's cross or closing the editor ended the trace.
    bool stopped() const { return m_stopped; }

private:
    TraceProgress(const TraceProgress&);
    TraceProgress& operator=(const TraceProgress&);

    static bool __fastcall report(dice::hfe::geom::LightmapGenerationProgress* progress, void* self);
    static LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    HWND addControl(const char* type, const char* text, DWORD style, int x, int y, int width, int height, int id);
    void show(int done, int count, float share);
    void stop();

    EditorWindow& m_owner;
    dice::hfe::geom::ILightmapGeneration* m_generator;
    HWND        m_hwnd;
    HWND        m_bar;
    HWND        m_pieces;
    HWND        m_time;
    HWND        m_stop;
    HFONT       m_font;
    std::string m_pieceName;
    std::function<void(int, const std::string&)> m_onLightmap;
    std::string m_lightmap;
    bool        m_percentOfAll;
    bool        m_stopped;
    float       m_share;        // of the part, 0..1; never goes back
    DWORD       m_started;
    // At the first report: objects without samples, or done before a resumed trace, take no time and count for no guess.
    float       m_firstShare;
    DWORD       m_firstReport;
    DWORD       m_shown;
};

} // namespace bf2editor

#endif // BF2EDITOR_APP_TRACEPROGRESS_H
