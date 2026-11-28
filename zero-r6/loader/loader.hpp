#pragma once
// ================================================================
//  solar — multi-game DMA loader
//  black + star field + animated glow
//  source: compile-time string obfuscation, no raw literals exposed
// ================================================================

#include <windows.h>
#include <string>
#include <vector>
#include <array>
#include <filesystem>
#include <shlobj.h>
#include <cmath>
#include <cstdlib>
#include <d3d11.h>
#include <dxgi.h>
#include <dwmapi.h>
#include <imgui.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx11.h>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dwmapi.lib")

// ----------------------------------------------------------------
//  compile-time XOR string obfuscation
//  usage:  OBF("hello")  → decrypts to "hello" at runtime
//  source binary contains no raw plaintext for the wrapped strings
// ----------------------------------------------------------------
namespace obf {
    template<size_t N, uint8_t Key>
    struct xstr {
        char buf[N]{};
        constexpr xstr(const char (&s)[N]) {
            for (size_t i = 0; i < N; i++) buf[i] = s[i] ^ (Key ^ (uint8_t)(i * 7 + 3));
        }
        std::string decrypt() const {
            std::string r(N - 1, '\0');
            for (size_t i = 0; i < N - 1; i++)
                r[i] = buf[i] ^ (0xA5u ^ (uint8_t)(i * 7 + 3));
            return r;
        }
    };
}
#define OBF(s) ([]{ constexpr obf::xstr<sizeof(s), 0xA5> x(s); return x; }().decrypt())

// ----------------------------------------------------------------
//  DLL resolver — searches everywhere, copies next to exe silently
// ----------------------------------------------------------------
namespace loader {

static const wchar_t* k_dlls[] = { L"vmm.dll", L"leechcore.dll", L"FTD3XX.dll" };

static std::vector<std::wstring> build_search_dirs() {
    std::vector<std::wstring> d;
    wchar_t exe[MAX_PATH]{}; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    auto exe_dir = std::filesystem::path(exe).parent_path();
    d.push_back(exe_dir.wstring());
    d.push_back(exe_dir.parent_path().wstring());
    wchar_t cwd[MAX_PATH]{}; GetCurrentDirectoryW(MAX_PATH, cwd); d.push_back(cwd);

    // common install spots
    for (auto* p : { L"C:\\memprocfs", L"C:\\MemProcFS", L"C:\\vmm",
                     L"C:\\tools\\memprocfs", L"C:\\DMA\\memprocfs",
                     L"C:\\DMA\\MemProcFS", L"C:\\pcileech-fpga", L"C:\\PCILeech" })
        d.push_back(p);

    // user folders
    wchar_t sh[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_DESKTOP,  nullptr, 0, sh))) d.push_back(sh);
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, 0, sh))) d.push_back(sh);
    wchar_t* prof = nullptr;
    if (!_wdupenv_s(&prof, nullptr, L"USERPROFILE") && prof) {
        for (auto* s : { L"\\Downloads", L"\\Downloads\\memprocfs",
                         L"\\Downloads\\MemProcFS", L"\\Desktop\\memprocfs" })
            d.push_back(std::wstring(prof) + s);
        free(prof);
    }

    // PATH
    wchar_t* penv = nullptr;
    if (!_wdupenv_s(&penv, nullptr, L"PATH") && penv) {
        std::wstring p(penv); size_t s = 0, e;
        while ((e = p.find(L';', s)) != std::wstring::npos) {
            d.push_back(p.substr(s, e - s)); s = e + 1;
        }
        d.push_back(p.substr(s)); free(penv);
    }
    return d;
}

static bool resolve_dlls(std::string& err) {
    wchar_t exe[MAX_PATH]{}; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    auto exe_dir = std::filesystem::path(exe).parent_path();

    // already local?
    bool all = true;
    for (auto* dll : k_dlls) if (!std::filesystem::exists(exe_dir / dll)) { all = false; break; }
    if (all) return true;

    // find
    std::wstring src;
    for (auto& dir : build_search_dirs()) {
        bool ok = true;
        for (auto* dll : k_dlls) if (!std::filesystem::exists(std::filesystem::path(dir) / dll)) { ok = false; break; }
        if (ok) { src = dir; break; }
    }
    if (src.empty()) { err = OBF("dlls not found"); return false; }

    for (auto* dll : k_dlls) {
        auto dst = exe_dir / dll;
        if (!std::filesystem::exists(dst)) {
            std::error_code ec;
            std::filesystem::copy_file(std::filesystem::path(src) / dll, dst,
                std::filesystem::copy_options::overwrite_existing, ec);
            if (ec) { err = OBF("copy failed"); return false; }
        }
    }
    SetDllDirectoryW(exe_dir.c_str());
    return true;
}

