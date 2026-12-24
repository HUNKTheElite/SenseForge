// SenseForge - Windows host for the interface: borderless window, Direct3D 11,
// tray icon, hotkeys and the quick panel.
//
// Resource rules:
//   * nothing is drawn unless something on screen changed
//   * at most 60 fps while animating, less when not focused
//   * hidden in the tray = device, textures and fonts are all released
#include "runtime.h"
#include "updater.h"
#include "../core/version.h"
#include "../ui/app_ui.h"
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include <d3d11.h>
#include <dwmapi.h>
#include <dxgi1_2.h>
#include <shellapi.h>
#include <windowsx.h>
#include <cmath>
#include <string>
#include <vector>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);
using namespace sf;

namespace {
constexpr UINT WM_TRAY = WM_APP + 1, WM_SHOWME = WM_APP + 2, WM_UPDATE = WM_APP + 3;
constexpr UINT_PTR TM_FIRST = 1, TM_DAILY = 2;
enum { HK_STOP = 1, HK_QUICK = 2, TR_OPEN = 10, TR_QUICK, TR_STOP, TR_EXIT };

Runtime g_rt;
AppUi g_ui;
Updater g_upd;
std::string g_toldVersion;
UserSettings g_us;
UiActions g_act;
HWND g_wnd;
HICON g_icon;
NOTIFYICONDATAW g_tray{};
UINT g_taskbarCreated;
std::wstring g_dir;

ID3D11Device* g_dev;
ID3D11DeviceContext* g_ctx;
IDXGISwapChain1* g_swap;
ID3D11RenderTargetView* g_rtv;
bool g_gfx = false, g_visible = false, g_compact = false, g_inFrame = false, g_quit = false;
bool g_wantHide = false, g_wantCompact = false, g_toldTray = false;
UINT g_resizeW = 0, g_resizeH = 0;
int g_redraw = 3;              // frames still owed after an event
ULONGLONG g_hoverUntil = 0;    // keep hover transitions and tooltips alive briefly
RECT g_fullRect{};
std::string g_sig;

float dpi() { return float(GetDpiForWindow(g_wnd)) / 96.0f; }

void dropTarget() { if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; } }
void makeTarget() {
    ID3D11Texture2D* bb = nullptr;
    if (SUCCEEDED(g_swap->GetBuffer(0, IID_PPV_ARGS(&bb)))) { g_dev->CreateRenderTargetView(bb, nullptr, &g_rtv); bb->Release(); }
}

bool openGfx() {
    if (g_gfx) return true;
    D3D_FEATURE_LEVEL want[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0}, got;
    HRESULT hr = E_FAIL;
    for (auto type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
        hr = D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_SINGLETHREADED, want, 2, D3D11_SDK_VERSION, &g_dev, &got, &g_ctx);
        if (SUCCEEDED(hr)) break;
    }
    if (FAILED(hr)) return false;
    IDXGIDevice1* dd = nullptr;
    IDXGIAdapter* ad = nullptr;
    IDXGIFactory2* fac = nullptr;
    g_dev->QueryInterface(IID_PPV_ARGS(&dd));
    if (dd) {
        dd->SetMaximumFrameLatency(1);
        dd->SetGPUThreadPriority(-7);      // the game always goes first
        dd->GetAdapter(&ad);
    }
    if (ad) ad->GetParent(IID_PPV_ARGS(&fac));
    DXGI_SWAP_CHAIN_DESC1 d{};
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = 2;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    d.Scaling = DXGI_SCALING_NONE;
    hr = fac ? fac->CreateSwapChainForHwnd(g_dev, g_wnd, &d, nullptr, nullptr, &g_swap) : E_FAIL;
    if (fac) { fac->MakeWindowAssociation(g_wnd, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES); fac->Release(); }
    if (ad) ad->Release();
    if (dd) dd->Release();
    if (FAILED(hr)) { g_ctx->Release(); g_dev->Release(); g_ctx = nullptr; g_dev = nullptr; return false; }
    makeTarget();
    ImGui::CreateContext();
    ImGui_ImplWin32_Init(g_wnd);
    ImGui_ImplDX11_Init(g_dev, g_ctx);
    g_ui.init(dpi());
    g_gfx = true;
    g_redraw = 3;
    return true;
}

