#pragma once
#include "../dependencies/imgui/imgui.h"
#include "../config/config.hpp"
#include "../game/classes/gadget.hpp"
#include "../game/cache/cache.hpp"  // for g_cache stats

// ================================================================
//  ImGui tabbed menu
//  Toggle with INSERT key (handled by overlay.cpp)
//  Tabs: Visuals | Aimbot | Gadgets
// ================================================================

namespace menu
{
    static bool g_open = false;

    // ---- Uniform feature row ----
    // [checkbox label]  [vis colour]  [nonvis colour]
    static void feature_row(const char* label,
                             bool& enabled,
                             feature_colors_t& fc,
                             bool has_nonvis = true)
    {
        ImGui::PushID(label);

        ImGui::Checkbox("##en", &enabled);
        ImGui::SameLine();
        ImGui::Text("%-22s", label);
        ImGui::SameLine();

        // Vis colour picker
        {
            auto arr = fc.vis.arr();
            if (ImGui::ColorEdit4("##vis", arr.data(),
                ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel |
                ImGuiColorEditFlags_AlphaBar))
                fc.vis.from_arr(arr.data());
        }
        ImGui::SameLine();
        ImGui::TextDisabled("vis");

        if (has_nonvis) {
            ImGui::SameLine();
            {
                auto arr = fc.non_vis.arr();
                if (ImGui::ColorEdit4("##nv", arr.data(),
                    ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel |
                    ImGuiColorEditFlags_AlphaBar))
                    fc.non_vis.from_arr(arr.data());
            }
            ImGui::SameLine();
            ImGui::TextDisabled("nvis");
        }

        ImGui::PopID();
    }

    // ---- Simple colour row (no vis/nonvis split) ----
    static void color_row(const char* label, color_t& c) {
        ImGui::PushID(label);
        auto arr = c.arr();
        if (ImGui::ColorEdit4("##c", arr.data(),
            ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel |
            ImGuiColorEditFlags_AlphaBar))
            c.from_arr(arr.data());
        ImGui::SameLine();
        ImGui::Text("%s", label);
        ImGui::PopID();
    }

    // ---- Simple gadget row ----
    static void gadget_row(const char* label, gadget_cfg_t& gc) {
        ImGui::PushID(label);
        ImGui::Checkbox("##en", &gc.enabled);
        ImGui::SameLine();
        {
            auto arr = gc.col.arr();
            if (ImGui::ColorEdit4("##c", arr.data(),
                ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel |
                ImGuiColorEditFlags_AlphaBar))
                gc.col.from_arr(arr.data());
        }
        ImGui::SameLine();
        ImGui::Text("%-22s", label);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(60.f);
        ImGui::DragFloat("##md", &gc.max_dist, 0.5f, 1.f, 200.f, "%.0fm");
        ImGui::PopID();
    }

    // ================================================================
    //  Visuals tab
    // ================================================================
    static void draw_visuals()
    {
        auto& v = g_cfg.visuals;

        ImGui::Checkbox("Enable Visuals", &v.enabled);
        ImGui::Separator();

        if (!v.enabled) return;

        feature_row("Box ESP",          v.box,         v.box_col);
        ImGui::SameLine(); ImGui::Checkbox("Filled##bfill", &v.box_filled);

        feature_row("Skeleton",         v.skeleton,    v.skel_col);
        feature_row("Head Dot",         v.head_dot,    v.head_col);
        feature_row("Snap Lines",       v.snaplines,   v.snap_col);
        feature_row("Chams",            v.chams,       v.chams_col);

        ImGui::Separator();

        ImGui::Checkbox("Health Bar",   &v.health_bar);
        ImGui::SameLine();
        ImGui::Checkbox("HP Text",      &v.health_text);

        ImGui::Separator();

        ImGui::Checkbox("Operator Name",&v.op_name);
        ImGui::SameLine();
        ImGui::Checkbox("Distance",     &v.distance);
        ImGui::SameLine();
        ImGui::Checkbox("Weapon",       &v.weapon_name);

        color_row("Text Colour",        v.text_col);
        ImGui::SetNextItemWidth(120.f);
        ImGui::DragFloat("Text Size",   &v.text_size, 0.5f, 8.f, 24.f, "%.0fpx");

        ImGui::Separator();

        ImGui::Checkbox("Defuser ESP",  &v.defuser_esp);
        if (v.defuser_esp) color_row("Defuser Colour", v.defuser_col);

        ImGui::SetNextItemWidth(120.f);
        ImGui::DragFloat("Max Distance",&v.max_dist, 1.f, 10.f, 500.f, "%.0fm");

        ImGui::Checkbox("Show Teammates",&v.show_teammates);
    }

