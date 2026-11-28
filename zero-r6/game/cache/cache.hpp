#pragma once
#include <vector>
#include <mutex>
#include <atomic>
#include <thread>
#include <chrono>
#include <cstdint>
#include "../offsets.hpp"
#include "../classes/actor.hpp"
#include "../classes/gadget.hpp"
#include "../../dependencies/math/math.hpp"
#include "../../dependencies/memory/memory.hpp"

// ================================================================
//  c_camera  —  wraps ref repo camera logic
//
//  IMPORTANT: camera is on the GAME (target) PC's memory — not local.
//  game_addr stores the actual game-side virtual address obtained via
//  DMA.  All reads use game_addr as the base, never `this`.
//
//  PERFORMANCE: matrix and resolution are cached each update cycle via
//  refresh_frame_cache().  get_screen_position() uses only the cached
//  values — no DMA reads in the render thread.
// ================================================================
class c_camera
{
public:
    uint64_t  game_addr = 0;   // game-side VA, set by c_cache::update_camera()

    // Per-frame cached values populated by refresh_frame_cache().
    // Render thread reads these; cache thread writes them under mtx.
    matrix4_t cached_matrix     = {};
    vector2_t cached_resolution = {};
    vector3_t cached_position   = {};
    bool      frame_cache_valid = false;

    bool valid() const { return decryption::valid_ptr(game_addr); }

    // Called by c_cache::update_camera() each update cycle to pull
    // matrix/resolution/position in one scatter pass.
    void refresh_frame_cache()
    {
        if (!valid()) { frame_cache_valid = false; return; }

        // Read matrix, resolution, position from game memory
        cached_matrix     = driver.read<matrix4_t>(game_addr + offsets::CAM_MATRIX);
        cached_resolution = driver.read<vector2_t>(game_addr + offsets::CAM_RESOLUTION);
        cached_position   = driver.read<vector3_t>(game_addr + offsets::CAM_POSITION);

        frame_cache_valid = (cached_resolution.x >= 1.f && cached_resolution.y >= 1.f);
    }

    // Legacy DMA accessors — still available but prefer cached versions in render path.
    matrix4_t get_matrix()     const { return driver.read<matrix4_t>(game_addr + offsets::CAM_MATRIX); }
    vector2_t get_resolution() const { return driver.read<vector2_t>(game_addr + offsets::CAM_RESOLUTION); }

    // Returns cached position (no DMA in render thread).
    vector3_t get_position() const { return cached_position; }

    // Project world → screen using CACHED matrix/resolution.
    // Returns {0,0} if behind camera or cache not valid.
    vector2_t get_screen_position(const vector3_t& wp) const
    {
        if (!frame_cache_valid) return { 0.f, 0.f };

        const matrix4_t& m   = cached_matrix;
        const vector2_t& res = cached_resolution;

        float cx = m.m[0]*wp.x + m.m[4]*wp.y + m.m[8] *wp.z + m.m[12];
        float cy = m.m[1]*wp.x + m.m[5]*wp.y + m.m[9] *wp.z + m.m[13];
        float cw = m.m[3]*wp.x + m.m[7]*wp.y + m.m[11]*wp.z + m.m[15];

        if (cw <= 0.01f) return { 0.f, 0.f };

        float nx = cx / cw;
        float ny = cy / cw;

        return {
            (nx + 1.f) * 0.5f * res.x,
            (1.f - ny) * 0.5f * res.y
        };
    }
};

// ================================================================
//  Cached entity snapshot (one frame)
// ================================================================
struct actor_snapshot_t {
    uint64_t     addr       = 0;
    vector3_t    pos        = {};
    vector3_t    bounds_min = {};
    vector3_t    bounds_max = {};
    uint64_t     bitfield   = 0;
    int          id         = 0;
    float        health     = 100.f;
    float        health_max = 100.f;
    // Bones cached by background thread each update cycle.
    // Render thread and aimbot use these — no extra DMA read per frame.
    bone_array_t bones      = {};
    // Operator name and weapon string — resolved by background thread.
    // Render thread reads these; zero DMA in render path.
    std::string  op_name;
    std::string  weapon_name;
};

