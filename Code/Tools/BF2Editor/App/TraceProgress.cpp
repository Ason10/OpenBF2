// Code/Tools/BF2Editor/App/TraceProgress.cpp - see TraceProgress.h. Editor-only code (D3).
#include "Framework/EditorConfig.h"
#include "App/TraceProgress.h"

#include "App/EditorWindow.h"
#include "Framework/EditorLog.h"

#include "Core/ClassManager.h"
#include "Core/SmartItf.h"
#include "Geom/LightmapGeneration/ILightmapGeneration.h"

#include <commctrl.h>

#include <algorithm>
#include <cstdio>

namespace bf2editor
{

namespace
{

const char kWindowClass[] = "BF2EditorTraceProgress";
const DWORD kStyle = WS_POPUP | WS_CAPTION | WS_SYSMENU;
const int kWidth = 360;
const int kMargin = 12;
const int kLine = 20;
const int kBarSteps = 1000;
const DWORD kShowEvery = 200;       // ms
const DWORD kGuessAfter = 3000;     // ms of tracing before a time left is worth showing

std::string timeText(DWORD milliseconds)
{
    const unsigned long seconds = milliseconds / 1000;
    char text[32];
    if (seconds >= 3600)
        std::snprintf(text, sizeof(text), "%lu:%02lu:%02lu", seconds / 3600, seconds / 60 % 60, seconds % 60);
    else
        std::snprintf(text, sizeof(text), "%lu:%02lu", seconds / 60, seconds % 60);
    return text;
}

dice::hfe::geom::ILightmapGeneration* lightmapGenerator()
{
    return dice::hfe::classManager ? static_cast<dice::hfe::geom::ILightmapGeneration*>(
                                         dice::hfe::classManager->getSimpleSingleton("LightmapGeneration"))
                                   : 0;
}

} // namespace

TraceProgress::TraceProgress(EditorWindow& owner)
    : m_owner(owner)
    , m_generator(lightmapGenerator())
    , m_hwnd(0)
    , m_bar(0)
    , m_pieces(0)
    , m_time(0)
    , m_stop(0)
    , m_font(0)
    , m_percentOfAll(true)
    , m_stopped(false)
    , m_share(0.0f)
    , m_started(GetTickCount())
    , m_firstShare(0.0f)
    , m_firstReport(0)
    , m_shown(0)
{
    INITCOMMONCONTROLSEX controls = { sizeof(controls), ICC_PROGRESS_CLASS };
    InitCommonControlsEx(&controls);
    WNDCLASSEXA type;
    ZeroMemory(&type, sizeof(type));
    type.cbSize = sizeof(type);
    type.lpfnWndProc = &TraceProgress::windowProc;
    type.hInstance = GetModuleHandleA(0);
    type.hCursor = LoadCursorA(0, IDC_ARROW);
    type.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    type.lpszClassName = kWindowClass;
    RegisterClassExA(&type);

    RECT outer = { 0, 0, kWidth, kMargin * 3 + kLine * 4 };
    AdjustWindowRectEx(&outer, kStyle, FALSE, 0);
    const int width = outer.right - outer.left, height = outer.bottom - outer.top;
    RECT over;
    GetWindowRect(owner.hwnd(), &over);
    m_hwnd = CreateWindowExA(0, kWindowClass, "Progress", kStyle, (over.left + over.right - width) / 2,
                             (over.top + over.bottom - height) / 2, width, height, owner.hwnd(), 0, type.hInstance, this);

    NONCLIENTMETRICSA metrics;
    metrics.cbSize = sizeof(metrics);
    if (SystemParametersInfoA(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0))
        m_font = CreateFontIndirectA(&metrics.lfMessageFont);
    const int inner = kWidth - kMargin * 2;
    m_bar = addControl(PROGRESS_CLASSA, "", 0, kMargin, kMargin, inner, kLine, 0);
    m_pieces = addControl("STATIC", "", 0, kMargin, kMargin + kLine + 6, inner, kLine, 0);
    m_time = addControl("STATIC", "", 0, kMargin, kMargin + kLine * 2 + 6, inner, kLine, 0);
    m_stop = addControl("BUTTON", "Stop", BS_PUSHBUTTON | WS_TABSTOP, kWidth - kMargin - 90,
                        kMargin * 2 + kLine * 3 - 2, 90, 24, IDCANCEL);
    SendMessageA(m_bar, PBM_SETRANGE32, 0, kBarSteps);

    if (IsWindowVisible(owner.hwnd()))
        ShowWindow(m_hwnd, SW_SHOWNORMAL);      // without the focus on Stop: the Enter that started the trace may still repeat
    EnableWindow(owner.hwnd(), FALSE);
    if (m_generator)
        m_generator->setProgressCallback(&TraceProgress::report, this);
    else
        logLine(LogLevel::Warning, "lighting: no lightmap generator to follow: this trace shows no progress and cannot be stopped");
}

TraceProgress::~TraceProgress()
{
    if (m_generator)
        m_generator->setProgressCallback(0, 0);
    EnableWindow(m_owner.hwnd(), TRUE);         // before this window goes, or another program's gets the focus
    DestroyWindow(m_hwnd);
    if (m_font)
        DeleteObject(m_font);
    UnregisterClassA(kWindowClass, GetModuleHandleA(0));
}

HWND TraceProgress::addControl(const char* type, const char* text, DWORD style, int x, int y, int width, int height, int id)
{
    const HWND control = CreateWindowExA(0, type, text, WS_CHILD | WS_VISIBLE | style, x, y, width, height, m_hwnd,
                                         reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleA(0), 0);
    SendMessageA(control, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), 0);
    return control;
}