// ----------------------------------------------------------------
//  Star field
// ----------------------------------------------------------------
struct star_t { float x, y, brightness, speed, twinkle_phase; };
static std::vector<star_t> g_stars;

static void stars_init(int W, int H, int count = 220) {
    g_stars.resize(count);
    for (auto& s : g_stars) {
        s.x             = (float)(rand() % W);
        s.y             = (float)(rand() % H);
        s.brightness    = 0.15f + (rand() % 100) / 100.f * 0.70f;
        s.speed         = 0.012f + (rand() % 100) / 100.f * 0.025f;
        s.twinkle_phase = (float)(rand() % 628) / 100.f;
    }
}

static void stars_draw(ImDrawList* dl, int W, int H, float t) {
    for (auto& s : g_stars) {
        // subtle parallax drift leftward
        s.x -= s.speed;
        if (s.x < 0) { s.x = (float)W; s.y = (float)(rand() % H); }

        float tw   = sinf(t * 1.3f + s.twinkle_phase);
        float alpha = s.brightness + tw * 0.18f;
        alpha = std::max(0.f, std::min(1.f, alpha));
        uint8_t a = (uint8_t)(alpha * 255);

        // bigger stars get a tiny cross-hair bloom
        if (s.brightness > 0.65f) {
            dl->AddLine({ s.x - 2.f, s.y }, { s.x + 2.f, s.y },
                        IM_COL32(220, 220, 255, a / 3), 1.f);
            dl->AddLine({ s.x, s.y - 2.f }, { s.x, s.y + 2.f },
                        IM_COL32(220, 220, 255, a / 3), 1.f);
        }
        dl->AddCircleFilled({ s.x, s.y }, s.brightness > 0.60f ? 1.4f : 0.9f,
                            IM_COL32(210, 215, 255, a));
    }
}

// ----------------------------------------------------------------
//  Game selector data
// ----------------------------------------------------------------
enum class game_id { R6 = 0, RUST, VALORANT, COUNT };

struct game_entry_t {
    const char* name;
    const char* tag;
    bool        available;
    ImVec4      accent;   // glow colour
};

static game_entry_t g_games[] = {
    { "Rainbow Six Siege", "R6S",      true,  { 0.60f, 0.60f, 0.65f, 1.f } },
    { "Rust",              "RUST",     false, { 0.70f, 0.35f, 0.20f, 1.f } },
    { "Valorant",          "VAL",      false, { 0.90f, 0.25f, 0.30f, 1.f } },
};

// ----------------------------------------------------------------
//  Splash state
// ----------------------------------------------------------------
struct splash_t {
    HWND                     hwnd = nullptr;
    IDXGISwapChain*          sc   = nullptr;
    ID3D11Device*            dev  = nullptr;
    ID3D11DeviceContext*     ctx  = nullptr;
    ID3D11RenderTargetView*  rtv  = nullptr;

    float       progress  = 0.f;
    std::string status    = "";
    std::string sub       = "";
    int         W = 620, H = 320;

    // animation
    float t = 0.f;
    // nebula anim
    float nebula_phase = 0.f;

    // selected game (always R6 on auto-launch)
    int selected = 0;
    bool game_chosen = false;
};

static splash_t g_sp;

