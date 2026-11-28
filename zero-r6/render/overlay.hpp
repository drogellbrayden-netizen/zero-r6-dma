#pragma once
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include "../dependencies/imgui/imgui.h"
#include "../dependencies/imgui/imgui_impl_win32.h"
#include "../dependencies/imgui/imgui_impl_dx11.h"

// Forward declaration for ImGui's WndProc hook
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

class c_overlay
{
public:
    // ---- State ----
    HWND      game_window    = nullptr;
    HWND      overlay_window = nullptr;
    RECT      rect           = {};
    int       width          = 1920;
    int       height         = 1080;

    // ---- DX11 ----
    IDXGISwapChain*         swap_chain    = nullptr;
    ID3D11Device*           device        = nullptr;
    ID3D11DeviceContext*    device_context= nullptr;
    ID3D11RenderTargetView* target_view   = nullptr;

    // ---- ImGui ----
    ImFont* font      = nullptr;
    MSG     msg       = {};

    // ---- Lifecycle ----
    bool setup();
    bool run();         // blocking render loop; returns when WM_QUIT
    void cleanup();

private:
    bool find_game_window();
    bool find_or_create_overlay_window();
    bool create_device();
    bool create_render_target();
    bool init_imgui();
    void rebuild_render_target();
    void apply_dark_theme();

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    // True only when we created the overlay window ourselves (fallback path).
    // False when piggybacking on Discord's window — we must NOT DestroyWindow that.
    bool m_window_owned = false;
};

inline c_overlay g_overlay;
