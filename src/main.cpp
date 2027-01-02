// leebayouk
#include "icon_cache.hpp"
#include "logic.hpp"
#include "power_tools.hpp"
#include "resource.hpp"
#include "settings.hpp"
#include "system_tools.hpp"
#include "ui.hpp"
#include "version.hpp"
#include "win_utils.hpp"

#include <Windows.h>
#include <windowsx.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <dxgi1_4.h>
#include <shellapi.h>
#include <wrl/client.h>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include <chrono>
#include <cmath>
#include <string>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

using Microsoft::WRL::ComPtr;

namespace {

struct D3DContext {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain1> swap_chain;
    ComPtr<ID3D11RenderTargetView> rtv;
    HANDLE frame_waitable = nullptr;
    UINT swap_chain_flags = 0;
    UINT pending_w = 0;
    UINT pending_h = 0;
    bool occluded = false;

    bool create(HWND hwnd) {
        D3D_FEATURE_LEVEL level{};
        const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };

        HRESULT hr = D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            levels, 2, D3D11_SDK_VERSION,
            &device, &level, &context
        );
        if (FAILED(hr)) {
            hr = D3D11CreateDevice(
                nullptr, D3D_DRIVER_TYPE_WARP, nullptr,
                D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                levels, 2, D3D11_SDK_VERSION,
                &device, &level, &context
            );
            if (FAILED(hr)) return false;
        }

        ComPtr<IDXGIDevice> dxgi_device;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIFactory2> factory;
        if (FAILED(device.As(&dxgi_device)) ||
            FAILED(dxgi_device->GetAdapter(&adapter)) ||
            FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) {
            return false;
        }

        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

        if (SUCCEEDED(factory->CreateSwapChainForHwnd(device.Get(), hwnd, &desc, nullptr, nullptr, &swap_chain))) {
            swap_chain_flags = desc.Flags;
            ComPtr<IDXGISwapChain2> sc2;
            if (SUCCEEDED(swap_chain.As(&sc2))) {
                sc2->SetMaximumFrameLatency(1);
                frame_waitable = sc2->GetFrameLatencyWaitableObject();
            }
        } else {
            desc.Flags = 0;
            swap_chain_flags = 0;
            if (FAILED(factory->CreateSwapChainForHwnd(device.Get(), hwnd, &desc, nullptr, nullptr, &swap_chain))) {
                return false;
            }
        }

        factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
        return create_rtv();
    }

    bool create_rtv() {
        ComPtr<ID3D11Texture2D> back_buffer;
        if (FAILED(swap_chain->GetBuffer(0, IID_PPV_ARGS(&back_buffer)))) {
            return false;
        }
        return SUCCEEDED(device->CreateRenderTargetView(back_buffer.Get(), nullptr, &rtv));
    }

    void resize_if_needed() {
        if (pending_w == 0 || pending_h == 0) return;
        rtv.Reset();
        HRESULT hr = swap_chain->ResizeBuffers(0, pending_w, pending_h, DXGI_FORMAT_UNKNOWN, swap_chain_flags);
        pending_w = 0;
        pending_h = 0;
        if (SUCCEEDED(hr)) create_rtv();
    }

    void shutdown() {
        if (frame_waitable) {
            CloseHandle(frame_waitable);
            frame_waitable = nullptr;
        }
        swap_chain_flags = 0;
        rtv.Reset();
        swap_chain.Reset();
        if (context) {
            context->ClearState();
            context->Flush();
        }
        context.Reset();
        device.Reset();
        pending_w = 0;
        pending_h = 0;
        occluded = false;
    }
};

D3DContext g_d3d;
std::wstring g_pending_drop_path;
float g_pending_dpi_scale = 0.0f;

void set_minimized_efficiency(bool minimized) {
    PROCESS_POWER_THROTTLING_STATE state{};
    state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    state.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    state.StateMask = minimized ? PROCESS_POWER_THROTTLING_EXECUTION_SPEED : 0;
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof(state));
    if (minimized) {
        SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
    }
}

void apply_rounded_window_frame(HWND hwnd) {
    if (!hwnd) return;

    // Windows 11 native DWM rounded corners (ignored on Windows 10)
    constexpr DWORD kDwmwaWindowCornerPreference = 33;
    constexpr DWORD kDwmwcpRound = 2;
    DWORD pref = kDwmwcpRound;
    DwmSetWindowAttribute(hwnd, kDwmwaWindowCornerPreference, &pref, sizeof(pref));

    if (IsZoomed(hwnd)) {
        SetWindowRgn(hwnd, nullptr, TRUE);
        return;
    }

    RECT rc{};
    if (!GetWindowRect(hwnd, &rc)) return;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    float dpi_scale = static_cast<float>(GetDpiForWindow(hwnd)) / 96.0f;
    if (dpi_scale < 1.0f) dpi_scale = 1.0f;
    int radius = static_cast<int>(std::lround(12.0f * dpi_scale));

    HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, radius * 2, radius * 2);
    if (rgn) {
        if (!SetWindowRgn(hwnd, rgn, TRUE)) {
            DeleteObject(rgn);
        }
    }
}

