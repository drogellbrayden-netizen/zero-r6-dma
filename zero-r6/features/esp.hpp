#pragma once
#include <cmath>
#include <algorithm>
#include <string>
#include "../game/cache/cache.hpp"
#include "../config/config.hpp"
#include "../dependencies/imgui/imgui.h"

// ================================================================
//  esp::render()  —  called each frame from the render loop
//  Draw order: chams → box → skeleton → head dot → health bar
//              → snap line → labels → gadgets
// ================================================================

namespace esp
{
    // Bounds clamp constants (from ref repo overlay.cpp)
    static constexpr float MAX_EXTENT = 1.0f;
    static constexpr float MIN_EXTENT = 0.1f;

    // ---- Colour helpers ----
    static inline ImU32 col(const color_t& c) { return c.im(); }

    // Lerp between two colours by t [0,1]
    static inline ImU32 lerp_col(ImU32 a, ImU32 b, float t) {
        auto lc = [](uint8_t ca, uint8_t cb, float t) -> uint8_t {
            return static_cast<uint8_t>(ca + (cb - ca) * t);
        };
        uint8_t ar = (a)       & 0xFF, ag = (a >> 8)  & 0xFF;
        uint8_t ab = (a >> 16) & 0xFF, aa = (a >> 24) & 0xFF;
        uint8_t br = (b)       & 0xFF, bg = (b >> 8)  & 0xFF;
        uint8_t bb = (b >> 16) & 0xFF, ba = (b >> 24) & 0xFF;
        return IM_COL32(lc(ar, br, t), lc(ag, bg, t),
                        lc(ab, bb, t), lc(aa, ba, t));
    }

    // ---- Visibility test ----
    // Simple: actor is "visible" if status == VALID and health > 0
    // For true vis check you'd raytrace — this is DMA, so we approximate.
    static inline bool is_visible(const actor_snapshot_t& snap) {
        uint8_t byte4 = (snap.bitfield >> 32) & 0xFF;
        // 0x04 = outlined (lit up for spectators) ≈ visible
        return (byte4 & 0x04) != 0;
    }

    static inline c_actor::status_t get_status(const actor_snapshot_t& snap) {
        uint8_t byte3 = (snap.bitfield >> 24) & 0xFF;
        uint8_t byte4 = (snap.bitfield >> 32) & 0xFF;
        if (byte3 == 0xFA) return c_actor::status_t::DEAD_1;
        if (byte4 == 0x80) return c_actor::status_t::DEAD_2;
        if (byte4 == 0x02) return c_actor::status_t::TEAM;
        if (byte4 == 0x00) return c_actor::status_t::LOCAL;
        return c_actor::status_t::VALID;
    }

