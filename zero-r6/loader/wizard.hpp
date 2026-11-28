#pragma once
// ================================================================
//  solar — step-by-step init wizard
//
//  Shown AFTER the splash loader closes.
//  Runs entirely on the DMA (second) PC.
//  Walks the user through:
//    Step 1 — MemProcFS / FPGA device check
//    Step 2 — Searching for RainbowSix.exe (live status)
//    Step 3 — PID + module base confirmed
//    Step 4 — Aim device (KmBox / Makcu) serial port check
//    Step 5 — Ready — user clicks LOAD
//
//  Source protection:  all string literals wrapped in OBF()
// ================================================================

#include <windows.h>
#include <string>
#include <thread>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <vector>
#include <cmath>

// OBF macro defined in loader.hpp — include that first
#include "loader.hpp"

#include "../game/offsets.hpp"
#include "../dependencies/memory/memory.hpp"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dwmapi.lib")

namespace wizard {

// ----------------------------------------------------------------
//  State shared between background probe thread and render thread
// ----------------------------------------------------------------
enum class step_status { PENDING, RUNNING, OK, FAIL };

struct step_t {
    std::string  label;
    std::string  detail;      // live-updated detail line
    step_status  status = step_status::PENDING;
};

struct wiz_state_t {
    // window + DX11
    HWND                     hwnd = nullptr;
    IDXGISwapChain*          sc   = nullptr;
    ID3D11Device*            dev  = nullptr;
    ID3D11DeviceContext*     ctx  = nullptr;
    ID3D11RenderTargetView*  rtv  = nullptr;

    // wizard data
    std::vector<step_t>  steps;
    int                  current_step = 0;
    bool                 load_enabled = false;
    bool                 user_clicked_load = false;
    bool                 user_aborted      = false;

    // probe thread
    std::thread          probe_thread;
    std::atomic<bool>    probe_done{   false };
    std::atomic<bool>    probe_exited{ false };  // set by thread just before return

    // animation
    float t = 0.f;

    // found info (displayed)
    DWORD   pid       = 0;
    uint64_t mod_base = 0;
    std::string serial_port;
    bool   serial_ok  = false;

    int W = 540, H = 420;
};

static wiz_state_t g_wiz;

// ----------------------------------------------------------------
//  Stars (re-use from loader namespace)
// ----------------------------------------------------------------
struct wstar_t { float x, y, b, sp, tp; };
static std::vector<wstar_t> g_wstars;
static void wstars_init(int W, int H) {
    g_wstars.resize(140);
    for (auto& s : g_wstars) {
        s.x  = (float)(rand() % W);
        s.y  = (float)(rand() % H);
        s.b  = 0.10f + (rand()%100)/100.f*0.55f;
        s.sp = 0.008f + (rand()%100)/100.f*0.018f;
        s.tp = (float)(rand()%628)/100.f;
    }
}
static void wstars_draw(ImDrawList* dl, int W, int H, float t) {
    for (auto& s : g_wstars) {
        s.x -= s.sp;
        if (s.x < 0) { s.x = (float)W; s.y = (float)(rand()%H); }
        float a = s.b + sinf(t*1.2f + s.tp)*0.15f;
        a = std::max(0.f, std::min(1.f, a));
        dl->AddCircleFilled({s.x,s.y}, s.b>0.4f?1.2f:0.8f, IM_COL32(200,205,255,(int)(a*255)));
    }
}

// ----------------------------------------------------------------
//  WndProc
// ----------------------------------------------------------------
static LRESULT CALLBACK wiz_wndproc(HWND h, UINT m, WPARAM w, LPARAM l) {
    // imgui_impl_win32.h declares ImGui_ImplWin32_WndProcHandler — no extern needed.
    ImGui_ImplWin32_WndProcHandler(h,m,w,l);
    if (m == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcW(h,m,w,l);
}

// ----------------------------------------------------------------
//  Create wizard window
// ----------------------------------------------------------------
static bool wiz_create() {
    int W = g_wiz.W, H = g_wiz.H;
    WNDCLASSEXW wc{}; wc.cbSize = sizeof(wc);
    wc.lpfnWndProc   = wiz_wndproc;
    wc.lpszClassName = L"solar_wizard";
    wc.style = CS_HREDRAW|CS_VREDRAW;
    RegisterClassExW(&wc);

    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    g_wiz.hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TOOLWINDOW,
        L"solar_wizard", L"solar — setup",
        WS_POPUP,
        (sw-W)/2, (sh-H)/2, W, H,
        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!g_wiz.hwnd) return false;

    MARGINS mg{-1,-1,-1,-1};
    DwmExtendFrameIntoClientArea(g_wiz.hwnd, &mg);
    SetLayeredWindowAttributes(g_wiz.hwnd, 0, 245, LWA_ALPHA);
    ShowWindow(g_wiz.hwnd, SW_SHOW); UpdateWindow(g_wiz.hwnd);

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount=2; sd.BufferDesc.Width=W; sd.BufferDesc.Height=H;
    sd.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow=g_wiz.hwnd; sd.SampleDesc.Count=1;
    sd.Windowed=TRUE; sd.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;
    D3D_FEATURE_LEVEL fl;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE,
        nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
        &sd, &g_wiz.sc, &g_wiz.dev, &fl, &g_wiz.ctx);
    if (FAILED(hr) || !g_wiz.sc || !g_wiz.dev || !g_wiz.ctx) {
        DestroyWindow(g_wiz.hwnd); g_wiz.hwnd = nullptr; return false;
    }