LRESULT WINAPI wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) {
        return TRUE;
    }

    switch (msg) {
        case WM_NCCALCSIZE: {
            if (wp == TRUE) {
                auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp);
                if (IsZoomed(hwnd)) {
                    HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                    MONITORINFO mi{};
                    mi.cbSize = sizeof(mi);
                    if (GetMonitorInfoW(mon, &mi)) {
                        params->rgrc[0] = mi.rcWork;
                    }
                }
                return 0;
            }
            break;
        }
        case WM_NCHITTEST: {
            LRESULT hit = DefWindowProcW(hwnd, msg, wp, lp);
            if (hit != HTCLIENT) return hit;

            if (!IsZoomed(hwnd)) {
                RECT rc{};
                GetWindowRect(hwnd, &rc);
                int x = GET_X_LPARAM(lp);
                int y = GET_Y_LPARAM(lp);
                float dpi_scale = static_cast<float>(GetDpiForWindow(hwnd)) / 96.0f;
                if (dpi_scale < 1.0f) dpi_scale = 1.0f;

                int cap_w = static_cast<int>(std::lround(140.0f * dpi_scale));
                int cap_h = static_cast<int>(std::lround(50.0f * dpi_scale));
                bool in_caption_btns = (x >= rc.right - cap_w && y < rc.top + cap_h);
                if (in_caption_btns) return HTCLIENT;

                int kBorder = std::max(5, static_cast<int>(std::lround(6.0f * dpi_scale)));
                int kTopBorder = std::max(3, static_cast<int>(std::lround(4.0f * dpi_scale)));

                bool left   = (x >= rc.left && x < rc.left + kBorder);
                bool right  = (x <= rc.right && x > rc.right - kBorder);
                bool top    = (y >= rc.top && y < rc.top + kTopBorder);
                bool bottom = (y <= rc.bottom && y > rc.bottom - kBorder);

                if (top && left)     return HTTOPLEFT;
                if (top && right)    return HTTOPRIGHT;
                if (bottom && left)  return HTBOTTOMLEFT;
                if (bottom && right) return HTBOTTOMRIGHT;
                if (left)            return HTLEFT;
                if (right)           return HTRIGHT;
                if (top)             return HTTOP;
                if (bottom)          return HTBOTTOM;
            }
            return HTCLIENT;
        }
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
            float dpi_scale = static_cast<float>(GetDpiForWindow(hwnd)) / 96.0f;
            if (dpi_scale < 1.0f) dpi_scale = 1.0f;
            mmi->ptMinTrackSize.x = static_cast<LONG>(std::lround(880.0f * dpi_scale));
            mmi->ptMinTrackSize.y = static_cast<LONG>(std::lround(520.0f * dpi_scale));
            HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(mon, &mi)) {
                mmi->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
                mmi->ptMaxPosition.y = mi.rcWork.top - mi.rcMonitor.top;
                mmi->ptMaxSize.x = mi.rcWork.right - mi.rcWork.left;
                mmi->ptMaxSize.y = mi.rcWork.bottom - mi.rcWork.top;
            }
            return 0;
        }
        case WM_DROPFILES: {
            HDROP drop = reinterpret_cast<HDROP>(wp);
            UINT needed = DragQueryFileW(drop, 0, nullptr, 0);
            if (needed > 0 && needed < 32768) {
                std::wstring path_buf(needed, L'\0');
                if (DragQueryFileW(drop, 0, path_buf.data(), needed + 1) > 0) {
                    g_pending_drop_path = std::move(path_buf);
                }
            }
            DragFinish(drop);
            return 0;
        }
        case WM_DPICHANGED: {
            float new_dpi = static_cast<float>(HIWORD(wp)) / 96.0f;
            if (new_dpi < 1.0f) new_dpi = 1.0f;
            g_pending_dpi_scale = new_dpi;
            const RECT* suggested = reinterpret_cast<const RECT*>(lp);
            if (suggested) {
                SetWindowPos(
                    hwnd, nullptr,
                    suggested->left, suggested->top,
                    suggested->right - suggested->left,
                    suggested->bottom - suggested->top,
                    SWP_NOZORDER | SWP_NOACTIVATE
                );
            }
            apply_rounded_window_frame(hwnd);
            return 0;
        }
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED) {
                g_d3d.pending_w = LOWORD(lp);
                g_d3d.pending_h = HIWORD(lp);
                apply_rounded_window_frame(hwnd);
            }
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