struct gadget_snapshot_t {
    gadget_t    gadget;
    uint64_t    owner_addr = 0;
};

// ================================================================
//  c_cache  —  thread-safe, scatter-read entity + gadget walker
// ================================================================
class c_cache
{
public:
    // Public read-only snapshots (swapped atomically each frame)
    std::vector<actor_snapshot_t>  actors;
    std::vector<gadget_snapshot_t> gadgets;

    // camera is a local object whose game_addr is updated each frame.
    // Reads inside c_camera methods go via DMA using game_addr as base.
    c_camera                        camera;        // local object — NOT a game-side ptr
    uint64_t                        cam_addr = 0;  // game-side VA (mirrors camera.game_addr)

    // GameManager state
    uint64_t gm_addr  = 0;
    bool     gm_valid = false;

    // Lightweight perf stats — written by cache thread, read by render thread.
    // Atomics are safe to read without locking.
    std::atomic<int>   stat_player_count{ 0 };   // last seen live enemy count
    std::atomic<int>   stat_tick_us{ 0 };         // last full tick time (microseconds)
    std::atomic<bool>  stat_gm_alive{ false };    // GameManager reachable

    // Mutex guards the actor/gadget vectors
    mutable std::mutex mtx;

    // ---- Lifecycle ----
    void start(int hz = 60);  // launches background thread
    void stop();

private:
    std::atomic<bool> m_running{ false };
    std::thread       m_thread;

    void loop(int hz);

    // ---- GameManager ----
    bool refresh_gamemanager();
    uint64_t read_decrypt_gm() const;

    // ---- Entity walker ----
    void update_entities();
    void update_gadgets_for(const actor_snapshot_t& snap,
                             std::vector<gadget_snapshot_t>& out);

    // ---- Camera ----
    void update_camera();

    // Per-instance timing/counter state.
    // Stored as members (not static locals) so they reset correctly on stop()/start() cycles.
    std::chrono::steady_clock::time_point m_gm_last{};
    int m_gadget_tick = 0;
};

// ================================================================
//  IMPLEMENTATION
// ================================================================

inline void c_cache::start(int hz) {
    m_running     = true;
    m_gm_last     = std::chrono::steady_clock::now();  // reset so GM refresh fires immediately
    m_gadget_tick = 0;                                  // reset gadget throttle counter
    m_thread      = std::thread(&c_cache::loop, this, hz);
}

inline void c_cache::stop() {
    m_running = false;
    if (m_thread.joinable()) m_thread.join();
}

inline void c_cache::loop(int hz) {
    using clk = std::chrono::steady_clock;
    const auto period = std::chrono::microseconds(1'000'000 / hz);

    // Initial GameManager discovery
    refresh_gamemanager();

    while (m_running) {
        auto t0 = clk::now();

        // Re-check GameManager every second in case of reload.
        // Uses m_gm_last (instance member) so the timer resets properly on stop()/start().
        if (clk::now() - m_gm_last > std::chrono::seconds(1)) {
            refresh_gamemanager();
            m_gm_last = clk::now();
        }

        if (gm_valid) {
            update_camera();
            update_entities();
        }

        // ---- Perf stats (atomic, no lock needed) ----
        {
            auto tick_us = std::chrono::duration_cast<std::chrono::microseconds>(
                               clk::now() - t0).count();
            stat_tick_us     = static_cast<int>(tick_us);
            stat_gm_alive    = gm_valid;

            // Count live enemy actors from last snapshot
            std::lock_guard<std::mutex> lk(mtx);
            int live = 0;
            for (auto& a : actors) {
                uint8_t b3 = (a.bitfield >> 24) & 0xFF;
                uint8_t b4 = (a.bitfield >> 32) & 0xFF;
                bool dead = (b3 == 0xFA) || (b4 == 0x80);
                bool local= (b4 == 0x02);
                if (!dead && !local) ++live;
            }
            stat_player_count = live;
        }

        auto elapsed = clk::now() - t0;
        if (elapsed < period)
            std::this_thread::sleep_for(period - elapsed);
    }
}