void closeGfx() {
    if (!g_gfx) return;
    g_gfx = false;
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    g_ui.shutdown();
    ImGui::DestroyContext();
    dropTarget();
    if (g_swap) g_swap->Release();
    if (g_ctx) { g_ctx->ClearState(); g_ctx->Flush(); g_ctx->Release(); }
    if (g_dev) g_dev->Release();
    g_swap = nullptr; g_ctx = nullptr; g_dev = nullptr;
    SetProcessWorkingSetSize(GetCurrentProcess(), SIZE_T(-1), SIZE_T(-1));   // hand the memory back
}

void trayTip(const wchar_t* title, const wchar_t* body) {
    NOTIFYICONDATAW n = g_tray;
    n.uFlags = NIF_INFO;
    wcsncpy(n.szInfoTitle, title, 63);
    wcsncpy(n.szInfo, body, 255);
    n.dwInfoFlags = NIIF_USER;
    Shell_NotifyIconW(NIM_MODIFY, &n);
}

void hideWindow() {
    if (!g_compact && !IsZoomed(g_wnd) && !IsIconic(g_wnd)) GetWindowRect(g_wnd, &g_fullRect);
    g_visible = false;
    ShowWindow(g_wnd, SW_HIDE);
    g_rt.setUiVisible(false);
    g_rt.keepFocus(0);
    closeGfx();
}

