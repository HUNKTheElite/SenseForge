// SenseForge - audio-to-haptics processing chain.
//
// Turns game audio into actuator signal without the "buzzy low-pass" feel:
//   5-band haptic EQ (40..480 Hz) -> envelope follower (attack/release)
//   -> background gate (adaptive noise floor) -> gamma shaping
//   -> transient "punch" emphasis vs continuous "texture" -> Voice Guard
//   (ducks speech-dominated moments) -> soft clip. Stereo keeps left/right
//   sound on the matching actuator.
// Ideas drawn from audio-to-haptic tools (HaptiChi, Meta Haptics Studio,
// Interhaptics, Rumble Studio); implementation is original.
#pragma once
#include <array>
#include <string>
#include <vector>

namespace sf {

struct AudioHapticsSettings {
    float gain = 1.0f;
    std::array<float, 5> eq{1, 1, 1, 1, 1};   // 40, 80, 160, 300, 480 Hz bands
    float attackMs = 4, releaseMs = 70;
    float gate = 0.25f;        // 0..1 background gate (relative to the adaptive noise floor)
    float gamma = 1.0f;        // <1 lifts quiet detail, >1 keeps only strong moments
    float punch = 0.5f;        // transient emphasis 0..1
    float texture = 0.7f;      // continuous body 0..1
    float voiceGuard = 0.6f;   // 0..1 duck haptics when speech dominates
    bool stereo = true;
    enum Mode { Hybrid, AudioOnly, EventsOnly } mode = Hybrid;   // audio feed + recognised events
};

struct TonePreset { const char* id; const char* label; AudioHapticsSettings s; };
const std::vector<TonePreset>& tonePresets();
const TonePreset* findTonePreset(const std::string& id);

class AudioHapticsChain {
public:
    explicit AudioHapticsChain(int sampleRate = 48000);
    void setSettings(const AudioHapticsSettings& s);
    const AudioHapticsSettings& settings() const { return s_; }
    // Processes interleaved input (1..8 channels) into stereo actuator samples.
    void process(const float* in, int frames, int channels, std::vector<float>& outL, std::vector<float>& outR);
    float voiceDuck() const { return duck_; }
    float level() const { return lvl_; }
private:
    struct BQ {
        float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void bp(float sr, float hz, float q);
        float run(float x) { float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    };
    struct Chan {
        std::array<BQ, 5> band;
        float env = 0, fast = 0, slow = 0;
    };
    int sr_;
    AudioHapticsSettings s_;
    Chan ch_[2];
    BQ voiceBp_, lowBp_;
    float voiceEnv_ = 0, lowEnv_ = 0, floor_ = 1e-4f, duck_ = 0, lvl_ = 0;
    float aAtt_ = 0, aRel_ = 0;
};

} // namespace sf