inline uint64_t c_cache::read_decrypt_gm() const {
    uint64_t enc = driver.read<uint64_t>(driver.process_base + offsets::GAMEMANAGER_STATIC);
    if (!enc) return 0;
    return decryption::decrypt_auto(enc);
}

inline bool c_cache::refresh_gamemanager() {
    uint64_t addr = read_decrypt_gm();
    gm_valid = decryption::valid_ptr(addr);
    gm_addr  = gm_valid ? addr : 0;
    return gm_valid;
}

inline void c_cache::update_camera() {
    uint64_t ptr = 0;

    if (offsets::CAM_STATIC_OFFSET) {
        // Preferred path: direct static pointer found by sigscan
        ptr = driver.read<uint64_t>(driver.process_base + offsets::CAM_STATIC_OFFSET);
    }

    if (!decryption::valid_ptr(ptr) && gm_valid) {
        // Fallback: read camera ptr from GameManager chain.
        // In R6S the ViewportManager sits at GM + 0x60 and the main camera is +0x0
        // from the first active viewport.  Adjust if the offset drifts.
        uint64_t vp_mgr = driver.read<uint64_t>(gm_addr + 0x60);
        if (decryption::valid_ptr(vp_mgr)) {
            uint64_t vp0 = driver.read<uint64_t>(vp_mgr + 0x0);
            if (decryption::valid_ptr(vp0))
                ptr = vp0;
        }
    }

    if (!decryption::valid_ptr(ptr)) return;

    // Store the game-side address in both cam_addr and the local camera object.
    // c_camera is a local struct — game_addr is the only address used for DMA reads.
    cam_addr         = ptr;
    camera.game_addr = ptr;

    // Pull matrix/resolution/position into the per-frame cache.
    // Render thread uses these cached values — zero DMA in render path.
    camera.refresh_frame_cache();
}