    // ================================================================
    //  Box ESP
    // ================================================================
    static void draw_box(ImDrawList* dl,
                          const actor_snapshot_t& snap,
                          const c_camera& cam,
                          bool vis)
    {
        const auto& cfg = g_cfg.visuals;
        if (!cfg.box) return;

        // Build 8 corners (matches ref repo)
        const vector3_t& o  = snap.pos;
        const vector3_t& mn = snap.bounds_min;
        const vector3_t& mx = snap.bounds_max;

        vector3_t corners[8] = {
            o + vector3_t(mn.x, mn.y, mn.z),
            o + vector3_t(mn.x, mx.y, mn.z),
            o + vector3_t(mx.x, mx.y, mn.z),
            o + vector3_t(mx.x, mn.y, mn.z),
            o + vector3_t(mn.x, mn.y, mx.z),
            o + vector3_t(mn.x, mx.y, mx.z),
            o + vector3_t(mx.x, mx.y, mx.z),
            o + vector3_t(mx.x, mn.y, mx.z),
        };

        vector2_t sc[8];
        bool      ok[8] = {};
        int       valid = 0;
        for (int i = 0; i < 8; ++i) {
            sc[i] = cam.get_screen_position(corners[i]);
            ok[i] = (sc[i].x != 0.f || sc[i].y != 0.f);
            if (ok[i]) ++valid;
        }
        if (valid == 0) return;

        ImU32 c = col(vis ? cfg.box_col.vis : cfg.box_col.non_vis);

        if (cfg.box_filled) {
            // Find screen-space AABB for filled rect
            float xmin = 1e9f, xmax = -1e9f, ymin = 1e9f, ymax = -1e9f;
            for (int i = 0; i < 8; ++i) {
                if (!ok[i]) continue;
                xmin = std::min(xmin, sc[i].x); xmax = std::max(xmax, sc[i].x);
                ymin = std::min(ymin, sc[i].y); ymax = std::max(ymax, sc[i].y);
            }
            ImU32 fc = col(vis ? cfg.box_col.vis : cfg.box_col.non_vis);
            // 10% opacity fill
            fc = (fc & 0x00FFFFFF) | (uint32_t(0x1A) << 24);
            dl->AddRectFilled({ xmin, ymin }, { xmax, ymax }, fc);
            dl->AddRect      ({ xmin, ymin }, { xmax, ymax }, c, 0.f, 0, 1.5f);
        } else {
            // Wireframe box (12 edges)
            for (int i = 0; i < 4; ++i) {
                if (ok[i]     && ok[(i+1)%4])    dl->AddLine({sc[i].x,sc[i].y},{sc[(i+1)%4].x,sc[(i+1)%4].y},c,1.5f);
                if (ok[i+4]   && ok[((i+1)%4)+4])dl->AddLine({sc[i+4].x,sc[i+4].y},{sc[((i+1)%4)+4].x,sc[((i+1)%4)+4].y},c,1.5f);
                if (ok[i]     && ok[i+4])         dl->AddLine({sc[i].x,sc[i].y},{sc[i+4].x,sc[i+4].y},c,1.5f);
            }
        }
    }

    // ================================================================
    //  Skeleton ESP
    // ================================================================
    static void draw_skeleton(ImDrawList* dl,
                               const bone_array_t& bones,
                               const c_camera& cam,
                               bool vis)
    {
        const auto& cfg = g_cfg.visuals;
        if (!cfg.skeleton) return;

        // Bone pairs to draw (index pairs from offsets.hpp BONE_* constants)
        static const int edges[][2] = {
            { 0,  1 }, // head  → neck
            { 1,  2 }, // neck  → chest
            { 2,  3 }, // chest → pelvis
            { 2,  4 }, // chest → L shoulder
            { 4,  6 }, // L shoulder → L elbow
            { 6,  8 }, // L elbow → L hand
            { 2,  5 }, // chest → R shoulder
            { 5,  7 }, // R shoulder → R elbow
            { 7,  9 }, // R elbow → R hand
            { 3, 10 }, // pelvis → L knee
            {10, 12 }, // L knee → L foot
            { 3, 11 }, // pelvis → R knee
            {11, 13 }, // R knee → R foot
        };

        ImU32 c = col(vis ? cfg.skel_col.vis : cfg.skel_col.non_vis);

        for (auto& e : edges) {
            const vector3_t& wa = bones[e[0]].pos;
            const vector3_t& wb = bones[e[1]].pos;
            if (wa.empty() || wb.empty()) continue;

            vector2_t sa = cam.get_screen_position(wa);
            vector2_t sb = cam.get_screen_position(wb);
            if ((sa.x == 0.f && sa.y == 0.f) || (sb.x == 0.f && sb.y == 0.f)) continue;

            dl->AddLine({ sa.x, sa.y }, { sb.x, sb.y }, c, 1.2f);
        }
    }

    // ================================================================
    //  Head dot
    // ================================================================
    static void draw_head_dot(ImDrawList* dl,
                               const bone_array_t& bones,
                               const c_camera& cam,
                               bool vis)
    {
        const auto& cfg = g_cfg.visuals;
        if (!cfg.head_dot) return;

        const vector3_t& hw = bones[offsets::BONE_HEAD].pos;
        if (hw.empty()) return;

        vector2_t hs = cam.get_screen_position(hw);
        if (hs.x == 0.f && hs.y == 0.f) return;

        ImU32 c   = col(vis ? cfg.head_col.vis : cfg.head_col.non_vis);
        ImU32 out = IM_COL32(0, 0, 0, 200);
        dl->AddCircleFilled({ hs.x, hs.y }, 5.f, out);
        dl->AddCircleFilled({ hs.x, hs.y }, 3.5f, c);
    }