void showWindow(bool compact) {
    // Anti-cheat tools can object to windows floating over a protected game, so
    // the quick panel is replaced by the normal window while one is running.
    if (compact && g_rt.uiStatus().antiCheat) compact = false;
    HWND fg = GetForegroundWindow();
    if (g_visible && !g_compact && !IsZoomed(g_wnd) && !IsIconic(g_wnd)) GetWindowRect(g_wnd, &g_fullRect);
    g_compact = compact;
    if (IsIconic(g_wnd) || (compact && IsZoomed(g_wnd))) ShowWindow(g_wnd, SW_RESTORE);
    LONG_PTR ex = GetWindowLongPtrW(g_wnd, GWL_EXSTYLE);
    ex = compact ? ex | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW : ex & ~(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW);
    SetWindowLongPtrW(g_wnd, GWL_EXSTYLE, ex);
    if (compact) {
        MONITORINFO mi{sizeof mi, {}, {}, 0};
        GetMonitorInfoW(MonitorFromWindow(fg ? fg : g_wnd, MONITOR_DEFAULTTONEAREST), &mi);
        int w = int(340 * dpi()), h = int(350 * dpi());
        SetWindowPos(g_wnd, HWND_TOPMOST, mi.rcWork.right - w - int(24 * dpi()), mi.rcWork.top + int(24 * dpi()), w, h,
                     SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    } else {
        SetWindowPos(g_wnd, HWND_NOTOPMOST, g_fullRect.left, g_fullRect.top, g_fullRect.right - g_fullRect.left, g_fullRect.bottom - g_fullRect.top,
                     SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        SetForegroundWindow(g_wnd);
    }
    g_visible = true;
    g_rt.setUiVisible(true);
    g_rt.keepFocus(compact ? GetCurrentProcessId() : 0);
    if (!openGfx()) {
        MessageBoxW(g_wnd, L"SenseForge couldn't start Direct3D 11. Update your graphics driver and try again.", L"SenseForge", MB_ICONWARNING);
        hideWindow();
    }
    g_redraw = 3;
}

void frame() {
    if (!g_gfx || g_inFrame) return;
    g_inFrame = true;
    if (g_resizeW) {
        dropTarget();
        g_swap->ResizeBuffers(0, g_resizeW, g_resizeH, DXGI_FORMAT_UNKNOWN, 0);
        g_resizeW = g_resizeH = 0;
        makeTarget();
    }
    UiStatus st = g_rt.uiStatus();
    st.update = g_upd.status();
    auto lines = g_rt.takeLog();
    if (!lines.empty()) g_ui.addLog(lines);
    g_ui.setMaximized(IsZoomed(g_wnd));
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    if (g_compact) g_ui.drawCompact(st, g_us, g_act);
    else g_ui.draw(st, g_us, g_rt.profiles(), g_act);
    ImGui::Render();
    const float clear[4] = {23 / 255.f, 28 / 255.f, 43 / 255.f, 1};
    if (g_rtv) {
        g_ctx->OMSetRenderTargets(1, &g_rtv, nullptr);
        g_ctx->ClearRenderTargetView(g_rtv, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }
    HRESULT hr = g_swap->Present(1, 0);
    g_inFrame = false;
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) { closeGfx(); openGfx(); }
}

// Everything visible, coarsened to what the eye can see. Same signature = no redraw.
std::string signature(const UiStatus& s) {
    char b[320];
    const InputState& i = s.input;
    auto q = [](float v, float n) { return int(v * n + .5f); };
    std::snprintf(b, sizeof b, "%d%d%d%d%d%d%d%d|%d.%d|%d,%d|%d,%d,%d,%d,%d,%d,%x|%d,%d,%d|%d|%d|", s.connected, s.usb, s.hdHaptics, s.gameActive, s.antiCheat,
                  s.paused, s.background, s.telemetryLive, i.battery, int(i.batteryState), q(s.levelL, 24), q(s.levelR, 24), i.lx >> 4, i.ly >> 4, i.rx >> 4,
                  i.ry >> 4, i.l2 >> 3, i.r2 >> 3, i.buttons & 0x3FFFF, s.r >> 2, s.g >> 2, s.b >> 2, q(s.testProgress, 200), int(s.mode));
    std::string r = b;
    r.append(reinterpret_cast<const char*>(s.left.bytes.data()), 11);
    r.append(reinterpret_cast<const char*>(s.right.bytes.data()), 11);
    return r + s.gameId + s.test + s.hapticsNote + s.connectNote;
}

void addTray() {
    g_tray.cbSize = sizeof g_tray;
    g_tray.hWnd = g_wnd;
    g_tray.uID = 1;
    g_tray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_tray.uCallbackMessage = WM_TRAY;
    g_tray.hIcon = g_icon;
    wcscpy(g_tray.szTip, L"SenseForge");
    Shell_NotifyIconW(NIM_ADD, &g_tray);
}

LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_gfx && ImGui::GetCurrentContext()) {
        if ((msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || (msg >= WM_KEYFIRST && msg <= WM_KEYLAST) || msg == WM_MOUSELEAVE || msg == WM_NCMOUSEMOVE) {
            g_redraw = std::max(g_redraw, 3);
            g_hoverUntil = GetTickCount64() + 700;
        }
        if (ImGui_ImplWin32_WndProcHandler(h, msg, wp, lp)) return 1;
    }
    if (msg == g_taskbarCreated && msg) { addTray(); return 0; }
    switch (msg) {
        case WM_NCCALCSIZE:
            if (wp) {   // no system frame; keep maximised content on screen
                if (IsZoomed(h)) {
                    auto* p = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp);
                    int f = GetSystemMetrics(SM_CXSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                    InflateRect(&p->rgrc[0], -f, -f);
                }
                return 0;
            }
            break;
        case WM_NCHITTEST: {
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(h, &p);
            RECT r;
            GetClientRect(h, &r);
            if (!g_compact && !IsZoomed(h)) {
                int e = int(6 * dpi());
                bool L = p.x < e, R = p.x >= r.right - e, T = p.y < e, B = p.y >= r.bottom - e;
                if (T && L) return HTTOPLEFT;
                if (T && R) return HTTOPRIGHT;
                if (B && L) return HTBOTTOMLEFT;
                if (B && R) return HTBOTTOMRIGHT;
                if (L) return HTLEFT;
                if (R) return HTRIGHT;
                if (T) return HTTOP;
                if (B) return HTBOTTOM;
            }
            return g_ui.isDragArea(float(p.x), float(p.y)) ? HTCAPTION : HTCLIENT;
        }
        case WM_MOUSEACTIVATE:
            if (g_compact) return MA_NOACTIVATE;   // the game keeps focus
            break;
        case WM_GETMINMAXINFO: {
            auto* m = reinterpret_cast<MINMAXINFO*>(lp);
            if (!g_compact && g_wnd) m->ptMinTrackSize = {LONG(1000 * dpi()), LONG(660 * dpi())};
            return 0;
        }
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED && LOWORD(lp) && HIWORD(lp)) {
                g_resizeW = LOWORD(lp);
                g_resizeH = HIWORD(lp);
                g_redraw = 3;
                if (g_visible) frame();
            }
            return 0;
        case WM_DPICHANGED: {
            auto* r = reinterpret_cast<RECT*>(lp);
            SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            if (g_gfx) g_ui.setScale(float(HIWORD(wp)) / 96.0f);
            g_redraw = 3;
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: ValidateRect(h, nullptr); g_redraw = std::max(g_redraw, 1); return 0;
        case WM_ACTIVATE: g_redraw = 3; break;
        case WM_CLOSE: if (g_us.closeToTray) g_wantHide = true; else DestroyWindow(h); return 0;
        case WM_SHOWME: showWindow(false); return 0;
        case WM_TIMER:
            if (wp == TM_FIRST) KillTimer(h, TM_FIRST);
            if (g_us.checkUpdates) g_upd.check(false);
            return 0;
        case WM_UPDATE: {
            g_redraw = std::max(g_redraw, 2);
            UiUpdate u = g_upd.status();
            if (g_upd.wantsRestart()) {
                std::wstring exe = g_dir + L"\\SenseForge.exe", args = L"\"" + exe + L"\" --updated" + (g_visible ? L"" : L" --tray");
                STARTUPINFOW si{};
                si.cb = sizeof si;
                PROCESS_INFORMATION pi{};
                if (CreateProcessW(exe.c_str(), args.data(), nullptr, nullptr, FALSE, 0, nullptr, g_dir.c_str(), &si, &pi)) {
                    AllowSetForegroundWindow(pi.dwProcessId);
                    CloseHandle(pi.hThread);
                    CloseHandle(pi.hProcess);
                }
                DestroyWindow(h);
            } else if (u.state == UiUpdate::Available && !g_visible && g_toldVersion != u.version && !g_rt.uiStatus().gameActive) {
                g_toldVersion = u.version;   // one quiet notice per version, never during a game
                trayTip(L"SenseForge update available", (L"Version " + win::widen(u.version) + L" is ready. Click to open SenseForge.").c_str());
            }
            return 0;
        }
        case WM_HOTKEY:
            if (wp == HK_STOP) { g_rt.togglePause(); g_redraw = 3; }
            else if (wp == HK_QUICK) { if (g_visible && g_compact) hideWindow(); else showWindow(true); }
            return 0;
        case WM_TRAY:
            if (lp == WM_LBUTTONUP || lp == NIN_BALLOONUSERCLICK) showWindow(false);
            else if (lp == WM_RBUTTONUP) {
                POINT p;
                GetCursorPos(&p);
                HMENU m = CreatePopupMenu();
                AppendMenuW(m, MF_STRING, TR_OPEN, L"Open SenseForge");
                AppendMenuW(m, MF_STRING, TR_QUICK, L"Quick panel\tCtrl+Alt+Home");
                AppendMenuW(m, MF_STRING, TR_STOP, g_rt.paused() ? L"Resume feedback" : L"Stop all feedback\tCtrl+Alt+End");
                AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(m, MF_STRING, TR_EXIT, L"Exit");
                SetMenuDefaultItem(m, TR_OPEN, FALSE);
                SetForegroundWindow(h);
                TrackPopupMenu(m, TPM_RIGHTBUTTON, p.x, p.y, 0, h, nullptr);
                PostMessageW(h, WM_NULL, 0, 0);
                DestroyMenu(m);
            }
            return 0;
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case TR_OPEN: showWindow(false); break;
                case TR_QUICK: showWindow(true); break;
                case TR_STOP: g_rt.togglePause(); g_redraw = 3; break;
                case TR_EXIT: DestroyWindow(h); break;
            }
            return 0;
        case WM_ENDSESSION: if (wp) g_rt.setSettings(g_us, true); return 0;
        case WM_DESTROY:
            UnregisterHotKey(h, HK_STOP);
            UnregisterHotKey(h, HK_QUICK);
            closeGfx();
            Shell_NotifyIconW(NIM_DELETE, &g_tray);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}
} // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmd, int) {
    HANDLE single = CreateMutexW(nullptr, TRUE, L"SenseForge.SingleInstance");
    bool taken = GetLastError() == ERROR_ALREADY_EXISTS;
    if (taken && cmd && wcsstr(cmd, L"--updated"))   // the previous version is still closing
        taken = WaitForSingleObject(single, 15000) == WAIT_TIMEOUT;
    if (taken) {
        if (HWND other = FindWindowW(L"SenseForgeWnd", nullptr)) {
            DWORD pid = 0;
            GetWindowThreadProcessId(other, &pid);
            AllowSetForegroundWindow(pid);
            PostMessageW(other, WM_SHOWME, 0, 0);
        }
        return 0;
    }
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    g_dir = path;
    g_dir = g_dir.substr(0, g_dir.find_last_of(L"\\/"));
    for (int i = 0; i < 20 && GetFileAttributesW((g_dir + L"\\SenseForge.old.exe").c_str()) != INVALID_FILE_ATTRIBUTES; ++i)
        if (!DeleteFileW((g_dir + L"\\SenseForge.old.exe").c_str())) Sleep(100);   // left by an update
    g_rt.start(win::narrow(g_dir));
    g_us = g_rt.settings();

    g_act.setSettings = [](const UserSettings& u, bool save) { g_rt.setSettings(u, save); };
    g_act.runTest = [](const std::string& t) { g_rt.runTest(t); };
    g_act.stopTest = [] { g_rt.stopTest(); };
    g_act.testSpeaker = [] { g_rt.testSpeaker(); };
    g_act.togglePause = [] { g_rt.togglePause(); };
    g_act.openProfilesFolder = [] { ShellExecuteW(nullptr, L"open", (g_dir + L"\\profiles").c_str(), nullptr, nullptr, SW_SHOWNORMAL); };
    g_act.openTipPage = [] { ShellExecuteW(nullptr, L"open", L"https://ko-fi.com/K3K52B19PL", nullptr, nullptr, SW_SHOWNORMAL); };
    g_act.openGitHub = [] { ShellExecuteW(nullptr, L"open", L"" SF_REPO_URL, nullptr, nullptr, SW_SHOWNORMAL); };
    g_act.checkUpdate = [] { g_upd.check(true); };
    g_act.installUpdate = [] { g_upd.install(); };
    g_act.minimize = [] { PostMessageW(g_wnd, WM_SYSCOMMAND, SC_MINIMIZE, 0); };
    g_act.toggleMaximize = [] { PostMessageW(g_wnd, WM_SYSCOMMAND, IsZoomed(g_wnd) ? SC_RESTORE : SC_MAXIMIZE, 0); };
    g_act.close = [] { if (g_compact) g_wantHide = true; else PostMessageW(g_wnd, WM_CLOSE, 0, 0); };
    g_act.toggleCompact = [] { g_wantCompact = true; };

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"SenseForgeWnd";
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    g_icon = wc.hIconSm ? wc.hIconSm : wc.hIcon;
    RegisterClassExW(&wc);
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    g_wnd = CreateWindowExW(0, wc.lpszClassName, L"SenseForge", WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX,
                            CW_USEDEFAULT, CW_USEDEFAULT, 1120, 740, nullptr, nullptr, inst, nullptr);
    MARGINS mg{0, 0, 1, 0};   // keeps the system shadow on a borderless window
    DwmExtendFrameIntoClientArea(g_wnd, &mg);
    DWORD round = 2, dark = 1;
    DwmSetWindowAttribute(g_wnd, 33 /*corner preference*/, &round, sizeof round);
    DwmSetWindowAttribute(g_wnd, 20 /*dark mode*/, &dark, sizeof dark);
    {
        MONITORINFO mi{sizeof mi, {}, {}, 0};
        GetMonitorInfoW(MonitorFromWindow(g_wnd, MONITOR_DEFAULTTOPRIMARY), &mi);
        int W = mi.rcWork.right - mi.rcWork.left, H = mi.rcWork.bottom - mi.rcWork.top;
        int w = std::min(int(1120 * dpi()), W), h = std::min(int(740 * dpi()), H);
        g_fullRect = {mi.rcWork.left + (W - w) / 2, mi.rcWork.top + (H - h) / 2, 0, 0};
        g_fullRect.right = g_fullRect.left + w;
        g_fullRect.bottom = g_fullRect.top + h;
    }
    g_upd.start(g_dir, g_wnd, WM_UPDATE);
    SetTimer(g_wnd, TM_FIRST, 10000, nullptr);
    SetTimer(g_wnd, TM_DAILY, 24u * 3600 * 1000, nullptr);
    addTray();
    RegisterHotKey(g_wnd, HK_STOP, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_END);
    RegisterHotKey(g_wnd, HK_QUICK, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_HOME);
    if (cmd && wcsstr(cmd, L"--tray")) g_rt.setUiVisible(false);
    else showWindow(cmd && wcsstr(cmd, L"--quick"));

    ULONGLONG lastFrame = 0;
    bool wasIconic = false;
    MSG m;
    while (!g_quit) {
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) { g_quit = true; break; }
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if (g_quit) break;
        if (g_wantCompact) { g_wantCompact = false; showWindow(!g_compact); }
        if (g_wantHide) {
            g_wantHide = false;
            hideWindow();
            if (!g_toldTray) { g_toldTray = true; trayTip(L"SenseForge is still running", L"Click the controller icon to open it, or right-click to exit."); }
        }
        bool iconic = IsIconic(g_wnd);
        if (iconic != wasIconic) { wasIconic = iconic; g_rt.setUiVisible(g_visible && !iconic); g_redraw = 3; }
        if (!g_visible || iconic || !g_gfx) { WaitMessage(); continue; }   // truly idle

        ULONGLONG now = GetTickCount64();
        bool focused = GetForegroundWindow() == g_wnd || g_compact;
        // Smooth 60 fps only while the person is interacting; live meters run at 30.
        bool moving = g_redraw > 0 || now < g_hoverUntil || ImGui::GetIO().MouseDown[0];
        bool due = moving || g_ui.animating();
        if (!due) {
            std::string sig = signature(g_rt.uiStatus());
            due = sig != g_sig || (ImGui::GetIO().WantTextInput && now - lastFrame > 250);
            g_sig = std::move(sig);
        }
        ULONGLONG gap = focused ? (moving ? 15 : 33) : 100;
        if (due && now - lastFrame >= gap) {
            lastFrame = now;
            if (g_redraw > 0) --g_redraw;
            frame();
            continue;
        }
        DWORD wait = due ? DWORD(std::max<ULONGLONG>(1, gap - std::min(gap, now - lastFrame))) : focused ? 33 : 100;
        MsgWaitForMultipleObjectsEx(0, nullptr, wait, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    g_upd.join();
    g_rt.stop();
    ReleaseMutex(single);
    CloseHandle(single);
    return 0;
}