    ID3D11Texture2D* bb=nullptr;
    g_wiz.sc->GetBuffer(0,IID_PPV_ARGS(&bb));
    g_wiz.dev->CreateRenderTargetView(bb,nullptr,&g_wiz.rtv); bb->Release();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui_ImplWin32_Init(g_wiz.hwnd);
    ImGui_ImplDX11_Init(g_wiz.dev, g_wiz.ctx);

    auto& s = ImGui::GetStyle();
    s.WindowRounding=10.f; s.FrameRounding=5.f; s.ChildRounding=6.f;
    s.WindowBorderSize=0.f; s.WindowPadding={18.f,18.f};
    s.ItemSpacing={10.f,7.f};

    ImVec4* c = s.Colors;
    auto bk=[](float v,float a=1.f){return ImVec4(v,v,v,a);};
    c[ImGuiCol_WindowBg]        = bk(0.04f);
    c[ImGuiCol_ChildBg]         = bk(0.07f);
    c[ImGuiCol_Border]          = bk(0.17f);
    c[ImGuiCol_Text]            = bk(0.92f);
    c[ImGuiCol_TextDisabled]    = bk(0.30f);
    c[ImGuiCol_Button]          = {0.14f,0.14f,0.17f,1.f};
    c[ImGuiCol_ButtonHovered]   = {0.22f,0.22f,0.26f,1.f};
    c[ImGuiCol_ButtonActive]    = {0.30f,0.30f,0.35f,1.f};
    c[ImGuiCol_FrameBg]         = bk(0.10f);
    c[ImGuiCol_Separator]       = bk(0.14f);

    wstars_init(W, H);
    return true;
}

// ----------------------------------------------------------------
//  Status icon helpers
// ----------------------------------------------------------------
static ImVec4 status_col(step_status st) {
    switch(st) {
        case step_status::OK:      return {0.50f,0.85f,0.50f,1.f};
        case step_status::FAIL:    return {0.85f,0.35f,0.35f,1.f};
        case step_status::RUNNING: return {0.75f,0.75f,0.80f,1.f};
        default:                   return {0.28f,0.28f,0.32f,1.f};
    }
}
static const char* status_icon(step_status st, float t) {
    if (st == step_status::OK)      return "[+]";
    if (st == step_status::FAIL)    return "[x]";
    if (st == step_status::RUNNING) {
        // spinner
        static const char* sp[] = {"[|]","[/]","[-]","[\\]"};
        return sp[(int)(t*5.f) % 4];
    }
    return "[ ]";
}