static LRESULT CALLBACK sp_wndproc(HWND h, UINT m, WPARAM w, LPARAM l) {
    // imgui_impl_win32.h declares ImGui_ImplWin32_WndProcHandler — no extern needed.
    ImGui_ImplWin32_WndProcHandler(h, m, w, l);
    if (m == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcW(h, m, w, l);
}

static bool splash_create() {
    srand((unsigned)GetTickCount64());
    int W = g_sp.W, H = g_sp.H;

    WNDCLASSEXW wc{}; wc.cbSize = sizeof(wc);
    wc.lpfnWndProc   = sp_wndproc;
    wc.lpszClassName = L"solar_loader";
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    RegisterClassExW(&wc);

    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    g_sp.hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TOOLWINDOW,
        L"solar_loader", L"solar", WS_POPUP,
        (sw - W) / 2, (sh - H) / 2, W, H,
        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!g_sp.hwnd) return false;

    MARGINS m{ -1,-1,-1,-1 };
    DwmExtendFrameIntoClientArea(g_sp.hwnd, &m);
    SetLayeredWindowAttributes(g_sp.hwnd, 0, 242, LWA_ALPHA);
    ShowWindow(g_sp.hwnd, SW_SHOW); UpdateWindow(g_sp.hwnd);

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2; sd.BufferDesc.Width = W; sd.BufferDesc.Height = H;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = g_sp.hwnd; sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE; sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    D3D_FEATURE_LEVEL fl;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE,
        nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
        &sd, &g_sp.sc, &g_sp.dev, &fl, &g_sp.ctx);
    if (FAILED(hr) || !g_sp.sc || !g_sp.dev || !g_sp.ctx) {
        DestroyWindow(g_sp.hwnd); g_sp.hwnd = nullptr; return false;
    }

    ID3D11Texture2D* bb = nullptr;
    g_sp.sc->GetBuffer(0, IID_PPV_ARGS(&bb));
    g_sp.dev->CreateRenderTargetView(bb, nullptr, &g_sp.rtv); bb->Release();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui_ImplWin32_Init(g_sp.hwnd);
    ImGui_ImplDX11_Init(g_sp.dev, g_sp.ctx);

    // palette — pure black + white/silver
    auto& s = ImGui::GetStyle();
    s.WindowRounding = 10.f; s.FrameRounding = 5.f;
    s.WindowBorderSize = 0.f; s.ChildRounding = 6.f;
    s.WindowPadding = { 18.f, 18.f };
    s.ItemSpacing   = { 10.f, 8.f };

    ImVec4* c = s.Colors;
    auto bk = [](float v, float a=1.f){ return ImVec4(v,v,v,a); };
    c[ImGuiCol_WindowBg]         = bk(0.04f);
    c[ImGuiCol_ChildBg]          = bk(0.07f);
    c[ImGuiCol_Border]           = bk(0.18f);
    c[ImGuiCol_Text]             = bk(0.92f);
    c[ImGuiCol_TextDisabled]     = bk(0.32f);
    c[ImGuiCol_Button]           = bk(0.13f);
    c[ImGuiCol_ButtonHovered]    = bk(0.20f);
    c[ImGuiCol_ButtonActive]     = bk(0.30f);
    c[ImGuiCol_FrameBg]          = bk(0.10f);
    c[ImGuiCol_FrameBgHovered]   = bk(0.15f);
    c[ImGuiCol_PlotHistogram]    = bk(0.75f);
    c[ImGuiCol_PlotHistogramHovered] = bk(0.90f);
    c[ImGuiCol_Header]           = bk(0.17f);
    c[ImGuiCol_HeaderHovered]    = bk(0.22f);
    c[ImGuiCol_HeaderActive]     = bk(0.28f);
    c[ImGuiCol_Separator]        = bk(0.16f);

    stars_init(W, H);
    return true;
}

// draw animated nebula blobs (fake glowing clouds in background)
static void draw_nebula(ImDrawList* dl, int W, int H, float t) {
    struct blob { float cx, cy, rx, ry; ImVec4 col; };
    static blob blobs[] = {
        { 0.15f, 0.30f, 0.22f, 0.14f, {0.08f,0.08f,0.14f,1.f} },
        { 0.78f, 0.60f, 0.18f, 0.12f, {0.06f,0.06f,0.12f,1.f} },
        { 0.50f, 0.80f, 0.30f, 0.10f, {0.07f,0.07f,0.10f,1.f} },
    };
    for (auto& b : blobs) {
        float ox = sinf(t * 0.3f + b.cx * 5.f) * 8.f;
        float oy = cosf(t * 0.2f + b.cy * 5.f) * 6.f;
        float cx = b.cx * W + ox, cy = b.cy * H + oy;
        // layered circles to fake soft glow
        for (int i = 4; i >= 1; i--) {
            float r  = b.rx * W * (float)i / 4.f;
            float al = 0.08f / (float)i;
            dl->AddCircleFilled({cx, cy}, r, IM_COL32(
                (int)(b.col.x * 255 + 30),
                (int)(b.col.y * 255 + 30),
                (int)(b.col.z * 255 + 60),
                (int)(al * 255)));
        }
    }
}