    // ================================================================
    //  VK → human-readable name helper
    // ================================================================
    static const char* vk_name(int vk) {
        switch (vk) {
        case 0x01: return "LMB";
        case 0x02: return "RMB";
        case 0x04: return "MMB";
        case 0x05: return "MB4";
        case 0x06: return "MB5";
        case 0x10: return "SHIFT";
        case 0x11: return "CTRL";
        case 0x12: return "ALT";
        case 0x14: return "CAPS";
        case 0x20: return "SPACE";
        case 0x70: return "F1";
        case 0x71: return "F2";
        case 0x72: return "F3";
        case 0x73: return "F4";
        case 0x74: return "F5";
        case 0x75: return "F6";
        case 0x76: return "F7";
        case 0x77: return "F8";
        case 0x78: return "F9";
        case 0x79: return "F10";
        case 0x7A: return "F11";
        case 0x7B: return "F12";
        default:  return nullptr;
        }
    }

    // ================================================================
    //  Aimbot tab
    // ================================================================
    static void draw_aimbot()
    {
        auto& a = g_cfg.aimbot;

        ImGui::Checkbox("Enable Aimbot", &a.enabled);
        ImGui::Separator();
        if (!a.enabled) return;

        static const char* bone_modes[] = {
            "Head", "Neck", "Chest", "Closest Bone"
        };
        ImGui::SetNextItemWidth(140.f);
        ImGui::Combo("Target Bone", &a.bone_mode, bone_modes, 4);

        ImGui::SetNextItemWidth(120.f);
        ImGui::DragFloat("FOV (deg)", &a.fov, 0.1f, 0.5f, 90.f, "%.1f°");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Angular radius of the aim cone (degrees).\n"
                              "Lower = tighter lock, less likely to snap to wrong target.");