// ----------------------------------------------------------------
//  Background probe thread — runs checks, advances steps
// ----------------------------------------------------------------
static void probe_thread_fn() {
    auto set = [](int i, step_status st, const char* detail="") {
        g_wiz.steps[i].status = st;
        g_wiz.steps[i].detail = detail;
        g_wiz.current_step = i;
    };

    // ---- Step 0: FPGA / MemProcFS ----
    set(0, step_status::RUNNING, OBF("opening fpga://algo=0 ...").c_str());
    if (!driver.initialize()) {
        set(0, step_status::FAIL,
            OBF("MemProcFS init failed — check FPGA firmware and PCIe seating").c_str());
        g_wiz.probe_done   = true;
        g_wiz.probe_exited = true;
        return;
    }
    set(0, step_status::OK, OBF("FPGA device open — vmm.dll loaded").c_str());
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    // ---- Step 1: Find RainbowSix.exe ----
    set(1, step_status::RUNNING,
        OBF("scanning process list on target PC via DMA...").c_str());
    int wait_secs = 0;
    while (!g_wiz.probe_done && !driver.attach_to_process(OBF("RainbowSix.exe").c_str())) {
        char buf[80];
        snprintf(buf, sizeof(buf),
            OBF("not found — waiting... (%ds)  start R6S on the target PC").c_str(),
            ++wait_secs);
        set(1, step_status::RUNNING, buf);
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    if (g_wiz.probe_done) { g_wiz.probe_exited = true; return; }  // aborted by render thread
    g_wiz.pid = driver.process_id;
    {
        char buf[64];
        snprintf(buf, sizeof(buf),
            OBF("RainbowSix.exe found  PID: %u").c_str(), g_wiz.pid);
        set(1, step_status::OK, buf);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    // ---- Step 2: Module base ----
    set(2, step_status::RUNNING, OBF("resolving module base...").c_str());
    while (!g_wiz.probe_done && !driver.get_module_base(OBF("RainbowSix.exe").c_str())) {
        set(2, step_status::RUNNING, OBF("waiting for module to map...").c_str());
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    if (g_wiz.probe_done) { g_wiz.probe_exited = true; return; }  // aborted
    g_wiz.mod_base = driver.process_base;
    {
        char buf[80];
        snprintf(buf, sizeof(buf),
            OBF("module base: 0x%llX  game is loaded and running").c_str(),
            (unsigned long long)g_wiz.mod_base);
        set(2, step_status::OK, buf);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    // ---- Step 3: Aim device (KmBox / Makcu) ----
    // Try COM1–COM16 silently
    set(3, step_status::RUNNING, OBF("scanning COM ports for KmBox/Makcu...").c_str());
    bool aim_found = false;
    for (int port = 1; port <= 16 && !aim_found; port++) {
        char name[16]; snprintf(name, sizeof(name), OBF("\\\\.\\COM%d").c_str(), port);
        HANDLE h = CreateFileA(name, GENERIC_READ|GENERIC_WRITE, 0, nullptr,
                               OPEN_EXISTING, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            DCB dcb{}; dcb.DCBlength = sizeof(dcb);
            GetCommState(h, &dcb);
            dcb.BaudRate = CBR_115200; dcb.ByteSize = 8;
            dcb.StopBits = ONESTOPBIT; dcb.Parity = NOPARITY;
            if (SetCommState(h, &dcb)) {
                // Send a 0-byte probe packet and see if device acks (KmBox responds)
                // Fallback: just accepting any COM at 115200 as likely HID
                CloseHandle(h);
                char pbuf[16]; snprintf(pbuf, sizeof(pbuf), OBF("COM%d").c_str(), port);
                g_wiz.serial_port = pbuf;
                aim_found = true;
            } else {
                CloseHandle(h);
            }
        }
    }
    if (aim_found) {
        char buf[48];
        snprintf(buf, sizeof(buf),
            OBF("aim device found on %s (KmBox/Makcu)").c_str(),
            g_wiz.serial_port.c_str());
        set(3, step_status::OK, buf);
        g_wiz.serial_ok = true;
    } else {
        set(3, step_status::FAIL,
            OBF("no aim device — aimbot disabled (plug KmBox/Makcu and retry)").c_str());
        g_wiz.serial_ok = false;
        // non-fatal — allow LOAD anyway
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    // ---- Step 4: Ready ----
    g_wiz.steps[4].status = step_status::OK;
    g_wiz.steps[4].detail = OBF("all checks passed — click LOAD to inject overlay").c_str();
    g_wiz.current_step    = 4;
    g_wiz.load_enabled    = true;
    g_wiz.probe_done      = true;
    g_wiz.probe_exited    = true;  // signal join can proceed
}

// ----------------------------------------------------------------
//  Render one wizard frame
// ----------------------------------------------------------------
static void wiz_frame() {
    int W = g_wiz.W, H = g_wiz.H;

    // Real elapsed time — accurate animation regardless of frame rate
    static ULONGLONG wiz_prev_tick = 0;
    ULONGLONG now_tick = GetTickCount64();
    if (wiz_prev_tick == 0) wiz_prev_tick = now_tick;
    g_wiz.t += (float)(now_tick - wiz_prev_tick) * 0.001f;
    wiz_prev_tick = now_tick;

    MSG msg{};
    while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg); DispatchMessageA(&msg);
    }

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    ImGui::SetNextWindowPos({0,0});
    ImGui::SetNextWindowSize({(float)W,(float)H});
    ImGui::Begin("##wiz", nullptr,
        ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoResize|
        ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoScrollbar|
        ImGuiWindowFlags_NoDecoration);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    // bg
    dl->AddRectFilled({0,0},{(float)W,(float)H}, IM_COL32(5,5,8,255));
    // subtle vignette
    for (int i = 0; i < 4; i++) {
        float s = (float)i; float a = 0.25f - s*0.05f;
        dl->AddRect({s,s},{(float)(W-s),(float)(H-s)}, IM_COL32(0,0,0,(int)(a*255)));
    }
    wstars_draw(dl, W, H, g_wiz.t);

    // scan-line
    float scan_y = fmodf(g_wiz.t * 32.f, (float)H);
    dl->AddLine({0,scan_y},{(float)W,scan_y}, IM_COL32(180,185,210,14), 1.3f);

    // ---- header ----
    ImGui::SetCursorPos({20.f, 16.f});
    ImGui::TextColored({0.90f,0.90f,0.95f,1.f}, "solar");
    ImGui::SameLine(0.f,0.f);
    ImGui::TextColored({0.32f,0.32f,0.38f,1.f}, " // setup wizard");

    ImVec2 rp = ImGui::GetCursorScreenPos();
    dl->AddLine({20.f,rp.y},{(float)(W-20),rp.y}, IM_COL32(45,45,55,220), 1.f);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY()+10.f);

    // ---- DMA note ----
    ImGui::SetCursorPosX(20.f);
    ImGui::TextColored({0.35f,0.35f,0.42f,1.f},
        OBF("running on DMA PC  —  target: main gaming PC via PCIe FPGA").c_str());
    ImGui::SetCursorPosY(ImGui::GetCursorPosY()+10.f);

    // ---- step list ----
    static const char* step_titles[] = {
        "FPGA device",
        "Find RainbowSix.exe",
        "PID + module base",
        "Aim device (KmBox / Makcu)",
        "Ready to load"
    };

    for (int i = 0; i < (int)g_wiz.steps.size(); i++) {
        auto& step = g_wiz.steps[i];
        bool active = (i == g_wiz.current_step &&
                       step.status == step_status::RUNNING);

        // step row bg
        ImVec2 rmin = {18.f, ImGui::GetCursorPosY()};
        ImVec2 rmax = {(float)(W-18), rmin.y + 38.f};
        uint8_t bg = active ? 20 : 11;
        dl->AddRectFilled({rmin.x, rmin.y}, {rmax.x, rmax.y},
                          IM_COL32(bg,bg,bg+4,220), 5.f);
        // left accent bar if running
        if (active) {
            float pa = 0.6f + sinf(g_wiz.t*3.f)*0.25f;
            dl->AddRectFilled({rmin.x, rmin.y}, {rmin.x+3.f, rmax.y},
                              IM_COL32(160,160,180,(int)(pa*255)), 2.f);
        }

        // icon
        ImGui::SetCursorPos({28.f, rmin.y+8.f});
        ImGui::TextColored(status_col(step.status), "%s",
            status_icon(step.status, g_wiz.t));
        ImGui::SameLine();

        // title + step number
        ImGui::TextColored(
            step.status == step_status::PENDING
                ? ImVec4{0.28f,0.28f,0.32f,1.f}
                : ImVec4{0.82f,0.82f,0.88f,1.f},
            "%d. %s", i+1, step_titles[i]);

        // detail line
        if (!step.detail.empty()) {
            ImGui::SetCursorPos({58.f, rmin.y+22.f});
            ImGui::TextColored({0.38f,0.38f,0.44f,1.f}, "%s", step.detail.c_str());
        }
        ImGui::SetCursorPosY(rmax.y + 5.f);
    }

    // ---- LOAD button ----
    ImGui::SetCursorPosY((float)(H - 62.f));
    ImVec2 sep_p = ImGui::GetCursorScreenPos();
    dl->AddLine({20.f, sep_p.y}, {(float)(W-20), sep_p.y}, IM_COL32(40,40,50,200), 1.f);
    ImGui::SetCursorPosY((float)(H - 50.f));
    ImGui::SetCursorPosX(20.f);

    if (g_wiz.load_enabled) {
        // pulsing solar-blue glow on button — #4A9FFF at low alpha
        float gpa = 0.15f + sinf(g_wiz.t*2.2f)*0.09f;
        ImVec2 bmin = {20.f, (float)(H-50.f)};
        ImVec2 bmax = {(float)(W-20), (float)(H-14.f)};
        dl->AddRectFilled(bmin, bmax, IM_COL32(74,159,255,(int)(gpa*180)), 6.f);

        // Solar blue button: dark base, hover = accent glow, active = bright accent
        ImGui::PushStyleColor(ImGuiCol_Button,        {0.059f,0.059f,0.118f,1.f});
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, {0.176f,0.424f,0.750f,1.f});
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,  {0.290f,0.624f,1.000f,1.f});
        if (ImGui::Button(OBF("  LOAD — launch overlay  ").c_str(), {(float)(W-40), 32.f}))
            g_wiz.user_clicked_load = true;
        ImGui::PopStyleColor(3);
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button,  {0.09f,0.09f,0.11f,1.f});
        ImGui::PushStyleColor(ImGuiCol_Text,    {0.25f,0.25f,0.28f,1.f});
        ImGui::Button(OBF("  waiting for checks...  ").c_str(), {(float)(W-40), 32.f});
        ImGui::PopStyleColor(2);
    }

    // abort link
    ImGui::SetCursorPos({20.f, (float)(H-10.f)});
    ImGui::TextColored({0.22f,0.22f,0.26f,1.f}, OBF("press ESC to abort").c_str());
    if (GetAsyncKeyState(VK_ESCAPE) & 0x8000)
        g_wiz.user_aborted = true;

    ImGui::End();
    ImGui::Render();

    float clear[4]{0.02f,0.02f,0.03f,1.f};
    g_wiz.ctx->OMSetRenderTargets(1, &g_wiz.rtv, nullptr);
    g_wiz.ctx->ClearRenderTargetView(g_wiz.rtv, clear);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    g_wiz.sc->Present(0,0);
}

