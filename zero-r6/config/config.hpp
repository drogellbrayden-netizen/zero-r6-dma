#pragma once
#include <string>
#include <array>
#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>
#include "../dependencies/imgui/imgui.h"   // ImU32, IM_COL32

// ----------------------------------------------------------------
// color_t  —  RGBA [0,1] with ImGui roundtrip helpers
// ----------------------------------------------------------------
struct color_t {
    float r = 1.f, g = 1.f, b = 1.f, a = 1.f;

    color_t() = default;
    color_t(float r, float g, float b, float a = 1.f) : r(r), g(g), b(b), a(a) {}

    ImU32 im() const {
        // Clamp each channel to [0,1] before conversion — JSON can deliver out-of-range
        // values (hand-edited config, corrupted file) which would produce garbage or UB
        // from out-of-range integers passed to IM_COL32.
        auto cl = [](float v){ return static_cast<int>(std::clamp(v, 0.f, 1.f) * 255.f); };
        return IM_COL32(cl(r), cl(g), cl(b), cl(a));
    }

    // ImGui::ColorEdit4 compatible float[4]
    std::array<float, 4> arr() const { return { r, g, b, a }; }
    void from_arr(const float v[4]) { r = v[0]; g = v[1]; b = v[2]; a = v[3]; }

    NLOHMANN_DEFINE_TYPE_INTRUSIVE(color_t, r, g, b, a)
};

// ----------------------------------------------------------------
// Per-feature visible / non-visible color pair
// ----------------------------------------------------------------
struct feature_colors_t {
    color_t vis;
    color_t non_vis;

    feature_colors_t() = default;
    feature_colors_t(color_t v, color_t nv) : vis(v), non_vis(nv) {}

    NLOHMANN_DEFINE_TYPE_INTRUSIVE(feature_colors_t, vis, non_vis)
};

// ----------------------------------------------------------------
// Visuals
// ----------------------------------------------------------------
struct cfg_visuals_t {
    bool enabled         = true;

    bool box             = true;
    bool box_filled      = false;
    feature_colors_t box_col = {
        { 1.f, 0.f,  0.f,  1.f },   // vis   : red
        { 1.f, 0.8f, 0.f,  1.f }    // nonvis: orange
    };

    bool skeleton        = true;
    feature_colors_t skel_col = {
        { 1.f, 1.f, 1.f, 0.9f },
        { 0.6f, 0.6f, 0.6f, 0.9f }
    };

    bool head_dot        = true;
    feature_colors_t head_col = {
        { 1.f, 0.f, 0.f, 1.f },
        { 1.f, 0.5f, 0.f, 1.f }
    };

    bool health_bar      = true;
    bool health_text     = false;

    bool snaplines       = false;
    feature_colors_t snap_col = {
        { 1.f, 0.f, 0.f, 0.5f },
        { 1.f, 1.f, 0.f, 0.5f }
    };

    bool op_name         = true;
    bool distance        = true;
    bool weapon_name     = false;
    color_t text_col     = { 1.f, 1.f, 1.f, 1.f };
    float   text_size    = 12.f;

    bool chams           = false;
    feature_colors_t chams_col = {
        { 0.f, 1.f, 0.f, 0.35f },
        { 1.f, 0.3f, 0.f, 0.35f }
    };

    bool defuser_esp     = true;
    color_t defuser_col  = { 0.f, 0.5f, 1.f, 1.f };

    float max_dist       = 80.f;   // metres
    bool show_teammates  = false;

    NLOHMANN_DEFINE_TYPE_INTRUSIVE(cfg_visuals_t,
        enabled,
        box, box_filled, box_col,
        skeleton, skel_col,
        head_dot, head_col,
        health_bar, health_text,
        snaplines, snap_col,
        op_name, distance, weapon_name, text_col, text_size,
        chams, chams_col,
        defuser_esp, defuser_col,
        max_dist, show_teammates)
};

// ----------------------------------------------------------------
// Aimbot
// ----------------------------------------------------------------
struct cfg_aimbot_t {
    bool    enabled      = false;
    bool    visible_only = true;
    bool    team_check   = true;

    // 0=head  1=neck  2=chest  3=closest_bone
    int     bone_mode    = 3;

    float   fov          = 8.f;
    float   smooth       = 6.f;
    float   speed_x      = 1.f;
    float   speed_y      = 1.f;

    // KmBox / Makcu serial
    std::string com_port  = "COM3";
    int         baud_rate = 115200;

    int     aimkey        = 0x02;    // VK_RBUTTON
    bool    toggle_mode   = false;

    bool    draw_fov      = false;
    color_t fov_col       = { 1.f, 1.f, 1.f, 0.25f };

    NLOHMANN_DEFINE_TYPE_INTRUSIVE(cfg_aimbot_t,
        enabled, visible_only, team_check,
        bone_mode, fov, smooth, speed_x, speed_y,
        com_port, baud_rate,
        aimkey, toggle_mode,
        draw_fov, fov_col)
};

// ----------------------------------------------------------------
// Per-gadget toggle + color
// ----------------------------------------------------------------
struct gadget_cfg_t {
    bool    enabled  = true;
    color_t col      = { 0.f, 1.f, 1.f, 1.f };
    float   max_dist = 50.f;

    NLOHMANN_DEFINE_TYPE_INTRUSIVE(gadget_cfg_t, enabled, col, max_dist)
};

// ----------------------------------------------------------------
// Gadgets  (26 entries)
// ----------------------------------------------------------------
struct cfg_gadgets_t {
    bool enabled = true;