void load_ui_fonts(ImGuiIO& io, float dpi_scale, ImFont*& out_bold, ImFont*& out_title) {
    io.Fonts->Clear();

    ImFontConfig cfg{};
    cfg.OversampleH = 3;
    cfg.OversampleV = 2;
    cfg.PixelSnapH = false;

    ImFont* reg = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 16.0f * dpi_scale, &cfg);
    if (!reg) {
        io.Fonts->AddFontDefault();
    }
    out_bold  = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeuib.ttf", 17.0f * dpi_scale, &cfg);
    out_title = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeuib.ttf", 22.0f * dpi_scale, &cfg);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show_cmd) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    int cli_exit = 0;
    if (ub::try_run_cli(cli_exit)) {
        CoUninitialize();
        return cli_exit;
    }

    const wchar_t* raw_cmd = GetCommandLineW();
    bool is_relaunch = (raw_cmd && wcsstr(raw_cmd, L"--relaunch") != nullptr);

    HANDLE single_mutex = CreateMutexW(nullptr, TRUE, L"Local\\UninstallBai_SingleInstance_Mutex");
    if (single_mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        bool acquired = false;
        if (is_relaunch) {
            DWORD w = WaitForSingleObject(single_mutex, 4000);
            acquired = (w == WAIT_OBJECT_0 || w == WAIT_ABANDONED);
        }
        if (!acquired) {
            HWND existing = FindWindowW(L"UninstallBaiWindowClass", nullptr);
            if (existing) {
                if (IsIconic(existing)) ShowWindow(existing, SW_RESTORE);
                SetForegroundWindow(existing);
            }
            CloseHandle(single_mutex);
            CoUninitialize();
            return 0;
        }
    }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    HICON icon_big = static_cast<HICON>(LoadImageW(
        instance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR
    ));
    HICON icon_sm = static_cast<HICON>(LoadImageW(
        instance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR
    ));

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_CLASSDC | CS_DBLCLKS;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = instance;
    wc.hIcon = icon_big;
    wc.hIconSm = icon_sm;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"UninstallBaiWindowClass";
    RegisterClassExW(&wc);

    ub::AppSettings initial_settings = ub::load_settings();

    std::wstring win_title = L"UninstallBai v" + ub::utf8_to_wide(ub::kAppVersion);
    if (ub::is_process_elevated()) {
        win_title += L" [ADMIN]";
    }

    int init_x = 0, init_y = 0;
    int init_w = initial_settings.window_w;
    int init_h = initial_settings.window_h;
    {
        HMONITOR mon = nullptr;
        if (initial_settings.has_window_pos) {
            RECT saved_rc{
                initial_settings.window_x,
                initial_settings.window_y,
                initial_settings.window_x + init_w,
                initial_settings.window_y + init_h
            };
            mon = MonitorFromRect(&saved_rc, MONITOR_DEFAULTTONEAREST);
        } else {
            POINT pt{};
            GetCursorPos(&pt);
            mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        }
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (mon && GetMonitorInfoW(mon, &mi)) {
            int desired_x = initial_settings.has_window_pos
                ? initial_settings.window_x
                : (mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - init_w) / 2);
            int desired_y = initial_settings.has_window_pos
                ? initial_settings.window_y
                : (mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - init_h) / 2);
            ub::clamp_window_rect_to_work_area(
                desired_x, desired_y, init_w, init_h,
                mi.rcWork.left, mi.rcWork.top, mi.rcWork.right, mi.rcWork.bottom,
                880, 520,
                init_x, init_y, init_w, init_h
            );
        }
    }

    DWORD style = WS_POPUP | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN;
    HWND hwnd = CreateWindowExW(
        0, wc.lpszClassName, win_title.c_str(),
        style,
        init_x, init_y, init_w, init_h,
        nullptr, nullptr, instance, nullptr
    );
    if (!hwnd) {
        UnregisterClassW(wc.lpszClassName, instance);
        if (icon_big) DestroyIcon(icon_big);
        if (icon_sm)  DestroyIcon(icon_sm);
        if (single_mutex) CloseHandle(single_mutex);
        CoUninitialize();
        return 1;
    }

    apply_rounded_window_frame(hwnd);
    DragAcceptFiles(hwnd, TRUE);

    if (!g_d3d.create(hwnd)) {
        DestroyWindow(hwnd);
        UnregisterClassW(wc.lpszClassName, instance);
        if (icon_big) DestroyIcon(icon_big);
        if (icon_sm)  DestroyIcon(icon_sm);
        if (single_mutex) CloseHandle(single_mutex);
        CoUninitialize();
        return 1;
    }

    ShowWindow(hwnd, show_cmd);
    UpdateWindow(hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    float dpi_scale = static_cast<float>(GetDpiForWindow(hwnd)) / 96.0f;
    if (dpi_scale < 1.0f) dpi_scale = 1.0f;

    ImFont* font_bold = nullptr;
    ImFont* font_title = nullptr;
    load_ui_fonts(io, dpi_scale, font_bold, font_title);

    ub::IconCache icons;
    icons.init(g_d3d.device.Get(), instance);

    ub::AppUI ui;
    ui.set_window_handle(hwnd);
    ui.set_icon_cache(&icons);
    ui.set_fonts(font_bold, font_title);
    ui.load_initial_settings(initial_settings);
    ui.apply_theme(dpi_scale);

    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_d3d.device.Get(), g_d3d.context.Get());

    auto last_time = std::chrono::steady_clock::now();
    bool running = true;
    int idle_frames = 0;
    bool was_minimized = false;

    while (running) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) {
                running = false;
            }
            idle_frames = 0;
        }
        if (!running || ui.should_quit()) break;

        if (g_pending_dpi_scale > 0.0f) {
            dpi_scale = g_pending_dpi_scale;
            g_pending_dpi_scale = 0.0f;
            load_ui_fonts(io, dpi_scale, font_bold, font_title);
            ImGui_ImplDX11_InvalidateDeviceObjects();
            ImGui_ImplDX11_CreateDeviceObjects();
            ui.set_fonts(font_bold, font_title);
            ui.apply_theme(dpi_scale);
            idle_frames = 0;
        }

        if (!g_pending_drop_path.empty()) {
            std::wstring dropped = std::move(g_pending_drop_path);
            g_pending_drop_path.clear();
            ui.handle_dropped_file(dropped);
            idle_frames = 0;
        }

        if (IsIconic(hwnd)) {
            if (!was_minimized) {
                was_minimized = true;
                set_minimized_efficiency(true);
            }
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 250, QS_ALLINPUT);
            last_time = std::chrono::steady_clock::now();
            continue;
        }
        if (was_minimized) {
            was_minimized = false;
            set_minimized_efficiency(false);
        }

        if (g_d3d.occluded && g_d3d.swap_chain->Present(0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 120, QS_ALLINPUT);
            last_time = std::chrono::steady_clock::now();
            continue;
        }
        g_d3d.occluded = false;

        g_d3d.resize_if_needed();
        if (!g_d3d.rtv) {
            Sleep(16);
            continue;
        }

        auto now = std::chrono::steady_clock::now();
        float dt = std::chrono::duration<float>(now - last_time).count();
        last_time = now;
        if (dt > 0.05f) dt = 0.05f;

        if (g_d3d.frame_waitable) {
            WaitForSingleObject(g_d3d.frame_waitable, 100);
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        bool animating = ui.render(dt);

        ImGui::Render();
        constexpr float clear_color[4] = { 0.075f, 0.090f, 0.122f, 1.0f };
        ID3D11RenderTargetView* rtv = g_d3d.rtv.Get();
        g_d3d.context->OMSetRenderTargets(1, &rtv, nullptr);
        g_d3d.context->ClearRenderTargetView(rtv, clear_color);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        HRESULT hr = g_d3d.swap_chain->Present(1, 0);
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
            icons.shutdown();
            ImGui_ImplDX11_Shutdown();
            g_d3d.shutdown();
            if (g_d3d.create(hwnd)) {
                icons.init(g_d3d.device.Get(), instance);
                ImGui_ImplDX11_Init(g_d3d.device.Get(), g_d3d.context.Get());
                idle_frames = 0;
                continue;
            }
            running = false;
            break;
        }
        g_d3d.occluded = (hr == DXGI_STATUS_OCCLUDED);

        if (animating) {
            idle_frames = 0;
        } else {
            ++idle_frames;
            if (idle_frames > 10) {
                MsgWaitForMultipleObjects(0, nullptr, FALSE, 120, QS_ALLINPUT);
                last_time = std::chrono::steady_clock::now();
            }
        }
    }

    if (single_mutex) {
        ReleaseMutex(single_mutex);
        CloseHandle(single_mutex);
        single_mutex = nullptr;
    }

    {
        ub::AppSettings final_settings = ui.settings();
        int x = 0, y = 0, w = 0, h = 0;
        if (ub::get_normal_window_rect(hwnd, x, y, w, h)) {
            final_settings.has_window_pos = true;
            final_settings.window_x = x;
            final_settings.window_y = y;
            final_settings.window_w = w;
            final_settings.window_h = h;
        }
        ub::save_settings(final_settings);
    }
    icons.shutdown();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    g_d3d.shutdown();

    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, instance);
    if (icon_big) DestroyIcon(icon_big);
    if (icon_sm)  DestroyIcon(icon_sm);
    if (single_mutex) CloseHandle(single_mutex);
    CoUninitialize();
    return 0;
}