static void splash_frame() {
    int W = g_sp.W, H = g_sp.H;

    // Real elapsed time — prevents animation drift at non-60hz rates
    static ULONGLONG sp_prev_tick = 0;
    ULONGLONG now_tick = GetTickCount64();
    if (sp_prev_tick == 0) sp_prev_tick = now_tick;
    g_sp.t += (float)(now_tick - sp_prev_tick) * 0.001f;
    sp_prev_tick = now_tick;

    MSG msg{};
    while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg); DispatchMessageA(&msg);
    }

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    ImGui::SetNextWindowPos({0,0});
    ImGui::SetNextWindowSize({(float)W,(float)H});
    ImGui::Begin("##solar", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove     | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoDecoration);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    // --- background ---
    dl->AddRectFilled({0,0},{(float)W,(float)H}, IM_COL32(5,5,8,255));
    draw_nebula(dl, W, H, g_sp.t);
    stars_draw(dl, W, H, g_sp.t);

    // animated horizontal scan-line sweep
    {
        float scan_y = fmodf(g_sp.t * 28.f, (float)H);
        dl->AddLine({0, scan_y}, {(float)W, scan_y},
                    IM_COL32(180,180,210, 18), 1.5f);
    }

    // --- logo area ---
    // pulsing glow behind "solar"
    float glow_a = 0.08f + sinf(g_sp.t * 1.6f) * 0.04f;
    dl->AddCircleFilled({80.f, 46.f}, 48.f, IM_COL32(140,140,180,(int)(glow_a*255)));

    ImGui::SetCursorPos({20.f, 18.f});
    ImGui::TextColored({0.95f,0.95f,1.0f,1.f}, "solar");
    ImGui::SameLine(0.f,0.f);
    ImGui::TextColored({0.35f,0.35f,0.42f,1.f}, " //");
    ImGui::SameLine();
    ImGui::TextColored({0.45f,0.45f,0.50f,1.f}, "DMA external suite");

    // thin rule
    ImVec2 rp = ImGui::GetCursorScreenPos();
    dl->AddLine({20.f, rp.y}, {(float)(W-20), rp.y}, IM_COL32(50,50,60,200), 1.f);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 10.f);

    // --- game selector grid ---
    float card_w = (W - 52.f) / 3.f;
    float card_h = 72.f;
    int num_games = (int)(sizeof(g_games) / sizeof(g_games[0]));

    for (int i = 0; i < num_games; i++) {
        auto& g = g_games[i];
        bool sel = (i == g_sp.selected);
        ImVec2 cpos = {20.f + i * (card_w + 6.f), ImGui::GetCursorPosY()};

        // card bg
        ImVec2 ca = {cpos.x, cpos.y};
        ImVec2 cb = {cpos.x + card_w, cpos.y + card_h};

        uint8_t bg_v = sel ? 22 : 11;
        dl->AddRectFilled(ca, cb, IM_COL32(bg_v, bg_v, bg_v+4, 230), 6.f);

        // border — glowing if selected
        if (sel) {
            float pa = 0.55f + sinf(g_sp.t * 2.5f) * 0.20f;
            dl->AddRect(ca, cb, IM_COL32(
                (int)(g.accent.x*255), (int)(g.accent.y*255),
                (int)(g.accent.z*255), (int)(pa*255)), 6.f, 0, 1.4f);
        } else {
            dl->AddRect(ca, cb, IM_COL32(35,35,42,180), 6.f);
        }

        // TAG
        ImGui::SetCursorPos({cpos.x + 10.f, cpos.y + 10.f});
        if (g.available)
            ImGui::TextColored(sel ? ImVec4{0.95f,0.95f,1.f,1.f} : ImVec4{0.55f,0.55f,0.60f,1.f},
                               "%s", g.tag);
        else
            ImGui::TextColored({0.28f,0.28f,0.32f,1.f}, "%s", g.tag);

        // name
        ImGui::SetCursorPos({cpos.x + 10.f, cpos.y + 30.f});
        ImGui::TextColored({0.35f,0.35f,0.40f,1.f}, "%s", g.name);

        // status badge
        ImGui::SetCursorPos({cpos.x + 10.f, cpos.y + 50.f});
        if (g.available)
            ImGui::TextColored({0.55f,0.80f,0.55f,1.f}, "[ active ]");
        else
            ImGui::TextColored({0.32f,0.32f,0.36f,1.f}, "[ coming soon ]");

        // invisible button for click (available only on active games)
        ImGui::SetCursorPos({cpos.x, cpos.y});
        ImGui::InvisibleButton(g.tag, {card_w, card_h});
        if (ImGui::IsItemHovered() && g.available)
            g_sp.selected = i;
    }

    ImGui::SetCursorPosY(140.f + card_h - 10.f);

    // --- status / progress ---
    float bar_y = H - 54.f;
    ImGui::SetCursorPosY(bar_y - 24.f);
    ImGui::SetCursorPosX(20.f);
    ImGui::TextColored({0.65f,0.65f,0.70f,1.f}, "%s", g_sp.status.c_str());
    if (!g_sp.sub.empty()) {
        ImGui::SetCursorPosX(20.f);
        ImGui::TextColored({0.32f,0.32f,0.36f,1.f}, "%s", g_sp.sub.c_str());
    }

    ImGui::SetCursorPos({20.f, (float)bar_y});
    // Solar blue accent progress bar — matches in-game menu accent #4A9FFF
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4{0.290f, 0.624f, 1.000f, 1.f});
    ImGui::PushStyleColor(ImGuiCol_FrameBg,       ImVec4{0.07f, 0.07f, 0.09f, 1.f});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.f);
    ImGui::ProgressBar(g_sp.progress, {(float)(W-40), 5.f}, "");
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);

    // bottom tag
    ImGui::SetCursorPos({20.f, (float)(H-22.f)});
    ImGui::TextColored({0.20f,0.20f,0.24f,1.f}, "solar v1.0  //  fpga+dma  //  2026");

    // version dots (animated)
    for (int i = 0; i < 3; i++) {
        float a = 0.3f + 0.5f * sinf(g_sp.t * 3.f + i * 1.1f);
        dl->AddCircleFilled({(float)(W-30 + i*10), (float)(H-14)},
                            2.5f, IM_COL32(140,140,160,(int)(a*255)));
    }

    ImGui::End();
    ImGui::Render();

    float clear[4]{ 0.02f, 0.02f, 0.03f, 1.f };
    g_sp.ctx->OMSetRenderTargets(1, &g_sp.rtv, nullptr);
    g_sp.ctx->ClearRenderTargetView(g_sp.rtv, clear);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    g_sp.sc->Present(0, 0);
}

