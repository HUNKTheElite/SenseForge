#include "profile.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <filesystem>

namespace sf {

std::string toLower(std::string s) {
    for (auto& c : s) c = char(std::tolower(uint8_t(c)));
    return s;
}

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

std::map<std::string, std::string> parseIni(const std::string& text) {
    std::map<std::string, std::string> kv;
    std::istringstream in(text);
    std::string line, section;
    while (std::getline(in, line)) {
        auto c = line.find_first_of(";#");
        if (c != std::string::npos) line = line.substr(0, c);
        line = trim(line);
        if (line.empty()) continue;
        if (line.front() == '[' && line.back() == ']') {
            section = toLower(trim(line.substr(1, line.size() - 2)));
            continue;
        }
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = toLower(trim(line.substr(0, eq))), v = trim(line.substr(eq + 1));
        kv[section.empty() ? k : section + "." + k] = v;
    }
    return kv;
}

static float f(const std::map<std::string, std::string>& kv, const char* k, float def) {
    auto it = kv.find(k);
    if (it == kv.end()) return def;
    try { return std::stof(it->second); } catch (...) { return def; }
}

bool parseProfile(const std::string& text, Profile& p, std::string* err) {
    auto kv = parseIni(text);
    auto get = [&](const char* k, const std::string& def) {
        auto it = kv.find(k);
        return it == kv.end() ? def : it->second;
    };
    p.id = get("game.id", p.id);
    p.name = get("game.name", p.name);
    std::string procs = get("game.process", "");
    std::stringstream ss(procs);
    std::string item;
    while (std::getline(ss, item, ',')) {
        item = toLower(trim(item));
        if (!item.empty()) p.processes.push_back(item);
    }
    p.adapter = toLower(get("game.adapter", p.adapter));
    p.port = int(f(kv, "game.port", float(p.port)));
    p.genre = toLower(get("game.genre", p.genre));
    std::string nat = toLower(get("game.native_dualsense", "none"));
    p.native = nat == "triggers" ? NativeSupport::Triggers : nat == "full" ? NativeSupport::Full
             : nat == "unknown" ? NativeSupport::Unknown : NativeSupport::None;
    p.pcNative = p.native == NativeSupport::Triggers ? uint8_t(FeatTriggers | FeatLightbar)
               : p.native == NativeSupport::Full ? uint8_t(FeatAll)
               : p.native == NativeSupport::Unknown ? uint8_t(FeatTriggers | FeatLightbar) : uint8_t(0);
    if (auto it = kv.find("pc.native"); it != kv.end()) p.pcNative = parseFeatures(it->second);
    if (auto it = kv.find("ps5.features"); it != kv.end()) p.ps5Features = parseFeatures(it->second);
    std::string mode = toLower(get("game.mode", "replace"));
    p.mode = (mode == "augment" || mode == "parity") ? IntegrationMode::Augment : mode == "passive" ? IntegrationMode::Passive
                                                                               : IntegrationMode::Replace;
    p.takeoverTriggers = get("game.takeover_triggers", "0") == "1";
    p.settingsMenu = toLower(get("settings.menu", p.settingsMenu));
    p.audioFallback = get("game.audio_fallback", p.adapter == "audio" ? "1" : "0") == "1";

    // Start from the genre template, then apply explicit overrides.
    p.gains = genreTemplate(p.genre).gains;
    auto& g = p.gains;
    if (p.adapter == "audio") g.passthrough = std::max(g.passthrough, 0.5f);
    g.master = f(kv, "modules.master", g.master);
    g.vehicle = f(kv, "modules.vehicle", g.vehicle);
    g.weapon = f(kv, "modules.weapon", g.weapon);
    g.footsteps = f(kv, "modules.footsteps", g.footsteps);
    g.environment = f(kv, "modules.environment", g.environment);
    g.vitals = f(kv, "modules.vitals", g.vitals);
    std::string ti = toLower(get("settings.trigger_intensity", ""));
    if (!ti.empty()) g.triggers = triggerIntensityPreset(ti);
    g.triggers = f(kv, "modules.triggers", g.triggers);
    g.leftTrigger = f(kv, "settings.left_trigger_strength", g.leftTrigger);
    g.rightTrigger = f(kv, "settings.right_trigger_strength", g.rightTrigger);
    g.triggerResistance = get("settings.trigger_resistance", g.triggerResistance ? "1" : "0") == "1";
    g.triggerVibration = get("settings.trigger_vibration", g.triggerVibration ? "1" : "0") == "1";
    std::string vm = toLower(get("settings.vibration_mode", ""));
    if (vm == "functional") g.vibration = VibrationMode::Functional;
    else if (vm == "off") g.vibration = VibrationMode::Off;
    else if (vm == "experiential") g.vibration = VibrationMode::Experiential;
    std::string st = toLower(get("settings.haptic_style", ""));
    if (st == "classic") g.style = HapticStyle::Classic;
    else if (st == "hd") g.style = HapticStyle::HD;
    g.lightbarBrightness = f(kv, "settings.lightbar_brightness", g.lightbarBrightness);
    g.combatCues = get("settings.combat_vibration_cues", g.combatCues ? "1" : "0") == "1";
    g.dialogueHaptics = get("settings.dialogue_haptics", g.dialogueHaptics ? "1" : "0") == "1";
    if (auto it = kv.find("settings.vibration_intensity"); it != kv.end()) {
        try { g.master = std::stof(it->second); } catch (...) {}
    }
    g.speaker = f(kv, "modules.speaker", g.speaker);
    g.speakerVolume = f(kv, "settings.speaker_volume", g.speakerVolume);
    g.passthrough = f(kv, "modules.passthrough", g.passthrough);
    g.inputHaptics = f(kv, "modules.input_haptics", g.inputHaptics);
    p.tonePreset = toLower(get("audio.tone", p.tonePreset));
    g.lightbar = get("modules.lightbar", g.lightbar ? "1" : "0") == "1";

    for (auto& [k, v] : kv)
        if (k.rfind("surfaces.", 0) == 0) p.surfaces[k.substr(9)] = toLower(v);

    if (p.processes.empty() && p.id != "generic") {
        if (err) *err = "profile '" + p.id + "' has no process= entry";
        return false;
    }
    return true;
}

std::vector<Profile> loadProfiles(const std::string& dir) {
    std::vector<Profile> out;
    std::error_code ec;
    for (auto& e : std::filesystem::directory_iterator(dir, ec)) {
        if (e.path().extension() != ".ini") continue;
        std::ifstream in(e.path(), std::ios::binary);
        std::stringstream buf;
        buf << in.rdbuf();
        Profile p;
        if (parseProfile(buf.str(), p)) {
            p.sourceFile = e.path().string();
            out.push_back(std::move(p));
        }
    }
    std::sort(out.begin(), out.end(), [](const Profile& a, const Profile& b) { return a.id < b.id; });
    return out;
}

uint8_t parseFeatures(const std::string& list) {
    std::string l = toLower(list);
    if (l.find("all") != std::string::npos || l.find("full") != std::string::npos) return FeatAll;
    uint8_t m = 0;
    if (l.find("trigger") != std::string::npos) m |= FeatTriggers;
    if (l.find("haptic") != std::string::npos || l.find("vibration") != std::string::npos) m |= FeatHaptics;
    if (l.find("speaker") != std::string::npos) m |= FeatSpeaker;
    if (l.find("light") != std::string::npos) m |= FeatLightbar;
    return m;
}

std::string featureNames(uint8_t m) {
    std::string s;
    auto add = [&](const char* n) { if (!s.empty()) s += ", "; s += n; };
    if (m & FeatTriggers) add("adaptive triggers");
    if (m & FeatHaptics) add("haptics");
    if (m & FeatSpeaker) add("speaker");
    if (m & FeatLightbar) add("lightbar");
    return s.empty() ? "none" : s;
}

float triggerIntensityPreset(const std::string& n) {
    if (n == "off") return 0.0f;
    if (n == "weak") return 0.5f;
    if (n == "medium") return 0.75f;
    return 1.0f;  // strong
}

const std::vector<GenreTemplate>& genreTemplates() {
    // Defaults distilled from how native DualSense games tune each genre:
    // racers lean on triggers + road/engine texture, shooters on per-weapon
    // trigger resistance and recoil, action games on impacts and traversal,
    // horror on heartbeat/tension and restrained ambience.
    static const std::vector<GenreTemplate> t = [] {
        std::vector<GenreTemplate> v;
        auto mk = [](float veh, float wep, float steps, float env, float vit, float trig, float spk, float pass) {
            ModuleGains g;
            g.vehicle = veh; g.weapon = wep; g.footsteps = steps; g.environment = env; g.vitals = vit;
            g.triggers = trig; g.speaker = spk; g.passthrough = pass;
            return g;
        };
        v.push_back({"generic", "Balanced defaults for unknown games", mk(1, 1, .7f, .6f, 1, .75f, .4f, 0), "auto"});
        v.push_back({"driving", "Racing / driving: engine, road surface, gear shifts, pedal resistance",
                     mk(1.1f, .6f, .5f, .7f, .6f, 1, .3f, 0), "driving"});
        v.push_back({"shooter", "Shooters: per-weapon trigger weight, recoil, reloads, explosions",
                     mk(.8f, 1.1f, .7f, .6f, 1, 1, .5f, 0), "combat"});
        v.push_back({"action", "Action-adventure / open world: impacts, traversal, weather, mixed combat",
                     mk(1, 1, .9f, .8f, 1, .85f, .5f, 0), "auto"});
        v.push_back({"horror", "Survival horror: heartbeat, tense footsteps, heavy weapon feel, sparse ambience",
                     mk(.8f, 1.1f, 1, .5f, 1.3f, 1, .7f, 0), "combat"});
        v.push_back({"competitive", "Competitive multiplayer-style: functional cues only, light triggers",
                     mk(.7f, .7f, .5f, .3f, .8f, .5f, 0, 0), "combat"});
        v.push_back({"flight", "Flight / space: engine rumble, wind, turbulence, throttle detent",
                     mk(1, .8f, .3f, 1, .7f, .8f, .3f, 0), "driving"});
        v.push_back({"sports", "Sports: impacts and ball contact, light triggers",
                     mk(.7f, .3f, 1, .4f, .8f, .5f, .5f, 0), "auto"});
        v.push_back({"platformer", "Platformers: footsteps by surface, landings, playful speaker cues",
                     mk(.7f, .6f, 1.2f, .8f, .7f, .7f, .8f, 0), "auto"});
        v.back().gains.vibration = VibrationMode::Experiential;
        v[5].gains.vibration = VibrationMode::Functional;   // competitive
        return v;
    }();
    return t;
}

const GenreTemplate& genreTemplate(const std::string& id) {
    for (auto& t : genreTemplates()) if (id == t.id) return t;
    return genreTemplates().front();
}

Ownership Profile::ownership(bool usbAudio) const {
    Ownership o;
    switch (mode) {
        case IntegrationMode::Passive:
            break;
        case IntegrationMode::Replace:
            o.haptics = true; o.triggers = true; o.lightbar = gains.lightbar; o.playerLeds = gains.lightbar;
            o.speaker = usbAudio && gains.speaker > 0;
            break;
        case IntegrationMode::Augment: {
            // PS5 parity: supply the PS5 version's features that the PC version lacks.
            // Haptics are mixed by Windows into the shared audio endpoint, so they
            // coexist with any game audio; HID features the game drives are left alone.
            uint8_t need = uint8_t(ps5Features & ~pcNative);
            if (takeoverTriggers) need |= uint8_t(ps5Features & FeatTriggers);
            o.haptics = (need & FeatHaptics) && usbAudio;   // over BT the game owns rumble
            o.triggers = need & FeatTriggers;
            o.lightbar = (need & FeatLightbar) && gains.lightbar;
            o.playerLeds = o.lightbar;
            o.speaker = (need & FeatSpeaker) && usbAudio && gains.speaker > 0;
            break;
        }
    }
    return o;
}

} // namespace sf