    gadget_cfg_t barbed_wire         = { true, { 0.6f, 0.5f, 0.3f, 1.f } };
    gadget_cfg_t deploy_shield       = { true, { 0.3f, 0.6f, 1.f,  1.f } };
    gadget_cfg_t nitro_cell          = { true, { 1.f,  0.3f, 0.f,  1.f } };
    gadget_cfg_t claymore            = { true, { 1.f,  0.f,  0.f,  1.f } };
    gadget_cfg_t proximity_alarm     = { true, { 1.f,  0.8f, 0.f,  1.f } };
    gadget_cfg_t bulletproof_cam     = { true, { 0.4f, 0.9f, 0.4f, 1.f } };
    gadget_cfg_t obs_blocker         = { true, { 0.5f, 0.f,  0.5f, 1.f } };
    gadget_cfg_t kapkan_edb          = { true, { 1.f,  0.4f, 0.f,  1.f } };
    gadget_cfg_t pulse_hb            = { true, { 1.f,  0.f,  0.5f, 1.f } };
    gadget_cfg_t echo_drone          = { true, { 0.3f, 0.7f, 1.f,  1.f } };
    gadget_cfg_t mozzie_pest         = { true, { 0.6f, 0.9f, 0.2f, 1.f } };
    gadget_cfg_t maestro_evil_eye    = { true, { 0.8f, 0.f,  0.f,  1.f } };
    gadget_cfg_t valk_black_eye      = { true, { 0.1f, 0.1f, 0.9f, 1.f } };
    gadget_cfg_t frost_mat           = { true, { 0.6f, 0.9f, 1.f,  1.f } };
    gadget_cfg_t goyo_mirror         = { true, { 0.7f, 0.7f, 0.7f, 1.f } };
    gadget_cfg_t jager_adcp          = { true, { 0.f,  0.6f, 0.3f, 1.f } };
    gadget_cfg_t bandit_cbe          = { true, { 1.f,  1.f,  0.f,  1.f } };
    gadget_cfg_t smoke_rc            = { true, { 0.4f, 0.4f, 0.4f, 1.f } };
    gadget_cfg_t castle_ccw          = { true, { 0.9f, 0.5f, 0.1f, 1.f } };
    gadget_cfg_t rook_armor          = { true, { 0.2f, 0.6f, 0.9f, 1.f } };
    gadget_cfg_t doc_stim            = { true, { 1.f,  0.f,  0.3f, 1.f } };
    gadget_cfg_t ela_grzmot          = { true, { 0.9f, 0.1f, 0.9f, 1.f } };
    gadget_cfg_t nomad_airjab        = { true, { 1.f,  0.6f, 0.1f, 1.f } };
    gadget_cfg_t thorn_razorbloom    = { true, { 0.8f, 0.f,  0.1f, 1.f } };
    gadget_cfg_t trax_stinger        = { true, { 0.3f, 0.9f, 0.5f, 1.f } };
    gadget_cfg_t unknown             = { false,{ 1.f,  1.f,  1.f,  0.4f} };

    NLOHMANN_DEFINE_TYPE_INTRUSIVE(cfg_gadgets_t,
        enabled,
        barbed_wire, deploy_shield, nitro_cell, claymore,
        proximity_alarm, bulletproof_cam, obs_blocker,
        kapkan_edb, pulse_hb, echo_drone, mozzie_pest,
        maestro_evil_eye, valk_black_eye, frost_mat,
        goyo_mirror, jager_adcp, bandit_cbe, smoke_rc,
        castle_ccw, rook_armor, doc_stim,
        ela_grzmot, nomad_airjab, thorn_razorbloom,
        trax_stinger, unknown)
};

// ----------------------------------------------------------------
// Root config  —  save / load via nlohmann/json
// ----------------------------------------------------------------
struct config_t {
    cfg_visuals_t visuals;
    cfg_aimbot_t  aimbot;
    cfg_gadgets_t gadgets;

    static constexpr const char* PATH = "solar_r6.json";

    bool save(const std::string& path = PATH) const {
        try {
            nlohmann::json j;
            j["visuals"] = visuals;
            j["aimbot"]  = aimbot;
            j["gadgets"] = gadgets;
            std::ofstream f(path);
            if (!f) return false;
            f << j.dump(4);
            return true;
        } catch (...) { return false; }
    }

    bool load(const std::string& path = PATH) {
        try {
            std::ifstream f(path);
            if (!f) return false;
            nlohmann::json j; f >> j;
            if (j.contains("visuals")) visuals = j["visuals"].get<cfg_visuals_t>();
            if (j.contains("aimbot"))  aimbot  = j["aimbot"].get<cfg_aimbot_t>();
            if (j.contains("gadgets")) gadgets = j["gadgets"].get<cfg_gadgets_t>();

            // Post-load field validation — clamp all numeric fields to sane ranges so a
            // hand-edited or corrupted config can never cause GetAsyncKeyState(0), division
            // by zero in smooth_move, or wildly out-of-range ESP distances.
            aimbot.fov        = std::clamp(aimbot.fov,       0.5f,  90.f);
            aimbot.smooth     = std::clamp(aimbot.smooth,    1.f,   50.f);
            aimbot.speed_x    = std::clamp(aimbot.speed_x,   0.1f,  5.f);
            aimbot.speed_y    = std::clamp(aimbot.speed_y,   0.1f,  5.f);
            aimbot.bone_mode  = std::clamp(aimbot.bone_mode, 0,     3);
            if (aimbot.aimkey <= 0 || aimbot.aimkey > 254) aimbot.aimkey = 0x02;  // VK_RBUTTON

            visuals.text_size = std::clamp(visuals.text_size, 8.f,  24.f);
            visuals.max_dist  = std::clamp(visuals.max_dist,  10.f, 500.f);

            return true;
        } catch (...) { return false; }
    }
};

inline config_t g_cfg;