    // ================================================================
    //  Health bar  (green → red gradient, left of box)
    // ================================================================
    static void draw_health_bar(ImDrawList* dl,
                                 const actor_snapshot_t& snap,
                                 const c_camera& cam)
    {
        const auto& cfg = g_cfg.visuals;
        if (!cfg.health_bar) return;

        const vector3_t& o  = snap.pos;
        const vector3_t& mn = snap.bounds_min;
        const vector3_t& mx = snap.bounds_max;

        // Top and bottom of the player in world space
        vector3_t top_w    = o + vector3_t(mn.x, mn.y, mx.z);
        vector3_t bottom_w = o + vector3_t(mn.x, mn.y, mn.z);

        vector2_t top_s    = cam.get_screen_position(top_w);
        vector2_t bottom_s = cam.get_screen_position(bottom_w);

        if ((top_s.x == 0.f && top_s.y == 0.f) ||
            (bottom_s.x == 0.f && bottom_s.y == 0.f)) return;

        float bar_height = std::abs(bottom_s.y - top_s.y);
        float bar_x      = std::min(top_s.x, bottom_s.x) - 8.f;
        float bar_top    = std::min(top_s.y, bottom_s.y);

        float pct  = std::clamp(snap.health / snap.health_max, 0.f, 1.f);
        float fill = bar_height * pct;

        // Background
        dl->AddRectFilled({ bar_x - 2.f, bar_top },
                          { bar_x + 2.f, bar_top + bar_height },
                          IM_COL32(0, 0, 0, 180));

        // Filled portion — lerp red→green
        ImU32 green = IM_COL32( 50, 220,  50, 230);
        ImU32 red   = IM_COL32(220,  50,  50, 230);
        ImU32 hcol  = lerp_col(red, green, pct);

        dl->AddRectFilled({ bar_x - 1.5f, bar_top + bar_height - fill },
                          { bar_x + 1.5f, bar_top + bar_height },
                          hcol);

        if (cfg.health_text) {
            char buf[8];
            snprintf(buf, sizeof(buf), "%d", static_cast<int>(snap.health));
            dl->AddText({ bar_x - 10.f, bar_top + bar_height - fill - 2.f },
                        IM_COL32(255, 255, 255, 220), buf);
        }
    }

    // ================================================================
    //  Snap lines  (bottom-centre of screen → actor feet)
    // ================================================================
    static void draw_snapline(ImDrawList* dl,
                               const actor_snapshot_t& snap,
                               const c_camera& cam,
                               bool vis,
                               float scr_w, float scr_h)
    {
        const auto& cfg = g_cfg.visuals;
        if (!cfg.snaplines) return;

        vector3_t feet_w = snap.pos + snap.bounds_min;
        vector2_t feet_s = cam.get_screen_position(feet_w);
        if (feet_s.x == 0.f && feet_s.y == 0.f) return;

        ImU32 c = col(vis ? cfg.snap_col.vis : cfg.snap_col.non_vis);
        dl->AddLine({ scr_w * 0.5f, scr_h }, { feet_s.x, feet_s.y }, c, 1.f);
    }

