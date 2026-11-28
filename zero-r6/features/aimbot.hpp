#pragma once
#include <cmath>
#include <algorithm>
#include <string>
#include <windows.h>
#include "../game/cache/cache.hpp"
#include "../config/config.hpp"
#include "../game/offsets.hpp"

// ================================================================
//  Aimbot — KmBox / Makcu serial HID mouse input
//  NO WriteProcessMemory, NO kernel driver writes.
//  Mouse movement sent as raw serial HID report over COM port.
// ================================================================

namespace aimbot
{
    // ---- Serial handle (opened in init()) ----
    static HANDLE g_serial = INVALID_HANDLE_VALUE;

    // ---- KmBox / Makcu wire protocol ----
    // Both devices accept a 5-byte relative mouse report:
    //   [0x05] [rel_x lo] [rel_x hi] [rel_y lo] [rel_y hi]
    // Values are int16_t little-endian.
    static bool send_move(int16_t dx, int16_t dy)
    {
        if (g_serial == INVALID_HANDLE_VALUE) return false;

        uint8_t pkt[5];
        pkt[0] = 0x05;
        pkt[1] = static_cast<uint8_t>(dx & 0xFF);
        pkt[2] = static_cast<uint8_t>((dx >> 8) & 0xFF);
        pkt[3] = static_cast<uint8_t>(dy & 0xFF);
        pkt[4] = static_cast<uint8_t>((dy >> 8) & 0xFF);

        DWORD written = 0;
        return WriteFile(g_serial, pkt, sizeof(pkt), &written, nullptr)
               && written == sizeof(pkt);
    }

    // ---- Smooth move: break large delta into sub-steps ----
    static void smooth_move(float dx, float dy)
    {
        const auto& cfg = g_cfg.aimbot;

        // Apply speed scale
        dx *= cfg.speed_x;
        dy *= cfg.speed_y;

        // Smooth divisor: higher = slower
        float smooth = std::max(1.f, cfg.smooth);
        dx /= smooth;
        dy /= smooth;

        // Clamp to int16 range
        int16_t ix = static_cast<int16_t>(std::clamp(dx, -32767.f, 32767.f));
        int16_t iy = static_cast<int16_t>(std::clamp(dy, -32767.f, 32767.f));

        if (ix == 0 && iy == 0) return;
        send_move(ix, iy);
    }

    // ---- Open serial port ----
    bool init()
    {
        const auto& cfg = g_cfg.aimbot;

        // Format: "\\\\.\\COM3"
        std::string port = "\\\\.\\" + cfg.com_port;

        g_serial = CreateFileA(
            port.c_str(),
            GENERIC_READ | GENERIC_WRITE,
            0, nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            nullptr);

        if (g_serial == INVALID_HANDLE_VALUE) return false;

        DCB dcb{};
        dcb.DCBlength = sizeof(DCB);
        if (!GetCommState(g_serial, &dcb)) { CloseHandle(g_serial); g_serial = INVALID_HANDLE_VALUE; return false; }

        dcb.BaudRate = static_cast<DWORD>(cfg.baud_rate);
        dcb.ByteSize = 8;
        dcb.StopBits = ONESTOPBIT;
        dcb.Parity   = NOPARITY;

        if (!SetCommState(g_serial, &dcb)) { CloseHandle(g_serial); g_serial = INVALID_HANDLE_VALUE; return false; }

        COMMTIMEOUTS to{};
        to.WriteTotalTimeoutConstant   = 10;
        to.WriteTotalTimeoutMultiplier = 0;
        SetCommTimeouts(g_serial, &to);

        return true;
    }

    void shutdown() {
        if (g_serial != INVALID_HANDLE_VALUE) {
            CloseHandle(g_serial);
            g_serial = INVALID_HANDLE_VALUE;
        }
    }

    // ---- Main aim tick — call every render frame ----
    void tick(float scr_w, float scr_h)
    {
        const auto& cfg = g_cfg.aimbot;
        if (!cfg.enabled) return;
        if (g_serial == INVALID_HANDLE_VALUE) return;

        // Aimkey check — hold mode or toggle mode
        static bool toggle_state = false;
        static bool toggle_prev  = false;
        bool key_down = (GetAsyncKeyState(cfg.aimkey) & 0x8000) != 0;

        bool aim_active;
        if (cfg.toggle_mode) {
            // Edge: flip toggle on press
            if (key_down && !toggle_prev) toggle_state = !toggle_state;
            toggle_prev = key_down;
            aim_active  = toggle_state;
        } else {
            toggle_state = false;   // reset if user switches mode mid-session
            aim_active   = key_down;
        }

        if (!aim_active) return;

        const c_camera& cam = g_cache.camera;
        if (!cam.valid()) return;

        const float cx = scr_w * 0.5f;
        const float cy = scr_h * 0.5f;

        // FOV in pixels (convert degrees → pixels using screen width)
        // Approximate: 1 degree ≈ scr_w / (2 * tan(hFOV/2))
        // For simplicity we express FOV as a pixel radius directly derived
        // from the config degree value scaled to screen width.
        const float fov_px = (cfg.fov / 90.f) * (scr_w * 0.5f);

        // Snapshot actors
        std::vector<actor_snapshot_t> actors;
        {
            std::lock_guard<std::mutex> lk(g_cache.mtx);
            actors = g_cache.actors;
        }

        vector3_t cam_pos = cam.get_position();

        float best_dist  = fov_px;
        vector2_t best_sp = {};
        bool found = false;

        for (const auto& snap : actors) {
            auto status = esp::get_status(snap);
            if (status != c_actor::status_t::VALID) continue;
            if (snap.health <= 0.f) continue;

            if (cfg.visible_only) {
                // Skip non-visible
                uint8_t byte4 = (snap.bitfield >> 32) & 0xFF;
                if (!(byte4 & 0x04)) continue;
            }

            c_actor* actor_ptr = reinterpret_cast<c_actor*>(snap.addr);
            // Use pre-cached bones from background thread — no extra DMA read.
            const bone_array_t& bones = snap.bones;

            // Pick target bone(s) based on bone_mode
            vector2_t target_sp = {};

            if (cfg.bone_mode == 3) {
                // Closest bone mode — iterate all bones
                int idx = actor_ptr->get_closest_bone_idx(bones, cam, fov_px, cx, cy);
                if (idx < 0) continue;
                target_sp = cam.get_screen_position(bones[idx].pos);
            } else {
                // Fixed bone
                int bidx = 0;
                switch (cfg.bone_mode) {
                case 0: bidx = offsets::BONE_HEAD;  break;
                case 1: bidx = offsets::BONE_NECK;  break;
                case 2: bidx = offsets::BONE_CHEST; break;
                default: bidx = offsets::BONE_HEAD; break;
                }
                if (bones[bidx].pos.empty()) continue;
                target_sp = cam.get_screen_position(bones[bidx].pos);
            }

            if (target_sp.x == 0.f && target_sp.y == 0.f) continue;

            float dx = target_sp.x - cx;
            float dy = target_sp.y - cy;
            float d  = std::sqrt(dx * dx + dy * dy);

            if (d < best_dist) {
                best_dist = d;
                best_sp   = target_sp;
                found     = true;
            }
        }

        if (!found) return;

        float move_x = best_sp.x - cx;
        float move_y = best_sp.y - cy;
        smooth_move(move_x, move_y);
    }

} // namespace aimbot
