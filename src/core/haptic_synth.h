// SenseForge - procedural HD haptic synthesiser.
//
// Generates the two voice-coil actuator channels (L/R) at audio rate, plus a
// mono stream for the controller speaker. All waveforms are synthesised from
// parameters at run time - no recorded or proprietary haptic data is used.
#pragma once
#include <cstdint>
#include <atomic>
#include <mutex>
#include <vector>
#include <array>

namespace sf {

// One decaying haptic "hit". Layers are combined for complex sensations.
struct Transient {
    float f0 = 80, f1 = 60;      // sine sweep start/end (Hz)
    float attack = 0.002f;       // s
    float decay = 0.08f;         // s (time constant of exponential decay)
    float length = 0;            // s hard stop (0 = 6*decay)
    float amp = 0.5f;            // 0..1
    float pan = 0;               // -1 left actuator .. +1 right actuator
    float noise = 0;             // 0..1 mix of band-passed noise
    float noiseHz = 200, noiseQ = 1.0f;
    float partialRatio = 0, partialAmp = 0;   // inharmonic partial (metal ring, wood knock)
    int grains = 0;              // >0: repeat as granular crunch (gravel, snow)
    float grainSpread = 0.05f;   // s window the grains are scattered over
};

struct SpeakerCue {
    enum Kind : uint8_t { Click, Clunk, Chirp, Thump, Blip, Splash, Ratchet } kind = Click;
    float amp = 0.6f;
};

// Continuous layers, updated by the feedback engine every tick.
struct ContinuousParams {
    float engineHz = 0, engineAmp = 0, engineRough = 0, limiter = 0;
    float roadAmp = 0, roadHz = 90, roadGrain = 0;
    float slipAmp = 0;
    float rainDensity = 0;   // ticks per second
    float windAmp = 0;
    float swimSwell = 0;
    float underwater = 0;
    float rotorHz = 0, rotorAmp = 0;   // helicopters / propellers
    float passthroughGain = 0;
    float master = 1;
};

class HapticSynth {
public:
    explicit HapticSynth(int sampleRate = 48000);

    int sampleRate() const { return sr_; }
    void setContinuous(const ContinuousParams& p);
    void play(const Transient& t, float delaySec = 0);
    void playLayers(const std::vector<Transient>& layers, float delaySec = 0);
    void playSpeaker(const SpeakerCue& c, float delaySec = 0);
    void pushPassthrough(const float* left, const float* right, int n);   // stereo audio-to-haptics feed
    void stopAll();

    // Render actuator channels. Thread-safe against the setters.
    void render(float* outL, float* outR, int frames);
    // Render speaker cue mono stream (call right after render for the same frames).
    void renderSpeaker(float* out, int frames);

    int activeVoices() const;
    // Output peaks since the last call (for the UI meters).
    void takePeaks(float& l, float& r, float& spk) { l = pkL_.exchange(0); r = pkR_.exchange(0); spk = pkS_.exchange(0); }

private:
    struct Biquad {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void bandpass(float sr, float hz, float q);
        void lowpass(float sr, float hz, float q);
        float step(float x) {
            float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
    struct Voice {
        bool on = false;
        Transient t;
        double start = 0;  // sample index
        double phase = 0, phase2 = 0;
        Biquad bp;
        int grainIdx = 0;
        std::array<float, 24> grainTimes{};
    };
    struct SpkVoice {
        bool on = false;
        SpeakerCue c;
        double start = 0;
        double phase = 0;
    };

    float noise();
    float voiceSample(Voice& v, double n);
    void startVoice(const Transient& t, double startSample);

    int sr_;
    std::atomic<float> pkL_{0}, pkR_{0}, pkS_{0};
    mutable std::mutex mu_;
    ContinuousParams target_{}, cur_{};
    std::vector<Voice> voices_;
    std::vector<SpkVoice> spk_;
    std::vector<float> pass_;     // ring buffer
    size_t passR_ = 0, passW_ = 0;
    double clock_ = 0;            // samples rendered so far
    double spkClock_ = 0;
    uint32_t rng_ = 0x9E3779B9u;
    // continuous layer state
    double engPhase_ = 0, rotorPhase_ = 0, lfo_ = 0;
    float engCycleAmp_ = 1;
    Biquad roadBp_, slipBp_, windBp_, swimBp_, waterLp_;
    float lastRoadHz_ = -1;
    float grainEnv_ = 0, grainPhase_ = 0;
    float rainEnvL_ = 0, rainEnvR_ = 0, rainPh_ = 0;
};

} // namespace sf