    // ================================================================
    //  Text labels  (name / distance / weapon)
    // ================================================================
    static void draw_labels(ImDrawList* dl,
                             const actor_snapshot_t& snap,
                             const c_camera& cam,
                             const vector3_t& cam_pos,
                             c_actor* actor_ptr)
    {
        const auto& cfg = g_cfg.visuals;
        if (!cfg.op_name && !cfg.distance && !cfg.weapon_name) return;

        const vector3_t& o  = snap.pos;
        const vector3_t& mx = snap.bounds_max;

        vector3_t head_w = o + vector3_t(0.f, 0.f, mx.z + 0.15f);
        vector2_t head_s = cam.get_screen_position(head_w);
        if (head_s.x == 0.f && head_s.y == 0.f) return;

        ImU32 tc = col(cfg.text_col);
        float y  = head_s.y - 2.f;

        // Use configured font size; ImGui default font is baked at 13px.
        // For sizes other than 13 we pass ImGui::GetFont() with an explicit size override.
        ImFont* fnt = ImGui::GetFont();
        float   fsz = std::max(8.f, cfg.text_size);

        if (cfg.op_name) {
            std::string name = actor_ptr->get_op_name();
            dl->AddText(fnt, fsz, { head_s.x, y - fsz }, tc, name.c_str());
            y -= fsz + 2.f;
        }

        if (cfg.distance) {
            float dist = cam_pos.distance(snap.pos);
            char buf[16]; snprintf(buf, sizeof(buf), "%.0fm", dist);
            dl->AddText(fnt, fsz, { head_s.x, y - fsz }, IM_COL32(200, 200, 200, 220), buf);
            y -= fsz + 2.f;
        }

        if (cfg.weapon_name) {
            std::string wname = actor_ptr->get_weapon_name();
            if (!wname.empty())
                dl->AddText(fnt, fsz, { head_s.x, y - fsz }, IM_COL32(180, 220, 255, 200), wname.c_str());
        }
    }

    // ================================================================
    //  Gadget ESP
    // ================================================================
    static void draw_gadgets(ImDrawList* dl, const c_camera& cam)
    {
        const auto& cfg = g_cfg.gadgets;
        if (!cfg.enabled) return;

        std::vector<gadget_snapshot_t> gads;
        {
            std::lock_guard<std::mutex> lk(g_cache.mtx);
            gads = g_cache.gadgets;
        }

        vector3_t cam_pos = cam.get_position();

        auto get_gadget_cfg = [&](gadget_type_t t) -> const gadget_cfg_t& {
            switch (t) {
            case gadget_type_t::BARBED_WIRE:      return cfg.barbed_wire;
            case gadget_type_t::DEPLOY_SHIELD:    return cfg.deploy_shield;
            case gadget_type_t::NITRO_CELL:       return cfg.nitro_cell;
            case gadget_type_t::CLAYMORE:         return cfg.claymore;
            case gadget_type_t::PROXIMITY_ALARM:  return cfg.proximity_alarm;
            case gadget_type_t::BULLETPROOF_CAM:  return cfg.bulletproof_cam;
            case gadget_type_t::OBS_BLOCKER:      return cfg.obs_blocker;
            case gadget_type_t::KAPKAN_EDB:       return cfg.kapkan_edb;
            case gadget_type_t::PULSE_HB:         return cfg.pulse_hb;
            case gadget_type_t::ECHO_DRONE:       return cfg.echo_drone;
            case gadget_type_t::MOZZIE_PEST:      return cfg.mozzie_pest;
            case gadget_type_t::MAESTRO_EVIL_EYE: return cfg.maestro_evil_eye;
            case gadget_type_t::VALK_BLACK_EYE:   return cfg.valk_black_eye;
            case gadget_type_t::FROST_MAT:        return cfg.frost_mat;
            case gadget_type_t::GOYO_MIRROR:      return cfg.goyo_mirror;
            case gadget_type_t::JAGER_ADCP:       return cfg.jager_adcp;
            case gadget_type_t::BANDIT_CBE:       return cfg.bandit_cbe;
            case gadget_type_t::SMOKE_RC:         return cfg.smoke_rc;
            case gadget_type_t::CASTLE_CCW:       return cfg.castle_ccw;
            case gadget_type_t::ROOK_ARMOR:       return cfg.rook_armor;
            case gadget_type_t::DOC_STIM:         return cfg.doc_stim;
            case gadget_type_t::ELA_GRZMOT:       return cfg.ela_grzmot;
            case gadget_type_t::NOMAD_AIRJAB:     return cfg.nomad_airjab;
            case gadget_type_t::THORN_RAZORBLOOM: return cfg.thorn_razorbloom;
            case gadget_type_t::TRAX_STINGER:     return cfg.trax_stinger;
            default:                              return cfg.unknown;
            }
        };

        for (const auto& gs : gads) {
            const gadget_t& g   = gs.gadget;
            const gadget_cfg_t& gc = get_gadget_cfg(g.type);
            if (!gc.enabled) continue;

            float dist = cam_pos.distance(g.world);
            if (dist > gc.max_dist) continue;

            vector2_t ss = cam.get_screen_position(g.world);
            if (ss.x == 0.f && ss.y == 0.f) continue;

            ImU32 c = col(gc.col);
            dl->AddCircleFilled({ ss.x, ss.y }, 4.f, IM_COL32(0,0,0,180));
            dl->AddCircleFilled({ ss.x, ss.y }, 3.f, c);

            // Name label
            std::string label = g.name();
            char dist_buf[16]; snprintf(dist_buf, sizeof(dist_buf), " %.0fm", dist);
            label += dist_buf;
            dl->AddText({ ss.x + 5.f, ss.y - 6.f }, c, label.c_str());
        }
    }

