#include "user_settings.h"
#include "settings_menus.h"
#include <algorithm>
#include <fstream>
#include <sstream>

namespace sf {

// ------------------------------------------------------------ settings
ModuleGains UserSettings::effective() const {
    ModuleGains g = gains;
    if (const SettingsMenu* m = findSettingsMenu(menuId)) {
        ModuleGains menu;
        menu.speakerVolume = 1.0f;   // options a layout lacks leave the app value untouched
        menu.speaker = 1.0f;
        for (auto& o : m->options) {
            auto it = menuValues.find(toLower(m->id + "." + o.label));
            applyMenuValue(o, it == menuValues.end() ? o.defaultValue : it->second, menu);
        }
        g.master *= menu.master;
        g.triggers *= menu.triggers;
        g.leftTrigger *= menu.leftTrigger;
        g.rightTrigger *= menu.rightTrigger;
        g.triggerResistance = g.triggerResistance && menu.triggerResistance;
        g.triggerVibration = g.triggerVibration && menu.triggerVibration;
        g.vibration = menu.vibration;
        g.style = menu.style;
        g.speaker *= menu.speaker;
        g.speakerVolume *= menu.speakerVolume;
        g.lightbarBrightness *= menu.lightbarBrightness;
        g.combatCues = menu.combatCues;
        g.dialogueHaptics = menu.dialogueHaptics;
    }
    if (!triggers) g.triggers = 0;
    if (speakerMute) g.speakerVolume = 0;
    return g;
}

void UserSettings::reset() { *this = UserSettings(); }

void UserSettings::load(const std::string& path) {
    std::ifstream in(path);
    if (!in) return;
    std::stringstream ss;
    ss << in.rdbuf();
    for (auto& [k, v] : parseIni(ss.str())) {
        float f = 0;
        try { f = std::stof(v); } catch (...) {}
        if (k == "menu") menuId = v;
        else if (k == "enhance_unknown") enhanceUnknown = f > 0.5f;
        else if (k == "triggers") triggers = f > 0.5f;
        else if (k == "lightbar") lightbar = f > 0.5f;
        else if (k == "close_to_tray") closeToTray = f > 0.5f;
        else if (k == "check_updates") checkUpdates = f > 0.5f;
        else if (k == "gain.master") gains.master = f;
        else if (k == "gain.vehicle") gains.vehicle = f;
        else if (k == "gain.weapon") gains.weapon = f;
        else if (k == "gain.footsteps") gains.footsteps = f;
        else if (k == "gain.environment") gains.environment = f;
        else if (k == "gain.vitals") gains.vitals = f;
        else if (k == "gain.speaker") gains.speaker = f;
        else if (k == "gain.audio_haptics") gains.passthrough = f;
        else if (k == "speaker_volume") gains.speakerVolume = f;
        else if (k == "tone") tone = v;
        else if (k == "voice_guard") voiceGuard = f;
        else if (k == "gate") gate = f;
        else if (k == "stereo_haptics") stereoHaptics = f > 0.5f;
        else if (k == "audio_mode") audioMode = int(f);
        else if (k == "idle_light") idleLight = int(f);
        else if (k == "auto_pause") autoPause = f > 0.5f;
        else if (k == "bt_rumble") btRumble = f;
        else if (k == "gain.input") gains.inputHaptics = f;
        else if (k == "speaker_mute") speakerMute = f > 0.5f;
        else if (k.rfind("menuvalue.", 0) == 0) menuValues[k.substr(10)] = f;
    }
}

void UserSettings::save(const std::string& path) const {
    std::ofstream o(path);
    o << "; SenseForge user settings\nmenu=" << menuId << "\nenhance_unknown=" << enhanceUnknown << "\ntriggers=" << triggers
      << "\nlightbar=" << lightbar << "\nclose_to_tray=" << closeToTray << "\ncheck_updates=" << checkUpdates << "\ngain.master=" << gains.master << "\ngain.vehicle=" << gains.vehicle << "\ngain.weapon=" << gains.weapon
      << "\ngain.footsteps=" << gains.footsteps << "\ngain.environment=" << gains.environment << "\ngain.vitals=" << gains.vitals
      << "\ngain.speaker=" << gains.speaker << "\ngain.audio_haptics=" << gains.passthrough
      << "\nspeaker_volume=" << gains.speakerVolume << "\nspeaker_mute=" << speakerMute << "\ntone=" << tone
      << "\nvoice_guard=" << voiceGuard << "\ngate=" << gate << "\nstereo_haptics=" << stereoHaptics << "\naudio_mode=" << audioMode
      << "\nidle_light=" << idleLight << "\nauto_pause=" << autoPause << "\nbt_rumble=" << btRumble
      << "\ngain.input=" << gains.inputHaptics << "\n";
    for (auto& [k, v] : menuValues) {
        std::string key = k;
        std::replace(key.begin(), key.end(), '=', ' ');
        o << "menuvalue." << toLower(key) << "=" << v << "\n";
    }
}

} // namespace sf