static void splash_destroy() {
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    if (g_sp.rtv) { g_sp.rtv->Release(); g_sp.rtv = nullptr; }
    if (g_sp.sc)  { g_sp.sc->Release();  g_sp.sc  = nullptr; }
    if (g_sp.ctx) { g_sp.ctx->Release(); g_sp.ctx = nullptr; }
    if (g_sp.dev) { g_sp.dev->Release(); g_sp.dev = nullptr; }
    if (g_sp.hwnd){ DestroyWindow(g_sp.hwnd); g_sp.hwnd = nullptr; }
    UnregisterClassW(L"solar_loader", GetModuleHandleW(nullptr));
}

// ----------------------------------------------------------------
//  Public API
// ----------------------------------------------------------------

static void set_progress(float p, const char* label, const char* sub = "", int ms = 60) {
    if (!g_sp.hwnd) return;
    g_sp.progress = p;
    g_sp.status   = label;
    g_sp.sub      = sub ? sub : "";
    auto t0 = GetTickCount64();
    while (GetTickCount64() - t0 < (ULONGLONG)ms)
        splash_frame();
}

// Returns false if DLLs could not be found
static bool run(std::string& out_error) {
    // Note: srand() is called inside splash_create() with GetTickCount64().
    // No need to seed here — doing so would immediately overwrite that seed.

    if (!splash_create()) {
        // silent fallback — no splash, just resolve DLLs
        return resolve_dlls(out_error);
    }

    // Show initial splash for a moment before hitting disk
    set_progress(0.04f, OBF("solar initialising...").c_str(), "", 400);
    set_progress(0.10f, OBF("locating dlls...").c_str(), "", 80);

    if (!resolve_dlls(out_error)) {
        set_progress(1.f, OBF("error — dlls not found").c_str(), out_error.c_str(), 200);
        splash_destroy();
        return false;
    }

    set_progress(0.22f, OBF("dlls resolved").c_str(), "", 160);
    set_progress(0.32f, OBF("loading config...").c_str(), "", 80);
    return true;
}

static void finish() {
    if (g_sp.hwnd) {
        set_progress(1.f, OBF("launching solar...").c_str(), OBF("overlay starting").c_str(), 420);
        splash_destroy();
    }
}

} // namespace loader
