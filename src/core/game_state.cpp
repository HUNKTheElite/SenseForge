#include "game_state.h"

namespace sf {

const char* surfaceName(Surface s) {
    static const char* n[] = {"unknown", "tarmac", "concrete", "gravel", "dirt", "mud", "grass", "sand", "snow",
                              "ice", "wood", "metal", "water", "rock", "carpet", "tile", "glass", "rumblestrip"};
    return unsigned(s) < unsigned(Surface::Count) ? n[unsigned(s)] : "?";
}

const char* vehicleKindName(VehicleKind k) {
    static const char* n[] = {"none", "car", "sports", "muscle", "heavy", "offroad", "motorcycle", "bicycle",
                              "boat", "helicopter", "plane"};
    return unsigned(k) < unsigned(VehicleKind::Count) ? n[unsigned(k)] : "?";
}

const char* weaponClassName(WeaponClass c) {
    static const char* n[] = {"none", "unarmed", "melee", "pistol", "heavypistol", "smg", "rifle", "machinegun",
                              "shotgun", "sniper", "launcher", "thrown", "bow", "electric", "minigun"};
    return unsigned(c) < unsigned(WeaponClass::Count) ? n[unsigned(c)] : "?";
}

const char* eventName(EventType t) {
    static const char* n[] = {"impact", "shot", "dryfire", "reload_start", "reload_end", "gearshift", "footstep",
                              "landing", "explosion", "damage", "water_entry", "thunder", "swim_stroke",
                              "weapon_switch", "wanted_up", "death", "melee_hit"};
    return unsigned(t) < unsigned(EventType::Count) ? n[unsigned(t)] : "?";
}

const char* contextName(PlayContext c) {
    static const char* n[] = {"unknown", "driving", "on-foot", "combat", "swimming", "flying", "menu"};
    return unsigned(c) <= unsigned(PlayContext::Menu) ? n[unsigned(c)] : "?";
}

} // namespace sf
