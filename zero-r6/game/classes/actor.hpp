#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <array>
#include <limits>
#include "../offsets.hpp"
#include "../../dependencies/math/math.hpp"
#include "../../dependencies/memory/memory.hpp"

// ================================================================
//  c_actor  —  mirrors ref repo classes.cpp, extended with:
//    - operator name map (100+ operators)
//    - full bone array read
//    - get_closest_bone_idx()   (aimbot utility)
//    - health, weapon, visibility
// ================================================================

// Operator name lookup  (operator id → display name)
// IDs are the int values read from ACTOR_ID offset; map contains known operators.
// Unknown IDs fall back to "Op#<id>".
inline const std::unordered_map<int, std::string> g_op_names = {
    // Attackers
    {  1, "Ash"       }, {  2, "Thermite"  }, {  3, "Thatcher"  }, {  4, "Sledge"   },
    {  5, "Twitch"    }, {  6, "Montagne"  }, {  7, "Glaz"      }, {  8, "Fuze"     },
    {  9, "Blitz"     }, { 10, "IQ"        }, { 11, "Buck"       }, { 12, "Blackbeard"},
    { 13, "Capitao"   }, { 14, "Hibana"    }, { 15, "Jackal"     }, { 16, "Ying"     },
    { 17, "Zofia"     }, { 18, "Dokkaebi"  }, { 19, "Lion"       }, { 20, "Finka"    },
    { 21, "Maverick"  }, { 22, "Nomad"     }, { 23, "Gridlock"   }, { 24, "Nokk"     },
    { 25, "Amaru"     }, { 26, "Kali"      }, { 27, "Iana"       }, { 28, "Ace"      },
    { 29, "Zero"      }, { 30, "Flores"    }, { 31, "Osa"        }, { 32, "Sens"     },
    { 33, "Grim"      }, { 34, "Brava"     }, { 35, "Ram"        }, { 36, "Deimos"   },
    { 37, "Rauora"    }, { 38, "Striker"   },
    // Defenders
    { 51, "Smoke"     }, { 52, "Mute"      }, { 53, "Castle"     }, { 54, "Pulse"    },
    { 55, "Doc"       }, { 56, "Rook"      }, { 57, "Kapkan"     }, { 58, "Tachanka" },
    { 59, "Jager"     }, { 60, "Bandit"    }, { 61, "Frost"      }, { 62, "Valkyrie" },
    { 63, "Caveira"   }, { 64, "Echo"      }, { 65, "Mira"       }, { 66, "Lesion"   },
    { 67, "Ela"       }, { 68, "Vigil"     }, { 69, "Maestro"    }, { 70, "Alibi"    },
    { 71, "Clash"     }, { 72, "Kaid"      }, { 73, "Mozzie"     }, { 74, "Warden"   },
    { 75, "Goyo"      }, { 76, "Wamai"     }, { 77, "Oryx"       }, { 78, "Melusi"   },
    { 79, "Aruni"     }, { 80, "Thunderbird"},{ 81, "Thorn"      }, { 82, "Azami"    },
    { 83, "Solis"     }, { 84, "Fenrir"    }, { 85, "Tubarao"    }, { 86, "Skopos"   },
    { 87, "Recruit_A" }, { 88, "Recruit_D" },
};

// ================================================================
//  Bone data
// ================================================================
struct bone_t {
    vector3_t pos;
    int        parent = -1;
};

using bone_array_t = std::array<bone_t, offsets::BONE_COUNT>;

// ================================================================
//  c_actor
// ================================================================
class c_actor
{
public:
    enum class status_t { DEAD_1, DEAD_2, TEAM, LOCAL, VALID };

    uint64_t get_instance() const { return reinterpret_cast<uint64_t>(this); }

    // ---- Core reads (mirrors ref repo) ----
    status_t get_status() const
    {
        uint64_t bf = driver.read<uint64_t>(get_instance() + offsets::ACTOR_BITFIELD);
        uint8_t byte3 = (bf >> 24) & 0xFF;
        uint8_t byte4 = (bf >> 32) & 0xFF;

        if (byte3 == 0xFA) return status_t::DEAD_1;
        if (byte4 == 0x80) return status_t::DEAD_2;
        if (byte4 == 0x02) return status_t::TEAM;
        if (byte4 == 0x00) return status_t::LOCAL;
        return status_t::VALID;
    }

    bool is_player() const
    {
        int id = driver.read<int>(get_instance() + offsets::ACTOR_ID);
        return id > 0 && id < 1000;
    }

