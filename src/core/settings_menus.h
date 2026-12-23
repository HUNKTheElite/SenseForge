// SenseForge - DualSense settings menus modelled on PS5 games.
//
// Each SettingsMenu reproduces the *structure* of a PS5 title's controller /
// DualSense options (labels, option lists, ranges, defaults) and binds every
// option to a SenseForge engine setting. The user picks a menu style per game
// profile; the UI renders it and writes the values into ModuleGains.
// Only menu layouts are reproduced - no game assets or haptic data.
#pragma once
#include "profile.h"
#include <string>
#include <vector>

namespace sf {

enum class Binding {
    VibrationIntensity,   // 0..1 -> master haptic gain
    VibrationMode,        // Experiential / Functional / Off
    HapticStyle,          // HD haptics / classic rumble
    TriggerIntensity,     // 0..1 -> trigger gain
    TriggerResistance,    // on/off
    TriggerVibration,     // on/off
    AcceleratorEffect,    // R2 strength
    BrakeEffect,          // L2 strength
    VibrationEvents,      // all events vs collisions/impacts only
    SpeakerVolume,
    IndicatorBrightness,
    CombatCues,
    DialogueHaptics,
};

struct MenuOption {
    std::string label;
    enum Kind { Slider, Choice, Toggle } kind;
    Binding binding;
    float minV = 0, maxV = 1, step = 1;      // slider range in the game's own units
    std::vector<std::string> choices;          // Choice labels
    std::vector<float> choiceValues;           // value written for each choice
    float defaultValue = 0;                    // slider value / choice index / toggle 0-1
    std::string help;
};

struct SettingsMenu {
    std::string id;          // e.g. "spiderman2"
    std::string title;       // game the layout comes from
    std::string location;    // where the options live in that game's menus
    std::vector<MenuOption> options;
};

const std::vector<SettingsMenu>& settingsMenus();
const SettingsMenu* findSettingsMenu(const std::string& id);
// Writes one option value (in the option's own units / choice index) into gains.
void applyMenuValue(const MenuOption& o, float value, ModuleGains& g);
// Applies every option's default.
void applyMenuDefaults(const SettingsMenu& m, ModuleGains& g);

} // namespace sf