    // ================================================================
    //  Main entry point
    // ================================================================
    inline void render(ImDrawList* dl, float scr_w, float scr_h)
    {
        const auto& cfg = g_cfg.visuals;
        if (!cfg.enabled) return;

        const c_camera& cam = g_cache.camera;
        if (!cam.valid()) return;

        vector3_t cam_pos = cam.get_position();

        // Snapshot actors under lock
        std::vector<actor_snapshot_t> actors;
        {
            std::lock_guard<std::mutex> lk(g_cache.mtx);
            actors = g_cache.actors;
        }

        for (const auto& snap : actors) {
            auto status = get_status(snap);

            if (status == c_actor::status_t::DEAD_1 ||
                status == c_actor::status_t::DEAD_2) continue;

            if (status == c_actor::status_t::LOCAL)  continue;

            if (!cfg.show_teammates && status == c_actor::status_t::TEAM) continue;

            // Distance cull
            float dist = cam_pos.distance(snap.pos);
            if (dist > cfg.max_dist) continue;

            // Bounds sanity (mirrors ref repo)
            vector3_t mn = snap.bounds_min;
            vector3_t mx = snap.bounds_max;
            mn.x = std::clamp(mn.x, -MAX_EXTENT, MAX_EXTENT);
            mn.y = std::clamp(mn.y, -MAX_EXTENT, MAX_EXTENT);
            mx.x = std::clamp(mx.x, -MAX_EXTENT, MAX_EXTENT);
            mx.y = std::clamp(mx.y, -MAX_EXTENT, MAX_EXTENT);

            float ex = std::abs(mx.x - mn.x);
            float ey = std::abs(mx.y - mn.y);
            float ez = std::abs(mx.z - mn.z);
            float vol = ex * ey * ez;

            if (ex < MIN_EXTENT || ey < MIN_EXTENT || ez < MIN_EXTENT) continue;
            if (ex > 3.f || ey > 3.f || ez > 3.f) continue;
            // vol == 8.f catches the 2×2×2 m default cube (uninitialized bounds).
            // Use epsilon comparison — exact float equality is unreliable.
            if (vol <= 1.f || std::abs(vol - 8.f) < 0.05f) continue;

            bool vis = is_visible(snap);

            // Actor pointer for name/weapon reads
            c_actor* actor_ptr = reinterpret_cast<c_actor*>(snap.addr);

            // Use pre-cached bones from background update thread.
            // No DMA read in render path — bones already in snap.
            const bone_array_t& bones = snap.bones;

            draw_box       (dl, snap, cam, vis);
            draw_skeleton  (dl, bones, cam, vis);
            draw_head_dot  (dl, bones, cam, vis);
            draw_health_bar(dl, snap, cam);
            draw_snapline  (dl, snap, cam, vis, scr_w, scr_h);
            draw_labels    (dl, snap, cam, cam_pos, actor_ptr);
        }

        // Gadget pass
        draw_gadgets(dl, cam);
    }

} // namespace esp