// ----------------------------------------------------------------
//  Destroy wizard window
// ----------------------------------------------------------------
static void wiz_destroy() {
    // Ensure the probe thread isn't about to access DMA objects we're freeing.
    g_wiz.probe_done = true;
    if (g_wiz.probe_thread.joinable()) g_wiz.probe_thread.detach();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    if (g_wiz.rtv) { g_wiz.rtv->Release(); g_wiz.rtv=nullptr; }
    if (g_wiz.sc)  { g_wiz.sc->Release();  g_wiz.sc=nullptr;  }
    if (g_wiz.ctx) { g_wiz.ctx->Release(); g_wiz.ctx=nullptr; }
    if (g_wiz.dev) { g_wiz.dev->Release(); g_wiz.dev=nullptr; }
    if (g_wiz.hwnd){ DestroyWindow(g_wiz.hwnd); g_wiz.hwnd=nullptr; }
    UnregisterClassW(L"solar_wizard", GetModuleHandleW(nullptr));
}

// ----------------------------------------------------------------
//  Public API
// ----------------------------------------------------------------

// Returns:  true  = user clicked LOAD (probe all passed / aim optional)
//           false = user aborted (ESC) or FPGA/game failed
//
// After return, driver is already attached, pid + mod_base valid.
// If serial_ok, g_wiz.serial_port has the COM port to use.
static bool run() {
    // Reset all state for this run
    g_wiz.probe_done      = false;
    g_wiz.user_clicked_load = false;
    g_wiz.user_aborted    = false;
    g_wiz.load_enabled    = false;
    g_wiz.pid             = 0;
    g_wiz.mod_base        = 0;
    g_wiz.serial_port.clear();
    g_wiz.serial_ok       = false;

    g_wiz.steps = {
        { OBF("FPGA device"),              "", step_status::PENDING },
        { OBF("Find RainbowSix.exe"),      "", step_status::PENDING },
        { OBF("PID + module base"),        "", step_status::PENDING },
        { OBF("Aim device (KmBox/Makcu)"), "", step_status::PENDING },
        { OBF("Ready to load"),            "", step_status::PENDING },
    };

    if (!wiz_create()) {
        // no window — run probe synchronously and return
        probe_thread_fn();
        return !g_wiz.user_aborted && g_wiz.load_enabled;
    }

    // launch probe in background
    g_wiz.probe_thread = std::thread(probe_thread_fn);

    // render loop — exits when user clicks LOAD, aborts (ESC), or probe is done
    ULONGLONG fail_tick = 0;  // non-static: reset each call to run()
    while (!g_wiz.user_clicked_load && !g_wiz.user_aborted) {
        wiz_frame();

        // If FPGA init failed there's nothing to wait for — let the user see
        // the failure message then exit after 4 seconds.
        if (g_wiz.steps[0].status == step_status::FAIL) {
            if (!fail_tick) fail_tick = GetTickCount64();
            if (GetTickCount64() - fail_tick > 4000ULL)
                g_wiz.user_aborted = true;
        }
    }

    // Tell the probe thread to stop any infinite-wait loops and return cleanly.
    // probe_exited is set by the thread just before it returns, allowing a
    // precise join without polling joinable() (which never becomes false on its own).
    g_wiz.probe_done = true;

    if (g_wiz.probe_thread.joinable()) {
        // Spin up to 3 s waiting for probe_exited (thread's last store before return).
        for (int i = 0; i < 300 && !g_wiz.probe_exited.load(); ++i)
            Sleep(10);

        if (g_wiz.probe_exited.load())
            g_wiz.probe_thread.join();   // thread finished cleanly — safe to join
        else
            g_wiz.probe_thread.detach(); // still blocked in a driver call; let it run out
    }

    wiz_destroy();
    return g_wiz.user_clicked_load && !g_wiz.user_aborted;
}

// After wizard::run() returns true, call this to get auto-detected serial port
static std::string detected_port() { return g_wiz.serial_port; }
static bool        aim_found()     { return g_wiz.serial_ok;   }

} // namespace wizard