inline void c_cache::update_entities() {
    // ---- Layer 1: entity list ptr + count ----
    auto scatter = driver.create_scatter_handle();
    if (!scatter) return;

    uint64_t list_ptr  = 0;
    int32_t  ent_count = 0;

    VMMDLL_Scatter_PrepareEx(scatter, gm_addr + offsets::GM_ENTITY_LIST,
                             sizeof(uint64_t), reinterpret_cast<PBYTE>(&list_ptr), nullptr);
    VMMDLL_Scatter_PrepareEx(scatter, gm_addr + offsets::GM_ENTITY_COUNT,
                             sizeof(int32_t),  reinterpret_cast<PBYTE>(&ent_count), nullptr);

    driver.execute_scatter_read(scatter);
    driver.close_scatter_handle(scatter);

    if (!decryption::valid_ptr(list_ptr) || ent_count <= 0 || ent_count > 100)
        return;

    // ---- Layer 2: entity pointers ----
    std::vector<uint64_t> ptrs(ent_count, 0);
    scatter = driver.create_scatter_handle();
    if (!scatter) return;

    for (int i = 0; i < ent_count; ++i) {
        VMMDLL_Scatter_PrepareEx(scatter,
                                 list_ptr + static_cast<uint64_t>(i) * offsets::ENTITY_STRIDE,
                                 sizeof(uint64_t),
                                 reinterpret_cast<PBYTE>(&ptrs[i]), nullptr);
    }
    driver.execute_scatter_read(scatter);
    driver.close_scatter_handle(scatter);

    // ---- Layer 3: actor fields (position, bounds, bitfield, id, health, weapon ptr) ----
    // Build snapshot buffers
    struct raw_t {
        vector3_t pos            = {};
        vector3_t bmin           = {};
        vector3_t bmax           = {};
        uint64_t  bitfield       = 0;
        int32_t   id             = 0;
        float     hp             = 0.f;
        float     hp_max         = 0.f;
        uint64_t  weapon_name_ptr= 0;  // pointer to weapon name string on target PC
    };
    std::vector<raw_t> raws(ent_count);

    scatter = driver.create_scatter_handle();
    if (!scatter) return;

    for (int i = 0; i < ent_count; ++i) {
        uint64_t a = ptrs[i];
        if (!decryption::valid_ptr(a)) continue;
        VMMDLL_Scatter_PrepareEx(scatter, a + offsets::ACTOR_POSITION,
                                 sizeof(vector3_t), reinterpret_cast<PBYTE>(&raws[i].pos),             nullptr);
        VMMDLL_Scatter_PrepareEx(scatter, a + offsets::ACTOR_BOUNDS_MIN,
                                 sizeof(vector3_t), reinterpret_cast<PBYTE>(&raws[i].bmin),            nullptr);
        VMMDLL_Scatter_PrepareEx(scatter, a + offsets::ACTOR_BOUNDS_MAX,
                                 sizeof(vector3_t), reinterpret_cast<PBYTE>(&raws[i].bmax),            nullptr);
        VMMDLL_Scatter_PrepareEx(scatter, a + offsets::ACTOR_BITFIELD,
                                 sizeof(uint64_t),  reinterpret_cast<PBYTE>(&raws[i].bitfield),        nullptr);
        VMMDLL_Scatter_PrepareEx(scatter, a + offsets::ACTOR_ID,
                                 sizeof(int32_t),   reinterpret_cast<PBYTE>(&raws[i].id),              nullptr);
        VMMDLL_Scatter_PrepareEx(scatter, a + offsets::ACTOR_HEALTH_CUR,
                                 sizeof(float),     reinterpret_cast<PBYTE>(&raws[i].hp),              nullptr);
        VMMDLL_Scatter_PrepareEx(scatter, a + offsets::ACTOR_HEALTH_MAX,
                                 sizeof(float),     reinterpret_cast<PBYTE>(&raws[i].hp_max),          nullptr);
        VMMDLL_Scatter_PrepareEx(scatter, a + offsets::ACTOR_WEAPON_NAME_PTR,
                                 sizeof(uint64_t),  reinterpret_cast<PBYTE>(&raws[i].weapon_name_ptr), nullptr);
    }
    driver.execute_scatter_read(scatter);
    driver.close_scatter_handle(scatter);

    // ---- Build snapshots + gadgets ----
    std::vector<actor_snapshot_t>  new_actors;
    std::vector<gadget_snapshot_t> new_gadgets;
    new_actors.reserve(ent_count);

    for (int i = 0; i < ent_count; ++i) {
        uint64_t a = ptrs[i];
        if (!decryption::valid_ptr(a)) continue;

        const raw_t& r = raws[i];
        // Player filter (mirrors ref repo)
        if (r.id <= 0 || r.id >= 1000) continue;

        actor_snapshot_t snap{};
        snap.addr       = a;
        snap.pos        = r.pos;
        snap.bounds_min = r.bmin;
        snap.bounds_max = r.bmax;
        snap.bitfield   = r.bitfield;
        snap.id         = r.id;
        snap.health     = r.hp;
        snap.health_max = r.hp_max > 0.f ? r.hp_max : 100.f;

        // Operator name — pure map lookup from already-read id; zero DMA.
        {
            auto it = g_op_names.find(r.id);
            snap.op_name = (it != g_op_names.end()) ? it->second
                                                     : "Op#" + std::to_string(r.id);
        }

        // Weapon name — follow the name ptr (read in same scatter above).
        // Resolved here in the background thread; render thread reads snap.weapon_name.
        if (decryption::valid_ptr(r.weapon_name_ptr)) {
            char wbuf[33] = {};
            DWORD br = 0;
            VMMDLL_MemReadEx(driver.vmm_handle, driver.process_id,
                             r.weapon_name_ptr,
                             reinterpret_cast<PBYTE>(wbuf), 32, &br,
                             VMMDLL_FLAG_NOCACHE);
            wbuf[32] = '\0';
            snap.weapon_name = wbuf;
        }

        new_actors.push_back(snap);
    }

    // ---- Bone batch scatter: ALL actors in one round-trip ----
    // One scatter handle covers every bone of every actor — far cheaper than
    // N separate handles (N = player count, usually 4-9).
    if (!new_actors.empty()) {
        auto bone_scatter = driver.create_scatter_handle();
        if (bone_scatter) {
            for (auto& s : new_actors) {
                uint64_t bone_base = s.addr + offsets::ACTOR_BONE_BASE;
                for (int bi = 0; bi < offsets::BONE_COUNT; ++bi) {
                    uint64_t baddr = bone_base
                                   + static_cast<uint64_t>(bi) * offsets::BONE_NODE_STRIDE
                                   + offsets::BONE_POS_OFFSET;
                    VMMDLL_Scatter_PrepareEx(bone_scatter, baddr, sizeof(vector3_t),
                        reinterpret_cast<PBYTE>(&s.bones[bi].pos), nullptr);
                }
            }
            driver.execute_scatter_read(bone_scatter);
            driver.close_scatter_handle(bone_scatter);
        }
    }

    // ---- Gadget update: throttled to ~10 Hz (every 6th tick at 60 Hz) ----
    // Gadgets are static once placed; reading them every frame wastes DMA budget.
    // On off-ticks we simply skip — the previous gadget snapshot stays in `gadgets`.
    // m_gadget_tick is an instance member (not static local) so it resets on stop()/start().
    const bool update_gads = (++m_gadget_tick >= 6);
    if (update_gads) {
        m_gadget_tick = 0;
        for (const auto& s : new_actors)
            update_gadgets_for(s, new_gadgets);
    }

    std::lock_guard<std::mutex> lk(mtx);
    actors = std::move(new_actors);
    if (update_gads)
        gadgets = std::move(new_gadgets);
}