        ImGui::SetNextItemWidth(120.f);
        ImGui::DragFloat("Smooth",   &a.smooth, 0.1f, 1.f, 50.f, "%.1f");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Mouse path smoothing divisor.\n"
                              "1 = instant snap  |  higher = smoother, more human-looking curve.");

        ImGui::SetNextItemWidth(120.f);
        ImGui::DragFloat("Speed X",  &a.speed_x, 0.01f, 0.1f, 5.f, "%.2f");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Horizontal movement multiplier sent to serial device.\n"
                              "1.0 = neutral  |  tune this if crosshair drifts left/right.");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(120.f);
        ImGui::DragFloat("Speed Y",  &a.speed_y, 0.01f, 0.1f, 5.f, "%.2f");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Vertical movement multiplier sent to serial device.\n"
                              "1.0 = neutral  |  tune this if crosshair drifts up/down.");

        ImGui::Separator();
        ImGui::Checkbox("Visible Only", &a.visible_only);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Only aim at targets flagged as visible (outlined).\n"
                              "Reduces snapping through walls.");
        ImGui::SameLine();
        ImGui::Checkbox("Team Check",   &a.team_check);
        ImGui::Checkbox("Toggle Mode",  &a.toggle_mode);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Toggle: press aimkey once to activate, again to deactivate.\n"
                              "Hold: aim only while aimkey is held (default).");

        // ---- Hotkey bind ----
        ImGui::Separator();
        {
            static bool binding = false;

            // Display current key
            const char* named = vk_name(a.aimkey);
            char key_label[32];
            if (named)
                snprintf(key_label, sizeof(key_label), "Aim Key:  %s", named);
            else
                snprintf(key_label, sizeof(key_label), "Aim Key:  VK 0x%02X", a.aimkey);

            ImGui::Text("%s", key_label);
            ImGui::SameLine();

            if (!binding) {
                if (ImGui::SmallButton("Bind##akey")) {
                    binding = true;
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Click then press any key/mouse button to rebind.");
            } else {
                ImGui::TextColored({ 0.3f, 0.9f, 1.f, 1.f }, "[press any key...]");

                // Scan mouse buttons first (1–6), then keyboard (7–254)
                for (int vk = 1; vk < 255; ++vk) {
                    // Skip VK_CANCEL (0x03) and other non-bindable codes
                    if (vk == 0x03 || vk == VK_INSERT) continue;
                    if (GetAsyncKeyState(vk) & 0x8000) {
                        a.aimkey = vk;
                        binding  = false;
                        break;
                    }
                }
                // Allow ESC to cancel bind without changing key
                if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) {
                    binding = false;
                }
            }
        }

        ImGui::Separator();
        ImGui::Text("Serial Device");
        {
            char buf[64]; strncpy_s(buf, a.com_port.c_str(), sizeof(buf));
            ImGui::SetNextItemWidth(100.f);
            if (ImGui::InputText("Port##cp", buf, sizeof(buf)))
                a.com_port = buf;
        }
        ImGui::SetNextItemWidth(120.f);
        ImGui::DragInt("Baud Rate", &a.baud_rate, 100.f, 9600, 2000000);

        ImGui::Separator();
        ImGui::Checkbox("Draw FOV Circle", &a.draw_fov);
        if (a.draw_fov) color_row("FOV Colour", a.fov_col);
    }

    // ================================================================
    //  Gadgets tab
    // ================================================================
    static void draw_gadgets()
    {
        auto& gc = g_cfg.gadgets;

        ImGui::Checkbox("Enable Gadget ESP", &gc.enabled);
        ImGui::Separator();
        if (!gc.enabled) return;

        ImGui::TextDisabled("  Toggle   Colour   Name                   MaxDist");
        ImGui::Separator();

        gadget_row("Barbed Wire",     gc.barbed_wire);
        gadget_row("Deploy Shield",   gc.deploy_shield);
        gadget_row("Nitro Cell",      gc.nitro_cell);
        gadget_row("Claymore",        gc.claymore);
        gadget_row("Prox Alarm",      gc.proximity_alarm);
        gadget_row("BP Cam",          gc.bulletproof_cam);
        gadget_row("Obs Blocker",     gc.obs_blocker);
        gadget_row("Kapkan EDB",      gc.kapkan_edb);
        gadget_row("Pulse HB",        gc.pulse_hb);
        gadget_row("Echo Drone",      gc.echo_drone);
        gadget_row("Mozzie Pest",     gc.mozzie_pest);
        gadget_row("Evil Eye",        gc.maestro_evil_eye);
        gadget_row("Black Eye",       gc.valk_black_eye);
        gadget_row("Frost Mat",       gc.frost_mat);
        gadget_row("Goyo Mirror",     gc.goyo_mirror);
        gadget_row("Jager ADS",       gc.jager_adcp);
        gadget_row("Bandit CBE",      gc.bandit_cbe);
        gadget_row("Smoke RC",        gc.smoke_rc);
        gadget_row("Castle CCW",      gc.castle_ccw);
        gadget_row("Rook Armor",      gc.rook_armor);
        gadget_row("Doc Stim",        gc.doc_stim);
        gadget_row("Ela Grzmot",      gc.ela_grzmot);
        gadget_row("Nomad Airjab",    gc.nomad_airjab);
        gadget_row("Razorbloom",      gc.thorn_razorbloom);
        gadget_row("Trax Stinger",    gc.trax_stinger);
    }

    // ================================================================
    //  Root render — call each frame; noop when closed
    // ================================================================
    inline void render()
    {
        if (!g_open) return;

        ImGuiIO& io = ImGui::GetIO();
        ImGui::SetNextWindowPos({ io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f },
                                 ImGuiCond_Once, { 0.5f, 0.5f });
        ImGui::SetNextWindowSize({ 520.f, 480.f }, ImGuiCond_Once);

        ImGui::Begin("solar", &g_open,
                     ImGuiWindowFlags_NoCollapse |
                     ImGuiWindowFlags_NoScrollbar);

        if (ImGui::BeginTabBar("##tabs")) {
            if (ImGui::BeginTabItem("Visuals")) { draw_visuals(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Aimbot"))  { draw_aimbot();  ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Gadgets")) { draw_gadgets(); ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }

        ImGui::Separator();
        if (ImGui::Button("Save Config")) g_cfg.save();
        ImGui::SameLine();
        if (ImGui::Button("Load Config")) g_cfg.load();

        // ---- DMA status strip ----
        ImGui::Separator();
        {
            bool  gm_ok  = g_cache.stat_gm_alive.load();
            int   plrs   = g_cache.stat_player_count.load();
            int   tus    = g_cache.stat_tick_us.load();
            float tms    = tus / 1000.f;

            // GM indicator
            if (gm_ok)
                ImGui::TextColored({ 0.3f, 1.f, 0.4f, 1.f }, "GM OK");
            else
                ImGui::TextColored({ 1.f, 0.3f, 0.3f, 1.f }, "GM LOST");

            ImGui::SameLine();
            ImGui::TextDisabled("|");
            ImGui::SameLine();

            // Player count
            ImGui::Text("enemies: %d", plrs);
            ImGui::SameLine();
            ImGui::TextDisabled("|");
            ImGui::SameLine();

            // Tick time
            ImVec4 tick_col = (tms < 8.f)  ? ImVec4(0.3f, 1.f, 0.4f, 1.f)   // green  < 8 ms
                            : (tms < 16.f) ? ImVec4(1.f, 0.8f, 0.1f, 1.f)   // yellow < 16 ms
                                           : ImVec4(1.f, 0.3f, 0.3f, 1.f);  // red    >= 16 ms
            ImGui::TextColored(tick_col, "tick: %.1f ms", tms);
        }

        ImGui::End();
    }

    inline void toggle() { g_open = !g_open; }

} // namespace menu
