#include <windows.h>
#include <iostream>
#include <thread>
#include <chrono>

#include "loader/loader.hpp"   // DLL resolver + solar splash — MUST be first
#include "loader/wizard.hpp"   // step-by-step init wizard
#include "config/config.hpp"
#include "game/offsets.hpp"
#include "game/sigscan.hpp"
#include "game/cache/cache.hpp"
#include "features/aimbot.hpp"
#include "render/overlay.hpp"

// ================================================================
//  solar — R6S DMA module
//
//  Runs on the DMA (second) PC.  Target is the gaming PC via FPGA.
//
//  Flow:
//    0. Solar splash — DLL resolver, branding
//    1. Wizard  — step-by-step: FPGA → find exe → PID → aim device → LOAD
//    2. Sigscan — auto-discover GameManager XOR key + ROL bits
//    3. Cache thread — 60 Hz scatter reads (DMA, no kernel)
//    4. DX11 overlay + ImGui render loop
//    5. Cleanup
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

    // ---- 1. Config ----
    loader::set_progress(0.38f, OBF("loading config...").c_str());
    g_cfg.load();
    loader::set_progress(0.44f, OBF("config ready").c_str(), "", 160);
    loader::finish();   // close splash, wizard takes over immediately

    // Debug console (after splash)
    AllocConsole();
    freopen_s(reinterpret_cast<FILE**>(stdout), "CONOUT$", "w", stdout);
    log(OBF("solar r6 — wizard starting").c_str());

    // ---- 2. Step-by-step init wizard ----
    // Blocks until user clicks LOAD or aborts.
    // Internally: FPGA init, find exe, PID, module base, COM scan — all live.
    if (!wizard::run()) {
        log(OBF("aborted in wizard").c_str());
        driver.shutdown();
        FreeConsole();
        return 0;
    }
    log(OBF("wizard complete — user clicked LOAD").c_str());

    // Apply auto-detected serial port if wizard found one
    if (wizard::aim_found() && !wizard::detected_port().empty()) {
        g_cfg.aimbot.com_port = wizard::detected_port();
        log((OBF("aim device: ") + wizard::detected_port()).c_str());
    }

    // ---- 3. Sigscan — auto-discover XOR key + ROL bits ----
    log(OBF("sigscan...").c_str());
    {
        constexpr uint64_t SCAN_SIZE = 128ULL * 1024 * 1024;
        scan_result_t sr = c_sigscan::run(
            driver.vmm_handle, driver.process_id,
            driver.process_base, SCAN_SIZE);
        if (sr.valid) {
            // Apply discovered offsets to runtime variables
            offsets::GAMEMANAGER_STATIC = sr.static_offset;
            // decryption::g_xor_key and g_rol_bits already patched inside c_sigscan::run()
            char buf[128];
            snprintf(buf, sizeof(buf),
                "gm=0x%llX  xor=0x%llX  rol=%d",
                sr.static_offset, sr.xor_key, sr.rol_bits);
            log(buf);
        } else {
            log(OBF("sigscan failed — using fallback gm=0x5000000").c_str());
        }
    }

    // ---- 4. Serial COM (use auto-detected or config port) ----
    if (aimbot::init())
        log(OBF("serial device ready").c_str());
    else {
        log(OBF("serial not found — aimbot disabled").c_str());
        g_cfg.aimbot.enabled = false;
    }

    // ---- 5. Cache thread — 60 Hz entity scatter reads ----
    log(OBF("starting cache...").c_str());
    g_cache.start(60);
    std::this_thread::sleep_for(std::chrono::milliseconds(500));

    // ---- 6. Overlay init ----
    log(OBF("overlay init...").c_str());
    if (!g_overlay.setup()) {
        log(OBF("FATAL: overlay setup failed").c_str());
        g_cache.stop(); aimbot::shutdown(); driver.shutdown();
        FreeConsole();
        return 1;
    }
    log(OBF("overlay ready — INSERT to toggle menu").c_str());

    // ---- 7. Render loop (blocking) ----
    g_overlay.run();

    // ---- 8. Cleanup ----
    log(OBF("shutting down").c_str());
    g_cache.stop();
    g_cfg.save();
    aimbot::shutdown();
    driver.shutdown();
    FreeConsole();
    return 0;
}