void TraceProgress::begin(const char* title, const char* pieces, bool percentOfAll,
                          const std::function<void(int, const std::string&)>& onLightmap)
{
    SetWindowTextA(m_hwnd, title);
    m_pieceName = pieces;
    m_onLightmap = onLightmap;
    m_lightmap.clear();
    m_percentOfAll = percentOfAll;
    m_share = 0.0f;
    m_started = GetTickCount();
    m_firstReport = 0;
    m_shown = 0;
    SendMessageA(m_bar, PBM_SETPOS, 0, 0);
    SetWindowTextA(m_pieces, "");
    SetWindowTextA(m_time, "");
    if (!m_owner.pumpMessages(m_hwnd))
        stop();
}

bool __fastcall TraceProgress::report(dice::hfe::geom::LightmapGenerationProgress* progress, void* self)
{
    TraceProgress& window = *static_cast<TraceProgress*>(self);
    const float percent = progress->percentDone / 100.0f;
    const int count = std::max(progress->partCount, 1);
    if (window.m_onLightmap && window.m_lightmap != progress->lightmap)
    {
        window.m_lightmap = progress->lightmap;
        window.m_onLightmap(progress->partsDone, window.m_lightmap);
    }
    window.show(progress->partsDone, count, window.m_percentOfAll ? percent : (progress->partsDone + percent) / count);
    if (!window.m_owner.pumpMessages(window.m_hwnd))
        window.stop();
    return !window.m_stopped;
}

void TraceProgress::show(int done, int count, float share)
{
    const DWORD now = GetTickCount();
    m_share = std::max(m_share, std::min(share, 1.0f));
    if (!m_firstReport)
    {
        m_firstReport = now;
        m_firstShare = m_share;
    }
    if (m_shown && now - m_shown < kShowEvery)
        return;
    m_shown = now;
    SendMessageA(m_bar, PBM_SETPOS, static_cast<WPARAM>(m_share * kBarSteps), 0);
    char text[128];
    std::snprintf(text, sizeof(text), "%d of %d %s done", done, count, m_pieceName.c_str());
    SetWindowTextA(m_pieces, text);
    std::string line = "Time used " + timeText(now - m_started);
    const DWORD traced = now - m_firstReport;
    if (traced >= kGuessAfter && m_share > m_firstShare)
        line += ", about " + timeText(static_cast<DWORD>(traced * ((1.0f - m_share) / (m_share - m_firstShare)))) + " left";
    SetWindowTextA(m_time, line.c_str());
}

void TraceProgress::stop()
{
    m_stopped = true;
    SetWindowTextA(m_stop, "Stopping...");
    EnableWindow(m_stop, FALSE);
}

LRESULT CALLBACK TraceProgress::windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_NCCREATE)
        SetWindowLongPtrA(hwnd, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(reinterpret_cast<const CREATESTRUCTA*>(lParam)->lpCreateParams));
    TraceProgress* const self = reinterpret_cast<TraceProgress*>(GetWindowLongPtrA(hwnd, GWLP_USERDATA));
    // Esc arrives as the button's command.
    if (self && (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wParam) == IDCANCEL)))
    {
        self->stop();
        return 0;
    }
    return DefWindowProcA(hwnd, message, wParam, lParam);
}

} // namespace bf2editor