    vector3_t get_position() const {
        return driver.read<vector3_t>(get_instance() + offsets::ACTOR_POSITION);
    }

    std::pair<vector3_t, vector3_t> get_bounds() const {
        vector3_t mn = driver.read<vector3_t>(get_instance() + offsets::ACTOR_BOUNDS_MIN);
        vector3_t mx = driver.read<vector3_t>(get_instance() + offsets::ACTOR_BOUNDS_MAX);
        return { mn, mx };
    }

    // ---- Extended reads ----
    float get_health() const {
        return driver.read<float>(get_instance() + offsets::ACTOR_HEALTH_CUR);
    }

    float get_health_max() const {
        float v = driver.read<float>(get_instance() + offsets::ACTOR_HEALTH_MAX);
        return v > 0.f ? v : 100.f;
    }

    int get_id() const {
        return driver.read<int>(get_instance() + offsets::ACTOR_ID);
    }

    std::string get_op_name() const {
        int id = get_id();
        auto it = g_op_names.find(id);
        if (it != g_op_names.end()) return it->second;
        return "Op#" + std::to_string(id);
    }

    std::string get_weapon_name() const {
        uint64_t ptr = driver.read<uint64_t>(get_instance() + offsets::ACTOR_WEAPON_NAME_PTR);
        if (!decryption::valid_ptr(ptr)) return "";
        char buf[33] = {};
        DWORD br = 0;
        VMMDLL_MemReadEx(driver.vmm_handle, driver.process_id,
                         ptr, reinterpret_cast<PBYTE>(buf), 32, &br, VMMDLL_FLAG_NOCACHE);
        buf[32] = '\0';
        return buf;
    }

    // ---- Bone system ----
    // Scatter-reads all bone positions in one pass
    bone_array_t read_bones() const
    {
        bone_array_t bones{};
        uint64_t base = get_instance() + offsets::ACTOR_BONE_BASE;

        auto scatter = driver.create_scatter_handle();
        if (!scatter) return bones;

        // Prepare all bone position reads
        for (int i = 0; i < offsets::BONE_COUNT; ++i) {
            uint64_t addr = base
                          + static_cast<uint64_t>(i) * offsets::BONE_NODE_STRIDE
                          + offsets::BONE_POS_OFFSET;
            VMMDLL_Scatter_PrepareEx(scatter, addr, sizeof(vector3_t),
                                     reinterpret_cast<PBYTE>(&bones[i].pos), nullptr);
        }
        driver.execute_scatter_read(scatter);
        driver.close_scatter_handle(scatter);
        return bones;
    }

    // Returns the bone index (0..BONE_COUNT-1) whose screen projection
    // is closest to screen centre (crosshair), within FOV radius in pixels.
    // Returns -1 if none in range.
    int get_closest_bone_idx(const bone_array_t& bones,
                              const class c_camera* cam,
                              float fov_px,
                              float screen_cx, float screen_cy) const;

    // Convenience: same but reads bones internally (slower, only call once per frame)
    int get_closest_bone_idx_read(const class c_camera* cam,
                                   float fov_px,
                                   float screen_cx, float screen_cy) const
    {
        bone_array_t b = read_bones();
        return get_closest_bone_idx(b, cam, fov_px, screen_cx, screen_cy);
    }
};

// ---- get_closest_bone_idx implementation ----
// Defined here (header-only) to avoid a separate .cpp
inline int c_actor::get_closest_bone_idx(
    const bone_array_t& bones,
    const c_camera*     cam,
    float               fov_px,
    float               screen_cx,
    float               screen_cy) const
{
    float best_dist = fov_px;  // threshold = FOV radius in pixels
    int   best_idx  = -1;

    for (int i = 0; i < offsets::BONE_COUNT; ++i) {
        const vector3_t& wp = bones[i].pos;
        if (wp.x == 0.f && wp.y == 0.f && wp.z == 0.f) continue;

        // Forward-declare cam usage; full type is in cache.hpp
        // We call cam->get_screen_position below — cam must be complete here.
        vector2_t sp = const_cast<c_camera*>(cam)->get_screen_position(wp);
        if (sp.x == 0.f && sp.y == 0.f) continue;

        float dx = sp.x - screen_cx;
        float dy = sp.y - screen_cy;
        float d  = std::sqrt(dx * dx + dy * dy);

        if (d < best_dist) {
            best_dist = d;
            best_idx  = i;
        }
    }
    return best_idx;
}
