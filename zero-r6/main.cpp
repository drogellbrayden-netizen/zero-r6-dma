#include <windows.h>
#include <iostream>
#include <thread>
#include <chrono>

#include "config/config.hpp"
#include "game/offsets.hpp"
#include "game/sigscan.hpp"
#include "game/cache/cache.hpp"
#include "features/aimbot.hpp"
#include "render/overlay.hpp"

// ================================================================
//  zero-r6  —  R6S DMA external cheat
//
//  Flow:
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
    printf("[zero-r6] %s\n", msg);
}

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
    // ---- 1. Config ----
    AllocConsole();
    freopen_s(reinterpret_cast<FILE**>(stdout), "CONOUT$", "w", stdout);
    log("starting up");

    if (g_cfg.load())
        log("config loaded");
    else
        log("no config found — using defaults");

    // ---- 2. DMA init (MemProcFS FPGA) ----
    log("initialising MemProcFS...");
    if (!driver.initialize()) {
        log("FATAL: MemProcFS init failed — check vmm.dll / leechcore.dll / FPGA firmware");
        MessageBoxA(nullptr,
                    "MemProcFS failed to initialise.\n"
                    "Make sure vmm.dll, leechcore.dll and FTD3XX.dll are next to the exe\n"
                    "and your DMA card firmware is loaded.",
                    "zero-r6 — DMA Error", MB_ICONERROR);
        return 1;
    }

    // ---- 3. Attach to RainbowSix.exe ----
    log("waiting for RainbowSix.exe...");
    while (!driver.attach_to_process("RainbowSix.exe")) {
        std::this_thread::sleep_for(std::chrono::seconds(2));
    }
    while (!driver.get_module_base("RainbowSix.exe")) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    log("attached to RainbowSix.exe");

    // ---- 4. Sigscan — auto-discover XOR key + ROL bits ----
    log("scanning for GameManager decryption...");
    {
        // We need the .text section size; use a reasonable cap
        constexpr uint64_t SCAN_SIZE = 128ULL * 1024 * 1024;
        scan_result_t sr = c_sigscan::run(
            driver.vmm_handle, driver.process_id,
            driver.process_base, SCAN_SIZE);

        if (sr.valid) {
            char buf[128];
            snprintf(buf, sizeof(buf),
                     "sigscan OK — static=0x%llX  xor=0x%llX  rol=%d",
                     sr.static_offset, sr.xor_key, sr.rol_bits);
            log(buf);
        } else {
            log("WARNING: sigscan failed — using fallback offsets from offsets.hpp");
            log("         update GAMEMANAGER_STATIC / XOR / ROL manually if cache stays empty");
        }
    }

    // ---- 5. Serial COM (KmBox / Makcu) ----
    log("opening serial port...");
    if (aimbot::init())
        log("serial device ready");
    else {
        char buf[64];
        snprintf(buf, sizeof(buf),
                 "WARNING: could not open %s — aimbot disabled",
                 g_cfg.aimbot.com_port.c_str());
        log(buf);
        g_cfg.aimbot.enabled = false;
    }

    // ---- 6. Cache thread — 60 Hz entity scatter reads ----
    log("starting cache thread...");
    g_cache.start(60);

    // Brief settle time so the cache has at least one valid frame
    std::this_thread::sleep_for(std::chrono::milliseconds(500));

    // ---- 7. Overlay init ----
    log("initialising DX11 overlay...");
    if (!g_overlay.setup()) {
        log("FATAL: overlay setup failed");
        g_cache.stop();
        aimbot::shutdown();
        driver.shutdown();
        return 1;
    }
    log("overlay ready — INSERT to toggle menu");

    // ---- 8. Render loop (blocking) ----
    g_overlay.run();

    // ---- 9. Cleanup ----
    log("shutting down...");
    g_cache.stop();
    g_cfg.save();
    aimbot::shutdown();
    driver.shutdown();
    FreeConsole();
    return 0;
}