inline void c_cache::update_gadgets_for(const actor_snapshot_t& snap,
                                         std::vector<gadget_snapshot_t>& out)
{
    uint64_t list_ptr  = driver.read<uint64_t>(snap.addr + offsets::ACTOR_GADGET_LIST);
    int32_t  gad_count = driver.read<int32_t> (snap.addr + offsets::ACTOR_GADGET_COUNT);

    if (!decryption::valid_ptr(list_ptr) || gad_count <= 0 || gad_count > 16)
        return;

    auto scatter = driver.create_scatter_handle();
    if (!scatter) return;

    struct raw_gad_t {
        int32_t   type   = 0;
        vector3_t pos    = {};
        bool      active = false;
    };
    std::vector<raw_gad_t> rgs(gad_count);

    for (int i = 0; i < gad_count; ++i) {
        uint64_t ga = list_ptr + static_cast<uint64_t>(i) * offsets::GADGET_STRIDE;
        VMMDLL_Scatter_PrepareEx(scatter, ga + offsets::GADGET_TYPE_OFFSET,
                                 sizeof(int32_t),   reinterpret_cast<PBYTE>(&rgs[i].type),   nullptr);
        VMMDLL_Scatter_PrepareEx(scatter, ga + offsets::GADGET_POS_OFFSET,
                                 sizeof(vector3_t), reinterpret_cast<PBYTE>(&rgs[i].pos),    nullptr);
        VMMDLL_Scatter_PrepareEx(scatter, ga + offsets::GADGET_ACTIVE_OFFSET,
                                 sizeof(bool),      reinterpret_cast<PBYTE>(&rgs[i].active), nullptr);
    }
    driver.execute_scatter_read(scatter);
    driver.close_scatter_handle(scatter);

    for (int i = 0; i < gad_count; ++i) {
        gadget_t g{};
        g.type   = static_cast<gadget_type_t>(rgs[i].type);
        g.world  = rgs[i].pos;
        g.active = rgs[i].active;
        if (g.valid())
            out.push_back({ g, snap.addr });
    }
}

inline c_cache g_cache;
