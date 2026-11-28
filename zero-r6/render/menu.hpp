#pragma once
#include "../dependencies/imgui/imgui.h"
#include "../config/config.hpp"
#include "../game/classes/gadget.hpp"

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

        ImGui::SetNextItemWidth(120.f);
        ImGui::DragFloat("Smooth",   &a.smooth, 0.1f, 1.f, 50.f, "%.1f");

        ImGui::SetNextItemWidth(120.f);
        ImGui::DragFloat("Speed X",  &a.speed_x, 0.01f, 0.1f, 5.f, "%.2f");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(120.f);
        ImGui::DragFloat("Speed Y",  &a.speed_y, 0.01f, 0.1f, 5.f, "%.2f");

        ImGui::Separator();
        ImGui::Checkbox("Visible Only", &a.visible_only);
        ImGui::SameLine();
        ImGui::Checkbox("Team Check",   &a.team_check);
        ImGui::Checkbox("Toggle Mode",  &a.toggle_mode);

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

        ImGui::Begin("zero-r6", &g_open,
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

        ImGui::End();
    }

    inline void toggle() { g_open = !g_open; }

} // namespace menu
