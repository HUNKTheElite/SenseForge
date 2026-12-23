#include "audio_haptics.h"
#include <algorithm>
#include <cmath>

namespace sf {

namespace {
constexpr float kBands[5] = {40, 80, 160, 300, 480};
inline float softclip(float x) {
    if (x > 1.5f) return 1.0f;
    if (x < -1.5f) return -1.0f;
    return x - (4.0f / 27.0f) * x * x * x;
}
AudioHapticsSettings mk(std::array<float, 5> eq, float att, float rel, float gate, float gamma, float punch, float texture,
                        float voice) {
    AudioHapticsSettings s;
    s.eq = eq; s.attackMs = att; s.releaseMs = rel; s.gate = gate; s.gamma = gamma;
    s.punch = punch; s.texture = texture; s.voiceGuard = voice;
    return s;
}
} // namespace

const std::vector<TonePreset>& tonePresets() {
    static const std::vector<TonePreset> p = {
        {"balanced", "Balanced", mk({1, 1, 1, 0.8f, 0.6f}, 4, 70, 0.25f, 1.0f, 0.5f, 0.7f, 0.6f)},
        {"punchy", "Punchy (shooters)", mk({0.8f, 1.1f, 1.2f, 1, 0.7f}, 2, 45, 0.35f, 1.2f, 0.9f, 0.4f, 0.7f)},
        {"rumble", "Deep rumble (driving, explosions)", mk({1.3f, 1.2f, 0.8f, 0.5f, 0.3f}, 6, 120, 0.2f, 0.9f, 0.4f, 0.9f, 0.6f)},
        {"texture", "Fine texture (surfaces, rain)", mk({0.6f, 0.8f, 1, 1.2f, 1.2f}, 3, 50, 0.15f, 0.8f, 0.3f, 1.0f, 0.5f)},
        {"cinematic", "Cinematic (story games)", mk({1.1f, 1, 0.9f, 0.7f, 0.5f}, 8, 140, 0.3f, 1.1f, 0.6f, 0.6f, 0.9f)},
        {"music", "Music / rhythm", mk({1.2f, 1.1f, 0.9f, 0.6f, 0.4f}, 3, 90, 0.2f, 1.0f, 0.8f, 0.5f, 0.3f)},
        {"accessibility", "Feel the sound (accessibility)", mk({1, 1, 1, 1, 1}, 3, 80, 0.1f, 0.7f, 0.6f, 0.8f, 0.0f)},
    };
    return p;
}

const TonePreset* findTonePreset(const std::string& id) {
    for (auto& t : tonePresets()) if (id == t.id) return &t;
    return nullptr;
}

void AudioHapticsChain::BQ::bp(float sr, float hz, float q) {
    float w = 6.2831853f * hz / sr, al = std::sin(w) / (2 * q), a0 = 1 + al;
    b0 = al / a0; b1 = 0; b2 = -al / a0; a1 = -2 * std::cos(w) / a0; a2 = (1 - al) / a0;
}

AudioHapticsChain::AudioHapticsChain(int sr) : sr_(sr) {
    for (auto& c : ch_)
        for (int b = 0; b < 5; ++b) c.band[size_t(b)].bp(float(sr), kBands[b], 1.1f);
    voiceBp_.bp(float(sr), 1200, 0.5f);   // ~300..3400 Hz speech band
    lowBp_.bp(float(sr), 90, 0.7f);
    setSettings(s_);
}

void AudioHapticsChain::setSettings(const AudioHapticsSettings& s) {
    s_ = s;
    aAtt_ = 1.0f - std::exp(-1.0f / (std::max(0.5f, s.attackMs) * 0.001f * float(sr_)));
    aRel_ = 1.0f - std::exp(-1.0f / (std::max(5.0f, s.releaseMs) * 0.001f * float(sr_)));
}

void AudioHapticsChain::process(const float* in, int frames, int channels, std::vector<float>& outL, std::vector<float>& outR) {
    outL.resize(size_t(frames));
    outR.resize(size_t(frames));
    if (channels <= 0) return;
    const float aFast = 1.0f - std::exp(-1.0f / (0.004f * float(sr_)));
    const float aSlow = 1.0f - std::exp(-1.0f / (0.25f * float(sr_)));
    const float aVoice = 1.0f - std::exp(-1.0f / (0.03f * float(sr_)));
    const float aFloor = 1.0f - std::exp(-1.0f / (3.0f * float(sr_)));
    float peak = 0;
    for (int i = 0; i < frames; ++i) {
        float L = in[size_t(i) * size_t(channels)];
        float R = channels > 1 ? in[size_t(i) * size_t(channels) + 1] : L;
        float mono = 0.5f * (L + R);
        // Speech detector: mid-band energy compared with the low band.
        voiceEnv_ += (std::fabs(voiceBp_.run(mono)) - voiceEnv_) * aVoice;
        lowEnv_ += (std::fabs(lowBp_.run(mono)) - lowEnv_) * aVoice;
        float speech = voiceEnv_ > 1e-5f ? std::max(0.0f, std::min(1.0f, (voiceEnv_ / (lowEnv_ + 1e-5f) - 1.2f) / 2.0f)) : 0.0f;
        duck_ += (s_.voiceGuard * speech - duck_) * aVoice;

        float src[2] = {s_.stereo ? L : mono, s_.stereo ? R : mono};
        float out[2];
        for (int c = 0; c < 2; ++c) {
            Chan& ch = ch_[c];
            float x = 0;
            for (int b = 0; b < 5; ++b) x += ch.band[size_t(b)].run(src[c]) * s_.eq[size_t(b)];
            float a = std::fabs(x);
            ch.env += (a - ch.env) * (a > ch.env ? aAtt_ : aRel_);
            ch.fast += (a - ch.fast) * aFast;
            ch.slow += (a - ch.slow) * aSlow;
            // Adaptive background floor (shared): rises slowly, falls fast.
            if (c == 0) floor_ = ch.slow < floor_ ? ch.slow : floor_ + (ch.slow - floor_) * aFloor;
            float gateLevel = floor_ * (1.0f + 6.0f * s_.gate) + 1e-5f;
            float open = std::max(0.0f, ch.env - gateLevel) / (ch.env + 1e-6f);
            // Gamma on the normalised envelope, applied as a gain to the waveform.
            float envN = std::min(1.0f, ch.env * 4.0f);
            float shaped = std::pow(std::max(1e-6f, envN), s_.gamma) / std::max(1e-6f, envN);
            float transient = std::max(0.0f, ch.fast / (ch.slow + 1e-5f) - 1.3f);
            float punch = 1.0f + s_.punch * std::min(3.0f, transient);
            float body = s_.texture;
            out[c] = softclip(x * 3.0f * open * shaped * punch * body * s_.gain * (1.0f - duck_));
            peak = std::max(peak, std::fabs(out[c]));
        }
        outL[size_t(i)] = out[0];
        outR[size_t(i)] = out[1];
    }
    lvl_ = lvl_ * 0.9f + peak * 0.1f;
}

} // namespace sf
