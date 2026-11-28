#pragma once
#include <cstdint>
#include <string>
#include "../offsets.hpp"
#include "../../dependencies/math/math.hpp"
#include "../../dependencies/memory/memory.hpp"

// ================================================================
//  Gadget system
// ================================================================

enum class gadget_type_t : int32_t {
    UNKNOWN           =  0,
    BARBED_WIRE       =  1,
    DEPLOY_SHIELD     =  2,
    NITRO_CELL        =  3,
    CLAYMORE          =  4,
    PROXIMITY_ALARM   =  5,
    BULLETPROOF_CAM   =  6,
    OBS_BLOCKER       =  7,
    KAPKAN_EDB        =  8,
    PULSE_HB          =  9,
    ECHO_DRONE        = 10,
    MOZZIE_PEST       = 11,
    MAESTRO_EVIL_EYE  = 12,
    VALK_BLACK_EYE    = 13,
    FROST_MAT         = 14,
    GOYO_MIRROR       = 15,
    JAGER_ADCP        = 16,
    BANDIT_CBE        = 17,
    SMOKE_RC          = 18,
    CASTLE_CCW        = 19,
    ROOK_ARMOR        = 20,
    DOC_STIM          = 21,
    ELA_GRZMOT        = 22,
    NOMAD_AIRJAB      = 23,
    THORN_RAZORBLOOM  = 24,
    TRAX_STINGER      = 25,
    COUNT             = 26,
};

inline const char* gadget_name(gadget_type_t t) {
    switch (t) {
    case gadget_type_t::BARBED_WIRE:      return "Barbed Wire";
    case gadget_type_t::DEPLOY_SHIELD:    return "Deploy Shield";
    case gadget_type_t::NITRO_CELL:       return "Nitro Cell";
    case gadget_type_t::CLAYMORE:         return "Claymore";
    case gadget_type_t::PROXIMITY_ALARM:  return "Prox Alarm";
    case gadget_type_t::BULLETPROOF_CAM:  return "BP Cam";
    case gadget_type_t::OBS_BLOCKER:      return "Obs Blocker";
    case gadget_type_t::KAPKAN_EDB:       return "Kapkan EDB";
    case gadget_type_t::PULSE_HB:         return "Pulse HB";
    case gadget_type_t::ECHO_DRONE:       return "Echo Drone";
    case gadget_type_t::MOZZIE_PEST:      return "Mozzie Pest";
    case gadget_type_t::MAESTRO_EVIL_EYE: return "Evil Eye";
    case gadget_type_t::VALK_BLACK_EYE:   return "Black Eye";
    case gadget_type_t::FROST_MAT:        return "Frost Mat";
    case gadget_type_t::GOYO_MIRROR:      return "Goyo Mirror";
    case gadget_type_t::JAGER_ADCP:       return "ADS";
    case gadget_type_t::BANDIT_CBE:       return "CBE";
    case gadget_type_t::SMOKE_RC:         return "RC Canister";
    case gadget_type_t::CASTLE_CCW:       return "CCW";
    case gadget_type_t::ROOK_ARMOR:       return "Armor Pack";
    case gadget_type_t::DOC_STIM:         return "Stim Pistol";
    case gadget_type_t::ELA_GRZMOT:       return "Grzmot";
    case gadget_type_t::NOMAD_AIRJAB:     return "Airjab";
    case gadget_type_t::THORN_RAZORBLOOM: return "Razorbloom";
    case gadget_type_t::TRAX_STINGER:     return "Stinger";
    default:                              return "Unknown";
    }
}

struct gadget_t {
    gadget_type_t type    = gadget_type_t::UNKNOWN;
    vector3_t     world   = {};
    bool          active  = false;

    static gadget_t read(uint64_t gadget_addr) {
        gadget_t g{};
        g.type   = driver.read<gadget_type_t>(gadget_addr + offsets::GADGET_TYPE_OFFSET);
        g.world  = driver.read<vector3_t>    (gadget_addr + offsets::GADGET_POS_OFFSET);
        g.active = driver.read<bool>         (gadget_addr + offsets::GADGET_ACTIVE_OFFSET);
        return g;
    }

    bool valid() const {
        return active
            && type > gadget_type_t::UNKNOWN
            && type < gadget_type_t::COUNT
            && !world.empty();
    }

    const char* name() const { return gadget_name(type); }
};
