// SenseForge - the user's global preferences (settings.ini). Portable.
#pragma once
#include "profile.h"
#include <map>
#include <string>

namespace sf {

struct UserSettings {
    ModuleGains gains;                 // module sliders (multipliers)
    std::string menuId = "ps5system";  // selected PS5-style settings layout
    std::map<std::string, float> menuValues;   // "menu.label" -> value
    bool enhanceUnknown = true;        // audio recognition for games without a profile
    bool triggers = true;
    bool lightbar = true;
    bool speakerMute = false;
    std::string tone = "auto";          // audio-to-haptics tone preset ("auto" = by genre)
    float voiceGuard = -1, gate = -1;   // -1 = use the preset's value
    bool stereoHaptics = true;
    int audioMode = 0;                  // 0 hybrid, 1 audio only, 2 recognised events only
    int idleLight = 0;                  // 0 leave alone, 1 static, 2 breathing, 3 rainbow, 4 battery
    bool autoPause = true;              // pause feedback while the game is not focused
    bool closeToTray = true;
    bool checkUpdates = true;           // ask GitHub once a day whether there is a newer release
    float btRumble = 1.0f;              // Bluetooth rumble-emulation strength

    // User gains multiply the profile's, so 1 = "as the profile says". Button clicks are opt-in.
    UserSettings() { gains.speakerVolume = 0.7f; gains.passthrough = 1.0f; gains.inputHaptics = 0.0f; }
    ModuleGains effective() const;     // module sliders combined with menu values
    void load(const std::string& path);
    void reset();                       // back to factory defaults
    void save(const std::string& path) const;
};

} // namespace sf
