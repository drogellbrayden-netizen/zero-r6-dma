#include "overlay.hpp"
#include "../features/esp.hpp"
#include "../features/aimbot.hpp"
#include "../render/menu.hpp"
#include <dwmapi.h>
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dwmapi.lib")

// ================================================================
//  WndProc
// ================================================================
LRESULT CALLBACK c_overlay::wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp))
        return true;

    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

// ================================================================
//  find_game_window
// ================================================================
bool c_overlay::find_game_window()
{
    game_window = FindWindowA("R6Game", nullptr);
    if (!game_window) return false;

    if (!GetWindowRect(game_window, &rect)) return false;
    width  = rect.right  - rect.left;
    height = rect.bottom - rect.top;
    return true;
}

// ================================================================
//  find_or_create_overlay_window
//  Primary: piggyback on Discord overlay window (WS_EX_LAYERED already set).
//  Fallback: create our own transparent layered window.
// ================================================================
bool c_overlay::find_or_create_overlay_window()
{
    // --- Try Discord overlay ---
    overlay_window = FindWindowA("Chrome_WidgetWin_1", "Discord Overlay");
    if (overlay_window) {
        // Extend style so we render on top transparently
        LONG_PTR style = GetWindowLongPtrA(overlay_window, GWL_EXSTYLE);
        style |= WS_EX_LAYERED | WS_EX_TRANSPARENT;
        SetWindowLongPtrA(overlay_window, GWL_EXSTYLE, style);
        SetLayeredWindowAttributes(overlay_window, RGB(0,0,0), 0, LWA_COLORKEY);
        ShowWindow(overlay_window, SW_SHOW);
        return true;
    }

    // --- Fallback: create own transparent window ---
    WNDCLASSEXA wc{};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = wnd_proc;
    wc.hInstance     = GetModuleHandleA(nullptr);
    wc.lpszClassName = "zero_r6_overlay";
    RegisterClassExA(&wc);

    overlay_window = CreateWindowExA(
        WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT,
        wc.lpszClassName,
        nullptr,
        WS_POPUP,
        rect.left, rect.top, width, height,
        nullptr, nullptr, wc.hInstance, nullptr);

    if (!overlay_window) return false;

    // Transparent click-through; black = transparent key
    SetLayeredWindowAttributes(overlay_window, RGB(0,0,0), 0, LWA_COLORKEY);

    // DWM: extend frame so we get true per-pixel alpha
    MARGINS m = { -1, -1, -1, -1 };
    DwmExtendFrameIntoClientArea(overlay_window, &m);

    ShowWindow(overlay_window, SW_SHOW);
    UpdateWindow(overlay_window);
    return true;
}

// ================================================================
//  create_device — DX11 swapchain on overlay_window
// ================================================================
bool c_overlay::create_device()
{
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferDesc.Width            = static_cast<UINT>(width);
    sd.BufferDesc.Height           = static_cast<UINT>(height);
    sd.BufferDesc.RefreshRate      = { 0, 1 };
    sd.BufferDesc.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.SampleDesc.Count            = 1;
    sd.SampleDesc.Quality          = 0;
    sd.BufferUsage                 = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount                 = 2;
    sd.OutputWindow                = overlay_window;
    sd.Windowed                    = TRUE;
    sd.SwapEffect                  = DXGI_SWAP_EFFECT_DISCARD;
    sd.Flags                       = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;

    UINT flags = 0;
#ifdef _DEBUG
    flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

    return !FAILED(D3D11CreateDeviceAndSwapChain(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        flags,
        nullptr, 0,
        D3D11_SDK_VERSION,
        &sd,
        &swap_chain,
        &device,
        nullptr,
        &device_context));
}

// ================================================================
//  create_render_target
// ================================================================
bool c_overlay::create_render_target()
{
    ID3D11Texture2D* back = nullptr;
    if (FAILED(swap_chain->GetBuffer(0, IID_PPV_ARGS(&back)))) return false;
    HRESULT hr = device->CreateRenderTargetView(back, nullptr, &target_view);
    back->Release();
    return !FAILED(hr);
}

void c_overlay::rebuild_render_target()
{
    if (target_view) { target_view->Release(); target_view = nullptr; }
    swap_chain->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, 0);
    create_render_target();
}

// ================================================================
//  init_imgui
// ================================================================
bool c_overlay::init_imgui()
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename  = nullptr;   // no imgui.ini

    apply_dark_theme();

    if (!ImGui_ImplWin32_Init(overlay_window)) return false;
    if (!ImGui_ImplDX11_Init(device, device_context)) return false;

    font = io.Fonts->AddFontDefault();
    return true;
}

