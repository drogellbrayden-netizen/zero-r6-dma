#pragma once
#include <cstdint>
#include <intrin.h>

// ================================================================
//  Rainbow Six Siege — Year 10 offset sheet
//  XOR+ROL decryption mirrors the ref repo pattern (classes.cpp)
//  Update GAMEMANAGER_OFFSET / XOR_KEY / ROL_BITS after each patch
//  via sigscan.hpp auto-discovery or DMA-CE manual trace.
// ================================================================

namespace offsets
{
    // ---- GameManager encrypted static ----
    // These are runtime variables patched by sigscan at startup — NOT constexpr.
    // GAMEMANAGER_STATIC starts with a known-good fallback offset; sigscan overwrites it.
    inline uint64_t GAMEMANAGER_STATIC = 0x5000000; // overwritten by sigscan if found
    inline constexpr uint64_t GAMEMANAGER_XOR    = 0x0;  // legacy; decryption::g_xor_key used instead
    inline constexpr int      GAMEMANAGER_ROL    = 0;    // legacy; decryption::g_rol_bits used instead

    // ---- GameManager internals ----
    inline constexpr uint64_t GM_ENTITY_LIST     = 0x1D0;
    inline constexpr uint64_t GM_ENTITY_COUNT    = 0x1D8;
    inline constexpr uint64_t GM_LOCAL_PLAYER    = 0x1E0;
    inline constexpr uint64_t GM_ROUND_TIMER     = 0x200;
    inline constexpr uint64_t ENTITY_STRIDE      = 0x8;

    // ---- Actor (from ref classes.cpp — stable across seasons) ----
    inline constexpr uint64_t ACTOR_POSITION     = 0x50;   // vector3_t  X Y Z
    inline constexpr uint64_t ACTOR_BOUNDS_MIN   = 0x84;   // vector3_t
    inline constexpr uint64_t ACTOR_BOUNDS_MAX   = 0x90;   // vector3_t
    inline constexpr uint64_t ACTOR_BITFIELD      = 0xB0;   // u64 — dead/team/local flags
    inline constexpr uint64_t ACTOR_ID            = 0x1C;   // int  >0 && <1000 → player

    // ---- Bone chain ----
    // Each bone node is 0x70 bytes; root at ACTOR_BONE_BASE
    inline constexpr uint64_t ACTOR_BONE_BASE    = 0x1A0;
    inline constexpr uint64_t BONE_NODE_STRIDE   = 0x70;
    inline constexpr uint64_t BONE_POS_OFFSET    = 0x10;   // vector3_t within node
    inline constexpr uint64_t BONE_PARENT_OFFSET = 0x50;   // int parent index

    // Bone indices used by aimbot closest-bone
    inline constexpr int BONE_HEAD    = 0;
    inline constexpr int BONE_NECK    = 1;
    inline constexpr int BONE_CHEST   = 2;
    inline constexpr int BONE_PELVIS  = 3;
    inline constexpr int BONE_LSHOULDER = 4;
    inline constexpr int BONE_RSHOULDER = 5;
    inline constexpr int BONE_LELBOW  = 6;
    inline constexpr int BONE_RELBOW  = 7;
    inline constexpr int BONE_LHAND   = 8;
    inline constexpr int BONE_RHAND   = 9;
    inline constexpr int BONE_LKNEE   = 10;
    inline constexpr int BONE_RKNEE   = 11;
    inline constexpr int BONE_LFOOT   = 12;
    inline constexpr int BONE_RFOOT   = 13;
    inline constexpr int BONE_COUNT   = 14;

    // ---- Camera (from ref classes.cpp — stable) ----
    inline constexpr uint64_t CAM_MATRIX     = 0x240;  // matrix4_t  (4×4 row-major)
    inline constexpr uint64_t CAM_RESOLUTION = 0x380;  // vector2_t  width/height
    inline constexpr uint64_t CAM_POSITION   = 0x340;  // vector3_t

    // Static camera ptr offset from module base.
    // This is a runtime variable (not constexpr) because sigscan patches it in at startup.
    // If sigscan doesn't find it, we fall back to reading the cam ptr from the GameManager chain.
    inline uint64_t CAM_STATIC_OFFSET = 0x0;   // set by sigscan or manual CE trace at runtime

    // ---- Gadget ----
    // Gadget list hangs off the actor; each slot is GADGET_STRIDE bytes
    inline constexpr uint64_t ACTOR_GADGET_LIST   = 0x2D0;
    inline constexpr uint64_t ACTOR_GADGET_COUNT  = 0x2D8;
    inline constexpr uint64_t GADGET_STRIDE       = 0x40;
    inline constexpr uint64_t GADGET_TYPE_OFFSET  = 0x08;  // int32 gadget_type_t
    inline constexpr uint64_t GADGET_POS_OFFSET   = 0x10;  // vector3_t world position
    inline constexpr uint64_t GADGET_ACTIVE_OFFSET = 0x1C; // bool — deployed/active

    // ---- Health ----
    inline constexpr uint64_t ACTOR_HEALTH_CUR    = 0x160; // float
    inline constexpr uint64_t ACTOR_HEALTH_MAX    = 0x164; // float

    // ---- Operator name string ptr (UTF-8, max 32 chars) ----
    inline constexpr uint64_t ACTOR_OP_NAME_PTR   = 0x2A0;
    inline constexpr uint64_t ACTOR_WEAPON_NAME_PTR = 0x320;
}

// ================================================================
//  Decryption helpers  —  XOR then ROL (or ROR as fallback)
//  key / bits patched in at runtime by sigscan.hpp
// ================================================================
namespace decryption
{
    inline uint64_t g_xor_key = offsets::GAMEMANAGER_XOR;
    inline int      g_rol_bits = offsets::GAMEMANAGER_ROL;

    inline uint64_t decrypt(uint64_t enc) {
        return _rotl64(enc ^ g_xor_key, g_rol_bits);
    }

    inline uint64_t decrypt_ror(uint64_t enc) {
        return _rotr64(enc ^ g_xor_key, g_rol_bits);
    }

    inline bool valid_ptr(uint64_t addr) {
        return addr >= 0x10000ULL && addr <= 0x7FFFFFFFFFFFULL;
    }

    // Try ROL, then ROR; return 0 if neither validates
    inline uint64_t decrypt_auto(uint64_t enc) {
        uint64_t a = decrypt(enc);
        if (valid_ptr(a)) return a;
        a = decrypt_ror(enc);
        if (valid_ptr(a)) return a;
        return 0;
    }
}
