#include <windows.h>
#include <iostream>
#include <thread>
#include <chrono>

#include "loader/loader.hpp"   // DLL resolver + solar splash — MUST be first
#include "config/config.hpp"
#include "game/offsets.hpp"
#include "game/sigscan.hpp"
#include "game/cache/cache.hpp"
#include "features/aimbot.hpp"
#include "render/overlay.hpp"

// ================================================================
//  solar — R6S DMA module
//
//  Flow:
//    0. Solar splash loader — resolves vmm.dll + friends silently
//    1. Load config
//    2. Init MemProcFS (FPGA)
//    3. Attach to RainbowSix.exe
//    4. Run sigscan → patch XOR key + ROL bits + static offset
//    5. Init serial COM (KmBox/Makcu)
//    6. Start cache thread (60 Hz scatter reads)
//    7. Init DX11 overlay + ImGui
//    8. Run render loop (blocking)
//    9. Cleanup on exit
// ================================================================

static void log(const char* msg) {
    printf("[solar-r6] %s\n", msg);
}

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
    // ---- 0. Solar splash + DLL resolver ----
    std::string dll_err;
    if (!loader::run(dll_err)) {
        MessageBoxA(nullptr,
            (std::string(
                "Could not locate MemProcFS DLLs.\n\n"
                "solar searched:\n"
                "  - same folder as the exe\n"
                "  - C:\\memprocfs\\\n"
                "  - C:\\DMA\\memprocfs\\\n"
                "  - Downloads / Desktop folders\n"
                "  - System PATH\n\n"
                "Place vmm.dll, leechcore.dll and FTD3XX.dll in any of those locations.\n\n"
                "Detail: ") + dll_err).c_str(),
            OBF("solar — DLL Error").c_str(), MB_ICONERROR);
        return 1;
    }

    // Debug console
    AllocConsole();
    freopen_s(reinterpret_cast<FILE**>(stdout), "CONOUT$", "w", stdout);
    log(OBF("solar r6 starting").c_str());

    // ---- 1. Config ----
    loader::set_progress(0.38f, OBF("loading config...").c_str());
    if (g_cfg.load())
        log(OBF("config loaded").c_str());
    else
        log(OBF("no config — defaults").c_str());

    // ---- 2. DMA init ----
    loader::set_progress(0.48f, OBF("init MemProcFS...").c_str(), OBF("fpga://algo=0").c_str());
    log(OBF("initialising MemProcFS...").c_str());
    if (!driver.initialize()) {
        loader::set_progress(1.f, OBF("error — DMA init failed").c_str(), "", 200);
        loader::finish();
        MessageBoxA(nullptr,
            OBF("MemProcFS failed to initialise.\nCheck FPGA firmware is loaded and card is seated.").c_str(),
            OBF("solar — DMA Error").c_str(), MB_ICONERROR);
        return 1;
    }

    // ---- 3. Attach to RainbowSix.exe ----
    loader::set_progress(0.58f, OBF("waiting for RainbowSix.exe...").c_str());
    log(OBF("waiting for game...").c_str());
    while (!driver.attach_to_process(OBF("RainbowSix.exe").c_str())) {
        loader::set_progress(0.58f, OBF("waiting for RainbowSix.exe...").c_str(),
                             OBF("start the game first").c_str(), 500);
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    while (!driver.get_module_base(OBF("RainbowSix.exe").c_str())) {
        loader::set_progress(0.62f, OBF("waiting for module base...").c_str(), "", 300);
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    log(OBF("attached").c_str());

    // ---- 4. Sigscan ----
    loader::set_progress(0.70f, OBF("sigscan — GameManager decrypt...").c_str());
    log(OBF("sigscan...").c_str());
    {
        constexpr uint64_t SCAN_SIZE = 128ULL * 1024 * 1024;
        scan_result_t sr = c_sigscan::run(
            driver.vmm_handle, driver.process_id,
            driver.process_base, SCAN_SIZE);
        if (sr.valid) {
            char buf[128];
            snprintf(buf, sizeof(buf), "xor=0x%llX  rol=%d", sr.xor_key, sr.rol_bits);
            log(buf);
            loader::set_progress(0.80f, OBF("sigscan OK").c_str(), buf, 120);
        } else {
            log(OBF("sigscan failed — fallback offsets").c_str());
            loader::set_progress(0.80f, OBF("sigscan failed — fallback").c_str(), "", 100);
        }
    }

    // ---- 5. Serial COM ----
    loader::set_progress(0.84f, OBF("opening serial port...").c_str(),
                         g_cfg.aimbot.com_port.c_str());
    if (aimbot::init())
        log(OBF("serial ready").c_str());
    else {
        log(OBF("serial not found — aimbot off").c_str());
        g_cfg.aimbot.enabled = false;
        loader::set_progress(0.85f, OBF("serial not found — aimbot disabled").c_str(), "", 80);
    }

    // ---- 6. Cache thread ----
    loader::set_progress(0.90f, OBF("starting entity cache...").c_str(),
                         OBF("60 Hz scatter read").c_str());
    g_cache.start(60);
    std::this_thread::sleep_for(std::chrono::milliseconds(500));

    // ---- 7. Overlay init ----
    loader::set_progress(0.96f, OBF("building DX11 overlay...").c_str());
    loader::finish();   // closes splash — overlay takes over

    if (!g_overlay.setup()) {
        log(OBF("FATAL: overlay setup failed").c_str());
        g_cache.stop(); aimbot::shutdown(); driver.shutdown();
        return 1;
    }
    log(OBF("overlay ready — INSERT to toggle menu").c_str());

    // ---- 8. Render loop ----
    g_overlay.run();

    // ---- 9. Cleanup ----
    log(OBF("shutting down").c_str());
    g_cache.stop();
    g_cfg.save();
    aimbot::shutdown();
    driver.shutdown();
    FreeConsole();
    return 0;
}
