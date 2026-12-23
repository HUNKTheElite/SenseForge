#include "haptic_synth.h"
#include <cmath>
#include <algorithm>

namespace sf {

namespace {
constexpr double TWO_PI = 6.283185307179586;
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float softclip(float x) {
    // Smooth limiter keeping actuators out of hard clipping.
    if (x > 1.5f) return 1.0f;
    if (x < -1.5f) return -1.0f;
    return x - (4.0f / 27.0f) * x * x * x;
}
} // namespace

void HapticSynth::Biquad::bandpass(float sr, float hz, float q) {
    hz = std::max(5.0f, std::min(hz, sr * 0.45f));
    float w = float(TWO_PI) * hz / sr, alpha = std::sin(w) / (2 * q), a0 = 1 + alpha;
    b0 = alpha / a0; b1 = 0; b2 = -alpha / a0;
    a1 = -2 * std::cos(w) / a0; a2 = (1 - alpha) / a0;
}
void HapticSynth::Biquad::lowpass(float sr, float hz, float q) {
    hz = std::max(5.0f, std::min(hz, sr * 0.45f));
    float w = float(TWO_PI) * hz / sr, alpha = std::sin(w) / (2 * q), c = std::cos(w), a0 = 1 + alpha;
    b0 = (1 - c) / 2 / a0; b1 = (1 - c) / a0; b2 = (1 - c) / 2 / a0;
    a1 = -2 * c / a0; a2 = (1 - alpha) / a0;
}

HapticSynth::HapticSynth(int sampleRate) : sr_(sampleRate) {
    voices_.resize(64);
    spk_.resize(12);
    pass_.assign(size_t(sampleRate), 0.0f);   // 0.5 s stereo
    slipBp_.bandpass(float(sr_), 42, 2.5f);
    windBp_.bandpass(float(sr_), 30, 1.5f);
    swimBp_.bandpass(float(sr_), 38, 1.2f);
    waterLp_.lowpass(float(sr_), 60, 0.7f);
}

float HapticSynth::noise() {
    rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
    return float(int32_t(rng_)) * (1.0f / 2147483648.0f);
}

void HapticSynth::setContinuous(const ContinuousParams& p) {
    std::lock_guard<std::mutex> l(mu_);
    target_ = p;
}

void HapticSynth::startVoice(const Transient& t, double startSample) {
    Voice* slot = nullptr;
    for (auto& v : voices_) if (!v.on) { slot = &v; break; }
    if (!slot) {
        // Steal the oldest voice.
        slot = &voices_[0];
        for (auto& v : voices_) if (v.start < slot->start) slot = &v;
    }
    Voice& v = *slot;
    v = Voice{};
    v.on = true;
    v.t = t;
    if (v.t.length <= 0) v.t.length = std::max(0.01f, v.t.decay * 6 + v.t.attack);
    if (v.t.grains > 0) {
        int g = std::min<int>(v.t.grains, int(v.grainTimes.size()));
        v.t.grains = g;
        for (int i = 0; i < g; ++i) v.grainTimes[i] = (noise() * 0.5f + 0.5f) * v.t.grainSpread;
        std::sort(v.grainTimes.begin(), v.grainTimes.begin() + g);
        v.t.length += v.t.grainSpread;
    }
    v.start = startSample;
    v.bp.bandpass(float(sr_), t.noiseHz, std::max(0.3f, t.noiseQ));
}

void HapticSynth::play(const Transient& t, float delaySec) {
    std::lock_guard<std::mutex> l(mu_);
    startVoice(t, clock_ + std::max(0.0f, delaySec) * sr_);
}

void HapticSynth::playLayers(const std::vector<Transient>& layers, float delaySec) {
    std::lock_guard<std::mutex> l(mu_);
    for (auto& t : layers) startVoice(t, clock_ + std::max(0.0f, delaySec) * sr_);
}

void HapticSynth::playSpeaker(const SpeakerCue& c, float delaySec) {
    std::lock_guard<std::mutex> l(mu_);
    SpkVoice* slot = nullptr;
    for (auto& v : spk_) if (!v.on) { slot = &v; break; }
    if (!slot) slot = &spk_[0];
    *slot = SpkVoice{};
    slot->on = true;
    slot->c = c;
    slot->start = spkClock_ + std::max(0.0f, delaySec) * sr_;
}

void HapticSynth::pushPassthrough(const float* left, const float* right, int n) {
    std::lock_guard<std::mutex> l(mu_);
    for (int i = 0; i < n; ++i) {
        pass_[passW_] = left[i];
        pass_[passW_ + 1] = right[i];
        passW_ = (passW_ + 2) % pass_.size();
        if (passW_ == passR_) passR_ = (passR_ + 2) % pass_.size();  // overflow: drop oldest
    }
}

void HapticSynth::stopAll() {
    std::lock_guard<std::mutex> l(mu_);
    for (auto& v : voices_) v.on = false;
    for (auto& v : spk_) v.on = false;
    target_ = ContinuousParams{};
    target_.master = cur_.master;
}

int HapticSynth::activeVoices() const {
    std::lock_guard<std::mutex> l(mu_);
    int n = 0;
    for (auto& v : voices_) n += v.on;
    return n;
}

float HapticSynth::voiceSample(Voice& v, double n) {
    const Transient& t = v.t;
    double age = (n - v.start) / sr_;
    if (age < 0) return 0;
    if (age > t.length) { v.on = false; return 0; }

    float env = 0;
    if (t.grains > 0) {
        // Granular: sum of short envelopes at scattered times.
        for (int i = 0; i < t.grains; ++i) {
            double ga = age - v.grainTimes[i];
            if (ga < 0) break;
            if (ga < t.decay * 5) env += float(std::exp(-ga / t.decay)) * (0.6f + 0.4f * float((i * 7919) % 5) / 4.0f);
        }
        env = std::min(env, 1.5f);
    } else {
        float a = t.attack > 0 ? std::min(1.0f, float(age / t.attack)) : 1.0f;
        env = a * float(std::exp(-std::max(0.0, age - t.attack) / t.decay));
    }
    // Swept sine: exponential sweep f0 -> f1 over ~3 decay constants.
    float sweepT = std::min(1.0f, float(age / std::max(0.005f, t.decay * 3)));
    float f = t.f0 * std::pow(std::max(1.0f, t.f1) / std::max(1.0f, t.f0), sweepT);
    v.phase += TWO_PI * f / sr_;
    if (v.phase > TWO_PI) v.phase -= TWO_PI;
    float s = float(std::sin(v.phase)) * (1 - t.noise);
    if (t.partialRatio > 0) {
        v.phase2 += TWO_PI * f * t.partialRatio / sr_;
        if (v.phase2 > TWO_PI) v.phase2 -= TWO_PI;
        s += float(std::sin(v.phase2)) * t.partialAmp;
    }
    if (t.noise > 0) s += v.bp.step(noise()) * t.noise * 3.0f;
    return s * env * t.amp;
}

void HapticSynth::render(float* outL, float* outR, int frames) {
    std::lock_guard<std::mutex> l(mu_);
    float pl = 0, pr = 0;
    const float sr = float(sr_);
    const float smooth = 1.0f - std::exp(-1.0f / (0.03f * sr));  // 30 ms parameter glide
    for (int i = 0; i < frames; ++i) {
        // Parameter smoothing.
        cur_.engineHz = lerp(cur_.engineHz, target_.engineHz, smooth);
        cur_.engineAmp = lerp(cur_.engineAmp, target_.engineAmp, smooth);
        cur_.engineRough = lerp(cur_.engineRough, target_.engineRough, smooth);
        cur_.limiter = lerp(cur_.limiter, target_.limiter, smooth);
        cur_.roadAmp = lerp(cur_.roadAmp, target_.roadAmp, smooth);
        cur_.roadHz = lerp(cur_.roadHz, target_.roadHz, smooth);
        cur_.roadGrain = lerp(cur_.roadGrain, target_.roadGrain, smooth);
        cur_.slipAmp = lerp(cur_.slipAmp, target_.slipAmp, smooth);
        cur_.rainDensity = target_.rainDensity;
        cur_.windAmp = lerp(cur_.windAmp, target_.windAmp, smooth * 0.2f);
        cur_.swimSwell = lerp(cur_.swimSwell, target_.swimSwell, smooth * 0.3f);
        cur_.underwater = lerp(cur_.underwater, target_.underwater, smooth * 0.3f);
        cur_.rotorHz = lerp(cur_.rotorHz, target_.rotorHz, smooth);
        cur_.rotorAmp = lerp(cur_.rotorAmp, target_.rotorAmp, smooth);
        cur_.passthroughGain = lerp(cur_.passthroughGain, target_.passthroughGain, smooth);
        cur_.master = lerp(cur_.master, target_.master, smooth);

        float L = 0, R = 0;

        // --- Engine: firing-pulse train with combustion jitter and misfires.
        if (cur_.engineAmp > 1e-4f && cur_.engineHz > 1) {
            double prev = engPhase_;
            engPhase_ += TWO_PI * cur_.engineHz / sr;
            if (engPhase_ >= TWO_PI) {
                engPhase_ -= TWO_PI;
                (void)prev;
                float jitter = 0.85f + 0.15f * noise();
                bool misfire = cur_.engineRough > 0.05f && (noise() * 0.5f + 0.5f) < cur_.engineRough * 0.35f;
                engCycleAmp_ = misfire ? 0.15f : jitter;
            }
            float ph = float(engPhase_);
            float w = 0.62f * std::sin(ph) + 0.28f * std::sin(2 * ph + 0.4f) + 0.12f * std::sin(3 * ph + 1.1f);
            float lim = 1.0f;
            if (cur_.limiter > 0.01f) {
                lfo_ += 13.0 / sr;
                if (lfo_ > 1) lfo_ -= 1;
                lim = 1.0f - cur_.limiter * (lfo_ < 0.5 ? 0.0f : 0.85f);
            }
            float e = w * cur_.engineAmp * engCycleAmp_ * lim;
            L += e; R += e;
        }

        // --- Road texture: band-passed noise + granular stones.
        if (cur_.roadAmp > 1e-4f) {
            if (std::fabs(cur_.roadHz - lastRoadHz_) > 1.0f) {
                roadBp_.bandpass(sr, cur_.roadHz, 1.3f);
                lastRoadHz_ = cur_.roadHz;
            }
            float rn = roadBp_.step(noise()) * 2.5f * cur_.roadAmp;
            if (cur_.roadGrain > 0.01f && (noise() * 0.5f + 0.5f) < cur_.roadGrain * 90.0f / sr) grainEnv_ = 1.0f;
            grainEnv_ *= 0.9965f;
            grainPhase_ += float(TWO_PI) * 170.0f / sr;
            if (grainPhase_ > float(TWO_PI)) grainPhase_ -= float(TWO_PI);
            float gr = grainEnv_ * std::sin(grainPhase_) * cur_.roadAmp * 0.9f;
            L += rn + gr * 0.8f;
            R += rn * 0.9f + gr;
        }

        // --- Traction loss / wheelspin grind.
        if (cur_.slipAmp > 1e-4f) {
            float s = slipBp_.step(noise()) * 4.0f * cur_.slipAmp * (0.7f + 0.3f * noise());
            L += s; R += s;
        }

        // --- Helicopter rotor / propeller pulses.
        if (cur_.rotorAmp > 1e-4f && cur_.rotorHz > 1) {
            rotorPhase_ += TWO_PI * cur_.rotorHz / sr;
            if (rotorPhase_ > TWO_PI) rotorPhase_ -= TWO_PI;
            float p = float(std::pow(0.5 + 0.5 * std::sin(rotorPhase_), 6.0));
            float s = p * std::sin(float(rotorPhase_) * 3.0f) * cur_.rotorAmp;
            L += s; R += s;
        }

        // --- Rain: sparse droplet ticks, independently on each side.
        if (cur_.rainDensity > 0.1f) {
            float pr = cur_.rainDensity / sr;
            if ((noise() * 0.5f + 0.5f) < pr * 0.5f) rainEnvL_ = 0.6f + 0.4f * (noise() * 0.5f + 0.5f);
            if ((noise() * 0.5f + 0.5f) < pr * 0.5f) rainEnvR_ = 0.6f + 0.4f * (noise() * 0.5f + 0.5f);
            rainEnvL_ *= 0.985f;
            rainEnvR_ *= 0.985f;
            rainPh_ += float(TWO_PI) * 420.0f / sr;
            if (rainPh_ > float(TWO_PI)) rainPh_ -= float(TWO_PI);
            float s = std::sin(rainPh_) * 0.22f;
            L += rainEnvL_ * s;
            R += rainEnvR_ * s;
        }

        // --- Wind buffeting.
        if (cur_.windAmp > 1e-4f) {
            float s = windBp_.step(noise()) * 3.0f * cur_.windAmp;
            L += s; R += s * 0.8f;
        }

        // --- Swimming swell / underwater pressure.
        if (cur_.swimSwell > 1e-4f || cur_.underwater > 1e-4f) {
            double tsec = clock_ / sr_;
            float swell = float(0.5 + 0.5 * std::sin(TWO_PI * 0.45 * tsec));
            float s = swimBp_.step(noise()) * 3.0f * cur_.swimSwell * swell * swell;
            float u = waterLp_.step(noise()) * 2.0f * cur_.underwater +
                      float(std::sin(TWO_PI * 27.0 * tsec)) * 0.15f * cur_.underwater;
            L += s + u; R += s + u;
        }

        // --- Audio-to-haptics passthrough.
        if (cur_.passthroughGain > 1e-4f && passR_ != passW_) {
            L += pass_[passR_] * cur_.passthroughGain;
            R += pass_[passR_ + 1] * cur_.passthroughGain;
            passR_ = (passR_ + 2) % pass_.size();
        }

        // --- Transients.
        for (auto& v : voices_) {
            if (!v.on) continue;
            float s = voiceSample(v, clock_);
            float pan = v.t.pan;
            L += s * std::min(1.0f, 1.0f - pan);
            R += s * std::min(1.0f, 1.0f + pan);
        }

        outL[i] = softclip(L * cur_.master);
        outR[i] = softclip(R * cur_.master);
        pl = std::max(pl, std::fabs(outL[i]));
        pr = std::max(pr, std::fabs(outR[i]));
        clock_ += 1;
    }
    pkL_ = std::max(pkL_.load(), pl);
    pkR_ = std::max(pkR_.load(), pr);
}

void HapticSynth::renderSpeaker(float* out, int frames) {
    std::lock_guard<std::mutex> l(mu_);
    float ps = 0;
    const float sr = float(sr_);
    for (int i = 0; i < frames; ++i) {
        float s = 0;
        for (auto& v : spk_) {
            if (!v.on) continue;
            double age = (spkClock_ - v.start) / sr;
            if (age < 0) continue;
            float a = v.c.amp, x = 0;
            switch (v.c.kind) {
                case SpeakerCue::Click:
                    if (age > 0.012) { v.on = false; break; }
                    x = noise() * float(std::exp(-age / 0.002)) + float(std::sin(TWO_PI * 3200 * age)) * float(std::exp(-age / 0.003));
                    break;
                case SpeakerCue::Clunk:
                    if (age > 0.12) { v.on = false; break; }
                    x = float(std::sin(TWO_PI * 420 * age)) * float(std::exp(-age / 0.03)) + noise() * 0.4f * float(std::exp(-age / 0.008));
                    break;
                case SpeakerCue::Chirp: {
                    if (age > 0.09) { v.on = false; break; }
                    double f = 1100 + 9000 * age;
                    v.phase += TWO_PI * f / sr;
                    x = float(std::sin(v.phase)) * float(std::sin(3.14159 * age / 0.09));
                    break;
                }
                case SpeakerCue::Thump:
                    if (age > 0.15) { v.on = false; break; }
                    x = float(std::sin(TWO_PI * (180 - 400 * age) * age)) * float(std::exp(-age / 0.04));
                    break;
                case SpeakerCue::Blip:
                    if (age > 0.16) { v.on = false; break; }
                    x = (std::fmod(age, 0.08) < 0.05) ? (std::sin(TWO_PI * 1250 * age) > 0 ? 0.5f : -0.5f) : 0.0f;
                    break;
                case SpeakerCue::Splash:
                    if (age > 0.35) { v.on = false; break; }
                    x = noise() * float(std::exp(-age / 0.09)) * float(0.5 + 0.5 * std::sin(TWO_PI * 23 * age));
                    break;
                case SpeakerCue::Ratchet:
                    if (age > 0.18) { v.on = false; break; }
                    x = (std::fmod(age, 0.03) < 0.004 ? noise() : 0.0f) + float(std::sin(TWO_PI * 2600 * age)) * float(std::exp(-std::fmod(age, 0.03) / 0.002)) * 0.5f;
                    break;
            }
            s += x * a;
        }
        out[i] = softclip(s * cur_.master);
        ps = std::max(ps, std::fabs(out[i]));
        spkClock_ += 1;
    }
    pkS_ = std::max(pkS_.load(), ps);
}

} // namespace sf
