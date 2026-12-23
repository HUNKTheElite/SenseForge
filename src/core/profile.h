// SenseForge - game profiles (plain INI files in the profiles folder).
#pragma once
#include <string>
#include <vector>
#include <map>
#include <cstdint>

namespace sf {

enum class NativeSupport { None, Triggers, Full, Unknown };

// DualSense feature set, used to describe what a game's PS5 version offers and
// what its PC version already does natively. In "parity" mode SenseForge adds
// exactly the PS5 features the PC version is missing.
enum Feature : uint8_t { FeatTriggers = 1, FeatHaptics = 2, FeatSpeaker = 4, FeatLightbar = 8, FeatAll = 15 };
uint8_t parseFeatures(const std::string& list);
std::string featureNames(uint8_t mask);
enum class IntegrationMode { Replace, Augment, Passive };   // Augment == "parity"

// Vibration mode, modelled on the "Experiential / Functional / Off" choice
// that first-party PS5 titles offer. Functional keeps only gameplay-relevant
// cues (damage, impacts, shots, reloads, warnings); Experiential adds ambience
// (road texture, engine, rain, footsteps...).
enum class VibrationMode { Experiential, Functional, Off };
// HD = full voice-coil synthesis; Classic = rumble-style (no textures/ambience).
enum class HapticStyle { HD, Classic };

struct ModuleGains {
    float master = 1.0f;
    float vehicle = 1.0f, weapon = 1.0f, footsteps = 0.8f, environment = 0.7f, vitals = 1.0f;
    float triggers = 1.0f;     // trigger effect intensity (Off 0 / Weak .5 / Medium .75 / Strong 1)
    float leftTrigger = 1.0f, rightTrigger = 1.0f;   // per-trigger (brake / accelerator) strength
    bool triggerResistance = true;   // resistance-type effects (feedback, weapon, bow)
    bool triggerVibration = true;    // vibrating trigger effects
    float speaker = 0.5f;      // speaker cue level (0 disables cues)
    float speakerVolume = 1.0f; // controller speaker volume 0..1 (hardware volume + level)
    float passthrough = 0.0f;  // audio-to-haptics gain
    float inputHaptics = 1.0f; // haptic clicks for your own button presses / trigger travel
    bool lightbar = true;
    float lightbarBrightness = 1.0f;
    VibrationMode vibration = VibrationMode::Experiential;
    HapticStyle style = HapticStyle::HD;
    bool combatCues = false;       // accessibility: extra pulses for threats/hits (TLOU-style)
    bool dialogueHaptics = false;  // accessibility: speech envelope felt through haptics
};

// Genre templates give games without native haptics sensible defaults.
struct GenreTemplate {
    const char* id;
    const char* description;
    ModuleGains gains;
    const char* audioBias;   // which recognised context the audio classifier favours
};
const std::vector<GenreTemplate>& genreTemplates();
const GenreTemplate& genreTemplate(const std::string& id);
float triggerIntensityPreset(const std::string& name);   // off/weak/medium/strong -> gain

struct Ownership {
    bool haptics = false, triggers = false, lightbar = false, playerLeds = false, speaker = false;
};

struct Profile {
    std::string id = "generic";
    std::string name = "Generic (audio recognition)";
    std::vector<std::string> processes;   // lower-case exe names
    std::string adapter = "audio";        // outgauge | forza | audio | none
    int port = 0;
    std::string genre = "generic";        // generic | driving | shooter | action
    NativeSupport native = NativeSupport::None;
    uint8_t ps5Features = FeatAll;        // what the PS5 version of this game does
    uint8_t pcNative = 0;                 // what the PC version already does itself
    IntegrationMode mode = IntegrationMode::Replace;
    bool takeoverTriggers = false;
    std::string settingsMenu = "ps5system";
    std::string tonePreset;              // audio-to-haptics tone preset (empty = by genre) // PS5-game settings layout shown in the UI        // replace native triggers even in augment mode
    bool audioFallback = true;            // run audio recognition alongside telemetry gaps
    ModuleGains gains;
    std::map<std::string, std::string> surfaces;  // material hash/name -> surface name
    std::string sourceFile;

    // Which controller features SenseForge drives, given transport (USB/BT).
    Ownership ownership(bool usbAudioAvailable) const;
};

bool parseProfile(const std::string& text, Profile& out, std::string* err = nullptr);
std::vector<Profile> loadProfiles(const std::string& dir);
std::string toLower(std::string s);

// Simple key=value settings file used for the user's global preferences.
std::map<std::string, std::string> parseIni(const std::string& text);

} // namespace sf
