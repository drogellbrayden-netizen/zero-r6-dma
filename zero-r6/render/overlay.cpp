#include "overlay.hpp"
#include "../features/esp.hpp"
#include "../features/aimbot.hpp"
#include "../render/menu.hpp"
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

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
//  On a DMA second-PC the gaming process (RainbowSix.exe) lives on
//  the target machine — it is NOT running here.  Instead we cover the
//  DMA PC's own full primary monitor so the overlay fills the screen.
// ================================================================
bool c_overlay::find_game_window()
{
    // Desktop window covers the full virtual screen on the DMA PC.
    // We use it only as a size reference for auto-resize tracking in run().
    game_window = GetDesktopWindow();
    if (!game_window) return false;

    // Primary monitor resolution
    width  = GetSystemMetrics(SM_CXSCREEN);
    height = GetSystemMetrics(SM_CYSCREEN);

    rect.left   = 0;
    rect.top    = 0;
    rect.right  = width;
    rect.bottom = height;

    return (width > 0 && height > 0);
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
        // Extend style so we render on top transparently.
        // We do NOT own this window — cleanup() must not call DestroyWindow on it.
        m_window_owned = false;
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
    wc.lpszClassName = "solar_overlay";
    RegisterClassExA(&wc);

    overlay_window = CreateWindowExA(
        WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT,
        wc.lpszClassName,
        nullptr,
        WS_POPUP,
        rect.left, rect.top, width, height,
        nullptr, nullptr, wc.hInstance, nullptr);

    if (!overlay_window) return false;
    m_window_owned = true;  // we created it; cleanup() may safely destroy it

    // DMA second-PC overlay: the game runs on the gaming PC and is captured via
    // an HDMI capture card and displayed fullscreen on this machine.  The overlay
    // window sits TOPMOST on top of the capture feed — WS_EX_TOPMOST is already
    // set in CreateWindowExA above.
    //
    // Transparency via LWA_COLORKEY: every pixel we clear to pure black
    // (the key colour) is punched out, letting the capture feed show through.
    // We deliberately do NOT call DwmExtendFrameIntoClientArea here — DWM
    // per-pixel alpha compositing fights with LWA_COLORKEY and prevents the
    // key from firing, leaving a solid black background that covers the feed.
    SetLayeredWindowAttributes(overlay_window, RGB(0, 0, 0), 0, LWA_COLORKEY);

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
//  apply_dark_theme  —  solar black palette
//  Matches the loader aesthetic: void-black bg, star-white text,
//  silver-grey chrome, cool-blue accent glow on interactive elements.
// ================================================================
void c_overlay::apply_dark_theme()
{
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();

    // --- Shape ---
    s.WindowRounding    = 6.f;
    s.ChildRounding     = 4.f;
    s.FrameRounding     = 4.f;
    s.GrabRounding      = 4.f;
    s.PopupRounding     = 4.f;
    s.ScrollbarRounding = 4.f;
    s.TabRounding       = 4.f;
    s.WindowBorderSize  = 1.f;
    s.FrameBorderSize   = 0.f;
    s.PopupBorderSize   = 1.f;

    // --- Spacing ---
    s.WindowPadding  = { 12.f, 10.f };
    s.FramePadding   = {  7.f,  3.f };
    s.ItemSpacing    = {  7.f,  5.f };
    s.ItemInnerSpacing = { 5.f, 4.f };
    s.IndentSpacing  = 18.f;
    s.ScrollbarSize  = 10.f;
    s.GrabMinSize    = 10.f;

    // --- Palette ---
    // void black   #03030A  → 0.012, 0.012, 0.039
    // panel black  #090912  → 0.035, 0.035, 0.071
    // element bg   #0F0F1E  → 0.059, 0.059, 0.118
    // border       #1C1C2E  → 0.110, 0.110, 0.180
    // text white   #E8EAF0  → 0.910, 0.918, 0.940
    // text dim     #7E8299  → 0.494, 0.510, 0.600
    // accent blue  #4A9FFF  → 0.290, 0.624, 1.000
    // accent glow  #2D6CBF  → 0.176, 0.424, 0.750

    ImVec4* c = s.Colors;

    // Backgrounds
    c[ImGuiCol_WindowBg]          = { 0.035f, 0.035f, 0.071f, 0.97f };
    c[ImGuiCol_ChildBg]           = { 0.012f, 0.012f, 0.039f, 0.60f };
    c[ImGuiCol_PopupBg]           = { 0.035f, 0.035f, 0.071f, 0.98f };

    // Borders
    c[ImGuiCol_Border]            = { 0.110f, 0.110f, 0.180f, 1.f   };
    c[ImGuiCol_BorderShadow]      = { 0.000f, 0.000f, 0.000f, 0.f   };

    // Frames
    c[ImGuiCol_FrameBg]           = { 0.059f, 0.059f, 0.118f, 1.f   };
    c[ImGuiCol_FrameBgHovered]    = { 0.090f, 0.090f, 0.160f, 1.f   };
    c[ImGuiCol_FrameBgActive]     = { 0.040f, 0.040f, 0.090f, 1.f   };

    // Title bar
    c[ImGuiCol_TitleBg]           = { 0.012f, 0.012f, 0.039f, 1.f   };
    c[ImGuiCol_TitleBgActive]     = { 0.020f, 0.020f, 0.055f, 1.f   };
    c[ImGuiCol_TitleBgCollapsed]  = { 0.012f, 0.012f, 0.039f, 0.75f };

    // Scrollbar
    c[ImGuiCol_ScrollbarBg]       = { 0.012f, 0.012f, 0.039f, 1.f   };
    c[ImGuiCol_ScrollbarGrab]     = { 0.110f, 0.110f, 0.180f, 1.f   };
    c[ImGuiCol_ScrollbarGrabHovered] = { 0.176f, 0.424f, 0.750f, 1.f };
    c[ImGuiCol_ScrollbarGrabActive]  = { 0.290f, 0.624f, 1.000f, 1.f };

    // Check / radio
    c[ImGuiCol_CheckMark]         = { 0.290f, 0.624f, 1.000f, 1.f   };

    // Sliders
    c[ImGuiCol_SliderGrab]        = { 0.176f, 0.424f, 0.750f, 1.f   };
    c[ImGuiCol_SliderGrabActive]  = { 0.290f, 0.624f, 1.000f, 1.f   };

    // Buttons
    c[ImGuiCol_Button]            = { 0.059f, 0.059f, 0.118f, 1.f   };
    c[ImGuiCol_ButtonHovered]     = { 0.176f, 0.424f, 0.750f, 1.f   };
    c[ImGuiCol_ButtonActive]      = { 0.290f, 0.624f, 1.000f, 1.f   };

    // Headers (collapsing, selectables)
    c[ImGuiCol_Header]            = { 0.059f, 0.059f, 0.118f, 1.f   };
    c[ImGuiCol_HeaderHovered]     = { 0.110f, 0.280f, 0.520f, 1.f   };
    c[ImGuiCol_HeaderActive]      = { 0.176f, 0.424f, 0.750f, 1.f   };

    // Separators
    c[ImGuiCol_Separator]         = { 0.110f, 0.110f, 0.180f, 1.f   };
    c[ImGuiCol_SeparatorHovered]  = { 0.176f, 0.424f, 0.750f, 1.f   };
    c[ImGuiCol_SeparatorActive]   = { 0.290f, 0.624f, 1.000f, 1.f   };

    // Resize grip
    c[ImGuiCol_ResizeGrip]        = { 0.110f, 0.110f, 0.180f, 1.f   };
    c[ImGuiCol_ResizeGripHovered] = { 0.176f, 0.424f, 0.750f, 1.f   };
    c[ImGuiCol_ResizeGripActive]  = { 0.290f, 0.624f, 1.000f, 1.f   };

    // Tabs
    c[ImGuiCol_Tab]               = { 0.040f, 0.040f, 0.090f, 1.f   };
    c[ImGuiCol_TabHovered]        = { 0.176f, 0.424f, 0.750f, 1.f   };
    c[ImGuiCol_TabActive]         = { 0.059f, 0.059f, 0.118f, 1.f   };
    c[ImGuiCol_TabUnfocused]      = { 0.025f, 0.025f, 0.055f, 1.f   };
    c[ImGuiCol_TabUnfocusedActive]= { 0.040f, 0.040f, 0.090f, 1.f   };

    // Text
    c[ImGuiCol_Text]              = { 0.910f, 0.918f, 0.940f, 1.f   };
    c[ImGuiCol_TextDisabled]      = { 0.494f, 0.510f, 0.600f, 1.f   };

    // Nav highlight (keyboard focus)
    c[ImGuiCol_NavHighlight]      = { 0.290f, 0.624f, 1.000f, 1.f   };
    c[ImGuiCol_NavWindowingHighlight] = { 0.290f, 0.624f, 1.000f, 0.70f };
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

        // ---- Auto-resize if DMA PC monitor resolution changes ----
        // (rare, but handle gracefully — no game window to track on DMA PC)
        int nw = GetSystemMetrics(SM_CXSCREEN);
        int nh = GetSystemMetrics(SM_CYSCREEN);
        if (nw > 0 && nh > 0 && (nw != width || nh != height)) {
            width  = nw; height = nh;
            SetWindowPos(overlay_window, nullptr,
                         0, 0, width, height,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            rebuild_render_target();
        }

        // ---- INSERT: toggle menu ----
        static bool insert_prev  = false;
        bool insert_now = (GetAsyncKeyState(VK_INSERT) & 0x8000) != 0;
        if (insert_now && !insert_prev)
            menu::toggle();
        insert_prev = insert_now;

        // ---- Sync WS_EX_TRANSPARENT to menu open state every frame ----
        // The menu can close via its own X button (p_open flag), so we
        // cannot rely only on the INSERT edge — sync the style each frame.
        {
            static bool transparent_state = true;  // start click-through
            bool want_transparent = !menu::g_open;
            if (want_transparent != transparent_state) {
                LONG_PTR style = GetWindowLongPtrA(overlay_window, GWL_EXSTYLE);
                if (want_transparent)
                    style |= WS_EX_TRANSPARENT;
                else
                    style &= ~WS_EX_TRANSPARENT;
                SetWindowLongPtrA(overlay_window, GWL_EXSTYLE, style);
                transparent_state = want_transparent;
            }
        }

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
        // Clear to opaque black — this is the LWA_COLORKEY key colour.
        // Windows punches out every pixel that is exactly RGB(0,0,0), letting the
        // HDMI capture feed underneath show through.  Alpha=1 keeps DX11 happy;
        // the actual transparency is handled by the Win32 layered-window colorkey,
        // not by per-pixel alpha (DwmExtendFrameIntoClientArea is intentionally absent).
        const float cc[4] = { 0.f, 0.f, 0.f, 1.f };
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

    // Only destroy + unregister the window class if WE created the window.
    // When piggybacking on Discord's overlay, destroying that HWND is UB and
    // crashes Discord.  Calling UnregisterClassA prevents "class already exists"
    // errors if setup() is ever called again in the same process lifetime.
    if (overlay_window) {
        if (m_window_owned) {
            DestroyWindow(overlay_window);
            UnregisterClassA("solar_overlay", GetModuleHandleA(nullptr));
        }
        overlay_window  = nullptr;
        m_window_owned  = false;
    }
}