// ================================================================
//  apply_dark_theme  —  flat dark palette
// ================================================================
void c_overlay::apply_dark_theme()
{
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();

    s.WindowRounding    = 4.f;
    s.FrameRounding     = 3.f;
    s.GrabRounding      = 3.f;
    s.ScrollbarRounding = 3.f;
    s.WindowBorderSize  = 1.f;
    s.FrameBorderSize   = 0.f;
    s.WindowPadding     = { 10.f, 10.f };
    s.FramePadding      = { 6.f, 3.f };
    s.ItemSpacing       = { 6.f, 4.f };

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]         = { 0.08f, 0.08f, 0.09f, 0.95f };
    c[ImGuiCol_Header]           = { 0.20f, 0.20f, 0.22f, 1.f   };
    c[ImGuiCol_HeaderHovered]    = { 0.26f, 0.26f, 0.28f, 1.f   };
    c[ImGuiCol_HeaderActive]     = { 0.14f, 0.14f, 0.16f, 1.f   };
    c[ImGuiCol_Button]           = { 0.20f, 0.20f, 0.22f, 1.f   };
    c[ImGuiCol_ButtonHovered]    = { 0.28f, 0.28f, 0.30f, 1.f   };
    c[ImGuiCol_ButtonActive]     = { 0.14f, 0.14f, 0.16f, 1.f   };
    c[ImGuiCol_FrameBg]          = { 0.14f, 0.14f, 0.16f, 1.f   };
    c[ImGuiCol_FrameBgHovered]   = { 0.20f, 0.20f, 0.22f, 1.f   };
    c[ImGuiCol_FrameBgActive]    = { 0.10f, 0.10f, 0.12f, 1.f   };
    c[ImGuiCol_Tab]              = { 0.14f, 0.14f, 0.16f, 1.f   };
    c[ImGuiCol_TabHovered]       = { 0.28f, 0.28f, 0.30f, 1.f   };
    c[ImGuiCol_TabActive]        = { 0.20f, 0.20f, 0.22f, 1.f   };
    c[ImGuiCol_TitleBg]          = { 0.06f, 0.06f, 0.07f, 1.f   };
    c[ImGuiCol_TitleBgActive]    = { 0.08f, 0.08f, 0.09f, 1.f   };
    c[ImGuiCol_CheckMark]        = { 0.50f, 0.80f, 0.50f, 1.f   };
    c[ImGuiCol_SliderGrab]       = { 0.40f, 0.40f, 0.42f, 1.f   };
    c[ImGuiCol_SliderGrabActive] = { 0.60f, 0.60f, 0.62f, 1.f   };
    c[ImGuiCol_Separator]        = { 0.20f, 0.20f, 0.22f, 1.f   };
}

// ================================================================
//  setup
// ================================================================
bool c_overlay::setup()
{
    if (!find_game_window())             return false;
    if (!find_or_create_overlay_window())return false;
    if (!create_device())               return false;
    if (!create_render_target())        return false;
    if (!init_imgui())                  return false;
    return true;
}

// ================================================================
//  run  —  blocking render loop
// ================================================================
bool c_overlay::run()
{
    bool done = false;

    while (!done) {
        while (PeekMessageA(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
            if (msg.message == WM_QUIT) done = true;
        }
        if (done) break;

        // ---- Auto-resize if game window moved / resized ----
        RECT cur{};
        if (GetWindowRect(game_window, &cur)) {
            int nw = cur.right - cur.left;
            int nh = cur.bottom - cur.top;
            if (nw != width || nh != height) {
                width  = nw; height = nh;
                SetWindowPos(overlay_window, nullptr,
                             cur.left, cur.top, width, height,
                             SWP_NOZORDER);
                rebuild_render_target();
            }
        }

        // ---- INSERT: toggle menu + mouse input mode ----
        static bool insert_prev = false;
        bool insert_now = (GetAsyncKeyState(VK_INSERT) & 0x8000) != 0;
        if (insert_now && !insert_prev) {
            menu::toggle();
            // Allow mouse input when menu is open
            LONG_PTR style = GetWindowLongPtrA(overlay_window, GWL_EXSTYLE);
            if (menu::g_open)
                style &= ~WS_EX_TRANSPARENT;
            else
                style |= WS_EX_TRANSPARENT;
            SetWindowLongPtrA(overlay_window, GWL_EXSTYLE, style);
        }
        insert_prev = insert_now;

        // ---- ImGui frame ----
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        ImDrawList* bg = ImGui::GetBackgroundDrawList();

        // ESP
        esp::render(bg, static_cast<float>(width), static_cast<float>(height));

        // FOV circle
        if (g_cfg.aimbot.draw_fov) {
            float fov_px = (g_cfg.aimbot.fov / 90.f) * (width * 0.5f);
            bg->AddCircle(
                { width * 0.5f, height * 0.5f },
                fov_px,
                g_cfg.aimbot.fov_col.im(), 64, 1.f);
        }

        // Aimbot
        aimbot::tick(static_cast<float>(width), static_cast<float>(height));

        // Menu
        menu::render();

        // ---- Present — Present(0,0) = no vsync, no flags ----
        ImGui::Render();
        const float cc[4] = { 0.f, 0.f, 0.f, 0.f };
        device_context->OMSetRenderTargets(1, &target_view, nullptr);
        device_context->ClearRenderTargetView(target_view, cc);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        swap_chain->Present(0, 0);
    }

    cleanup();
    return true;
}

// ================================================================
//  cleanup
// ================================================================
void c_overlay::cleanup()
{
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();

    if (target_view)   { target_view->Release();   target_view   = nullptr; }
    if (device_context){ device_context->Release(); device_context= nullptr; }
    if (device)        { device->Release();         device        = nullptr; }
    if (swap_chain)    { swap_chain->Release();     swap_chain    = nullptr; }

    if (overlay_window) DestroyWindow(overlay_window);
}
