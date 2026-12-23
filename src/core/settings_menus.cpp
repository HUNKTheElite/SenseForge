#include "settings_menus.h"
#include <algorithm>

namespace sf {

namespace {
MenuOption slider(std::string label, Binding b, float lo, float hi, float step, float def, std::string help) {
    MenuOption o{std::move(label), MenuOption::Slider, b};
    o.minV = lo; o.maxV = hi; o.step = step; o.defaultValue = def; o.help = std::move(help);
    return o;
}
MenuOption choice(std::string label, Binding b, std::vector<std::string> c, std::vector<float> v, int def, std::string help) {
    MenuOption o{std::move(label), MenuOption::Choice, b};
    o.choices = std::move(c); o.choiceValues = std::move(v); o.defaultValue = float(def); o.help = std::move(help);
    return o;
}
MenuOption toggle(std::string label, Binding b, bool def, std::string help) {
    MenuOption o{std::move(label), MenuOption::Toggle, b};
    o.defaultValue = def ? 1.0f : 0.0f; o.help = std::move(help);
    return o;
}
const std::vector<std::string> OWMS = {"Off", "Weak", "Medium", "Strong"};
const std::vector<float> OWMS_V = {0.0f, 0.5f, 0.75f, 1.0f};
} // namespace

const std::vector<SettingsMenu>& settingsMenus() {
    static const std::vector<SettingsMenu> menus = [] {
        std::vector<SettingsMenu> m;

        m.push_back({"ps5system", "PS5 system (Settings > Accessories > Controllers)", "Console-wide defaults",
            {choice("Vibration Intensity", Binding::VibrationIntensity, OWMS, OWMS_V, 3, "Overall DualSense vibration strength."),
             choice("Trigger Effect Intensity", Binding::TriggerIntensity, OWMS, OWMS_V, 3, "Strength of adaptive trigger effects."),
             slider("Volume (Speaker for Controller)", Binding::SpeakerVolume, 0, 10, 1, 10, "Works together with the app's own volume."),
             choice("Brightness of Controller Indicators", Binding::IndicatorBrightness, {"Dim", "Medium", "Bright"},
                    {0.35f, 0.65f, 1.0f}, 2, "Lightbar and player LED brightness.")}});

        m.push_back({"spiderman2", "Marvel's Spider-Man 2", "Settings > Controls",
            {choice("Vibration Setting", Binding::VibrationMode, {"Experiential", "Functional", "Off"}, {0, 1, 2}, 0,
                    "Experiential: all vibration. Functional: gameplay and accessibility cues only. Off: none."),
             slider("Vibration Intensity", Binding::VibrationIntensity, 1, 10, 1, 10, "Applies to Experiential and Functional.")}});

        m.push_back({"milesmorales", "Marvel's Spider-Man: Miles Morales", "Settings > Accessibility",
            {toggle("Haptic Feedback", Binding::HapticStyle, true,
                    "On: DualSense HD haptics. Off: classic rumble-style vibration.")}});

        m.push_back({"gt7", "Gran Turismo 7", "Options > Controllers > Vibration Function",
            {slider("Vibration Strength", Binding::VibrationIntensity, 0, 100, 5, 100, "Overall vibration strength."),
             choice("Vibration Effect (Accelerator)", Binding::AcceleratorEffect, {"Off", "Weak", "Strong"}, {0, 0.55f, 1.0f}, 2,
                    "Accelerator trigger resistance / vibration."),
             choice("Vibration Effect (Brake)", Binding::BrakeEffect, {"Off", "Weak", "Strong"}, {0, 0.55f, 1.0f}, 2,
                    "Brake trigger resistance / ABS vibration."),
             choice("Vibration Events", Binding::VibrationEvents, {"Off", "Collisions Only", "Collisions and Impacts"}, {2, 1, 0}, 2,
                    "Which events produce vibration.")}});

        m.push_back({"f1", "EA SPORTS F1 series", "Settings > Controls > Generic / Vibration & Force Feedback",
            {choice("Adaptive Triggers", Binding::TriggerIntensity, OWMS, OWMS_V, 2,
                    "Trigger resistance based on the forces acting on the tyres."),
             toggle("Trigger Vibration", Binding::TriggerVibration, true, "Vibrating trigger effects (lock-up, wheelspin)."),
             slider("Vibration Strength", Binding::VibrationIntensity, 0, 100, 10, 100, "Body vibration and force feedback."),
             toggle("Environmental Effects", Binding::VibrationEvents, true, "Kerbs, surface and ambience. Off = mechanics only.")}});

        m.push_back({"gta6", "Grand Theft Auto VI (PS5)", "Settings > Controller",
            {toggle("Adaptive Triggers Resistance", Binding::TriggerResistance, true, "Resistance-type trigger effects."),
             toggle("Adaptive Triggers Vibration", Binding::TriggerVibration, true, "Vibrating trigger effects."),
             toggle("Vibration", Binding::VibrationMode, true, "Controller vibration on/off.")}});

        m.push_back({"gta5ps5", "Grand Theft Auto V (PS5)", "Settings > Controls",
            {choice("Haptic Feedback", Binding::VibrationIntensity, {"Off", "Low", "Medium", "High"}, {0.0f, 0.4f, 0.7f, 1.0f}, 3,
                    "DualSense haptic feedback strength."),
             toggle("Adaptive Triggers", Binding::TriggerResistance, true, "Weapon and vehicle trigger effects.")}});

        m.push_back({"cyberpunk", "Cyberpunk 2077 (PS5)", "Settings > Controls / Accessibility",
            {slider("Controller Vibration", Binding::VibrationIntensity, 0, 100, 10, 100, "Overall haptic strength (range assumed 0-100)."),
             toggle("Haptic Feedback", Binding::VibrationMode, true, "DualSense haptics on/off."),
             toggle("Adaptive Triggers", Binding::TriggerResistance, true, "Weapon, vehicle and braindance trigger effects.")}});

        m.push_back({"cod", "Call of Duty (PS5)", "Settings > Controller > Inputs > Trigger Effect",
            {choice("Trigger Effect", Binding::TriggerIntensity, {"Off", "Light", "Full Haptics"}, {0.0f, 0.5f, 1.0f}, 2,
                    "Full Haptics: deadzone, resistance and vibration on every weapon."),
             toggle("Controller Vibration", Binding::VibrationMode, true, "Body vibration on/off.")}});

        m.push_back({"gowr", "God of War Ragnarok", "Settings > Accessibility / Controls",
            {slider("Controller Vibration", Binding::VibrationIntensity, 0, 10, 1, 10, "0 disables vibration.")}});

        m.push_back({"tlou", "The Last of Us Part I / Part II", "Settings > Accessibility",
            {toggle("Combat Vibration Cues", Binding::CombatCues, false, "Extra pulses when an enemy hits, aims or is close."),
             toggle("Dialogue Haptics", Binding::DialogueHaptics, false, "Feel spoken dialogue delivery through haptics."),
             slider("Vibration Intensity", Binding::VibrationIntensity, 0, 10, 1, 10, "Overall vibration strength.")}});

        m.push_back({"re4", "Resident Evil 4 (remake)", "Options > Controls",
            {toggle("Controller Vibration", Binding::VibrationMode, true, "Haptic feedback on/off."),
             toggle("Adaptive Triggers", Binding::TriggerResistance, true, "Weapon trigger resistance.")}});

        return m;
    }();
    return menus;
}

const SettingsMenu* findSettingsMenu(const std::string& id) {
    for (auto& m : settingsMenus()) if (m.id == id) return &m;
    return nullptr;
}

void applyMenuValue(const MenuOption& o, float value, ModuleGains& g) {
    // Normalise to a 0..1 or index form depending on kind.
    float v = value;
    if (o.kind == MenuOption::Slider) v = o.maxV > o.minV ? (value - o.minV) / (o.maxV - o.minV) : 0;
    if (o.kind == MenuOption::Slider && o.minV > 0) v = value / o.maxV;   // e.g. 1..10 -> 0.1..1
    if (o.kind == MenuOption::Choice) {
        size_t i = size_t(std::max(0.0f, std::min(float(o.choiceValues.size() - 1), value)));
        v = o.choiceValues.empty() ? 0 : o.choiceValues[i];
    }
    bool on = v > 0.5f;
    switch (o.binding) {
        case Binding::VibrationIntensity: g.master = std::max(0.0f, std::min(1.0f, v)); break;
        case Binding::VibrationMode:
            if (o.kind == MenuOption::Toggle) g.vibration = on ? VibrationMode::Experiential : VibrationMode::Off;
            else g.vibration = v < 0.5f ? VibrationMode::Experiential : v < 1.5f ? VibrationMode::Functional : VibrationMode::Off;
            break;
        case Binding::HapticStyle: g.style = on ? HapticStyle::HD : HapticStyle::Classic; break;
        case Binding::TriggerIntensity: g.triggers = v; break;
        case Binding::TriggerResistance: g.triggerResistance = on; break;
        case Binding::TriggerVibration: g.triggerVibration = on; break;
        case Binding::AcceleratorEffect: g.rightTrigger = v; break;
        case Binding::BrakeEffect: g.leftTrigger = v; break;
        case Binding::VibrationEvents:
            if (o.kind == MenuOption::Toggle) g.vibration = on ? VibrationMode::Experiential : VibrationMode::Functional;
            else g.vibration = v < 0.5f ? VibrationMode::Experiential : v < 1.5f ? VibrationMode::Functional : VibrationMode::Off;
            break;
        case Binding::SpeakerVolume: g.speakerVolume = std::max(0.0f, std::min(1.0f, v)); break;
        case Binding::IndicatorBrightness: g.lightbarBrightness = v; break;
        case Binding::CombatCues: g.combatCues = on; break;
        case Binding::DialogueHaptics: g.dialogueHaptics = on; break;
    }
}

void applyMenuDefaults(const SettingsMenu& m, ModuleGains& g) {
    for (auto& o : m.options) applyMenuValue(o, o.defaultValue, g);
}

} // namespace sf
