// Audio recognition fallback for games with no telemetry or mod API.
// Lightweight DSP (one-pole band splits, onset detection, autocorrelation
// pitch) - a few percent of one core at 48 kHz.
#include "adapters.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sf {

namespace {
float clamp01(float v) { return std::max(0.0f, std::min(1.0f, v)); }
constexpr int BLOCK_MS = 10;
} // namespace

void AudioAnalyzer::OnePole::set(float sr, float hz) { a = 1.0f - std::exp(-6.2831853f * hz / sr); }

AudioAnalyzer::AudioAnalyzer(int sr) : sr_(sr), chain_(sr) {
    low1_.set(float(sr), 150); low2_.set(float(sr), 150);
    midHp_.set(float(sr), 200); midLp_.set(float(sr), 2500);
    hi_.set(float(sr), 3000);
    voiceHp_.set(float(sr), 300); voiceLp_.set(float(sr), 3400);
    block_.assign(size_t(sr * BLOCK_MS / 1000), 0.0f);
    blockLow_.assign(size_t(sr / 10), 0.0f);
}

void AudioAnalyzer::setHapticSettings(const AudioHapticsSettings& s) {
    std::lock_guard<std::mutex> l(mu_);
    chain_.setSettings(s);
}

void AudioAnalyzer::process(const float* x, int frames, int ch) {
    std::lock_guard<std::mutex> l(mu_);
    if (ch <= 0) return;
    const float sr = float(sr_);
    chain_.process(x, frames, ch, chL_, chR_);
    for (int i = 0; i < frames; ++i) {
        float m = 0;
        for (int c = 0; c < std::min(ch, 2); ++c) m += x[i * ch + c];
        m *= ch >= 2 ? 0.5f : 1.0f;
        float lo = low2_.lp(low1_.lp(m));
        float mid = midLp_.lp(m - midHp_.lp(m));
        float hi = m - hi_.lp(m);
        lowE_ += lo * lo; midE_ += mid * mid; hiE_ += hi * hi;
        block_[blockFill_] = m;
        blockLow_[lowW_] = lo;
        if (++lowW_ >= blockLow_.size()) { lowW_ = 0; lowFull_ = true; }

        // Haptic feed from the audio-to-haptics chain (+ optional dialogue haptics).
        float h = 0;
        if (dialogue_) {
            float v = voiceLp_.lp(m - voiceHp_.lp(m));
            voiceEnv_ += (std::fabs(v) - voiceEnv_) * (1.0f - std::exp(-1.0f / (0.015f * sr)));
            carrier_ += 6.2831853f * 140.0f / sr;
            if (carrier_ > 6.2831853f) carrier_ -= 6.2831853f;
            h += std::sin(carrier_) * std::min(1.0f, voiceEnv_ * 6.0f) * 0.35f;
        }
        if (hapticL_.size() < size_t(sr_)) {
            hapticL_.push_back(chL_[size_t(i)] + h);
            hapticR_.push_back(chR_[size_t(i)] + h);
        }

        if (++blockFill_ >= block_.size()) { analyseBlock(); blockFill_ = 0; lowE_ = midE_ = hiE_ = 0; }
        t_ += 1.0 / sr;
    }
}

void AudioAnalyzer::analyseBlock() {
    const size_t n = block_.size();
    double sum = 0;
    for (float v : block_) sum += double(v) * v;
    float rms = float(std::sqrt(sum / n));
    float lo = std::sqrt(lowE_ / n), mid = std::sqrt(midE_ / n), hi = std::sqrt(hiE_ / n);
    float tot = lo + mid + hi + 1e-9f;
    float lowShare = lo / tot, hiShare = hi / tot;
    fastLevel_ = rms;
    slowLevel_ += (rms - slowLevel_) * 0.025f;   // ~400 ms
    noiseFloor_ = std::min(noiseFloor_ * 1.002f + 1e-6f, std::max(1e-5f, slowLevel_));
    ++blocksSeen_;

    // Context scores decay (~6 s half life).
    combatScore_ *= 0.9988f;
    driveScore_ *= 0.995f;

    if (holdoff_ > 0) --holdoff_;
    bool onset = holdoff_ == 0 && rms > 0.015f && rms > slowLevel_ * 2.6f && rms > noiseFloor_ * 4.0f;
    if (onset) {
        GameEvent e{EventType::Impact};
        float strength = clamp01(rms * 3.0f);
        if (lowShare > 0.6f && rms > 0.12f) {
            e.type = EventType::Explosion; e.a = strength; e.confidence = 0.7f; holdoff_ = 25;
            combatScore_ += 0.35f;
        } else if (hiShare > 0.22f && lowShare < 0.5f && rms > 0.04f) {
            e.type = EventType::Shot; e.confidence = 0.65f; holdoff_ = 6;
            e.weapon = bias_ == "combat" ? WeaponClass::Rifle : WeaponClass::Pistol;
            lastShot_ = t_;
            combatScore_ += 0.12f;
        } else if (lowShare > 0.4f) {
            e.type = EventType::Impact; e.a = strength; e.x = 0; e.y = 1; e.confidence = 0.6f; holdoff_ = 12;
        } else if (rms < 0.12f) {
            // Footstep candidate: accept only when it continues a walking rhythm.
            holdoff_ = 15;
            double last = stepTimes_.empty() ? -10 : stepTimes_.back();
            stepTimes_.push_back(t_);
            if (stepTimes_.size() > 8) stepTimes_.erase(stepTimes_.begin());
            double gap = t_ - last;
            if (gap < 0.22 || gap > 0.95) return;
            e.type = EventType::Footstep; e.a = clamp01(rms * 8.0f); e.i0 = int(stepTimes_.size() & 1);
            e.confidence = 0.55f;
        } else {
            return;
        }
        ++counts[int(e.type)];
        pending_.push_back(e);
    }

    // Engine detection every 100 ms: periodicity in the low band.
    if (int(blocksSeen_) % 10 == 0 && lowFull_) {
        const int dec = 8;
        const int m = int(blockLow_.size()) / dec;
        std::vector<float> y(static_cast<size_t>(m));
        double e0 = 0;
        for (int i = 0; i < m; ++i) {
            y[size_t(i)] = blockLow_[(lowW_ + size_t(i * dec)) % blockLow_.size()];
            e0 += double(y[size_t(i)]) * y[size_t(i)];
        }
        float bestR = 0, bestHz = 0;
        float dsr = float(sr_) / dec;
        if (e0 > 1e-6) {
            for (int lag = int(dsr / 200); lag <= int(dsr / 25) && lag < m / 2; ++lag) {
                double r = 0, e1 = 0;
                for (int i = 0; i + lag < m; ++i) { r += double(y[i]) * y[i + lag]; e1 += double(y[i + lag]) * y[i + lag]; }
                float rn = float(r / std::sqrt(e0 * e1 + 1e-12));
                if (rn > bestR) { bestR = rn; bestHz = dsr / float(lag); }
            }
        }
        float lowLevel = lo;
        bool tonal = bestR > 0.72f && lowLevel > 0.01f;
        if (tonal) {
            engineHz_ += (bestHz - engineHz_) * 0.3f;
            engineConf_ = bestR;
            lastEngine_ = t_;
            driveScore_ = std::min(1.5f, driveScore_ + 0.08f * (bias_ == "driving" ? 1.6f : 1.0f));
        }
    }
}

void AudioAnalyzer::drain(GameContext& ctx, double now) {
    (void)now;
    std::lock_guard<std::mutex> l(mu_);
    for (auto& e : pending_) ctx.push(e);
    pending_.clear();
    float combatBias = bias_ == "combat" ? 1.4f : 1.0f;
    GameState& s = ctx.state;
    bool driving = driveScore_ > 0.6f && (t_ - lastEngine_) < 1.5;
    bool combat = combatScore_ * combatBias > 0.5f;
    if (driving) {
        ctx.context = PlayContext::Driving;
        s.vehicle.active = true;
        s.vehicle.kind = VehicleKind::Car;
        s.vehicle.speed = -1;           // unknown: road texture comes from audio passthrough
        float rpm = engineHz_ * 30.0f;  // assumes 4-cylinder firing order
        s.vehicle.rpmNorm = clamp01((rpm - 800.0f) / 6200.0f);
        s.vehicle.gear = 1;             // suppress synthetic shifting without speed
        s.vehicle.throttle = clamp01(slowLevel_ * 4.0f);
        s.foot.active = false;
    } else {
        s.vehicle = VehicleState{};
        s.foot.active = true;
        s.foot.footstepsProvided = true;
        s.foot.loco = Locomotion::Idle;
        ctx.context = combat ? PlayContext::Combat : PlayContext::OnFoot;
        if (combat) {
            s.weapon.cls = bias_ == "combat" ? WeaponClass::Rifle : WeaponClass::Pistol;
            s.weapon.automatic = bias_ == "combat";
        } else {
            s.weapon = WeaponState{};
        }
    }
    ctx.source = "audio recognition";
}

size_t AudioAnalyzer::takeHaptic(float* outL, float* outR, size_t max) {
    std::lock_guard<std::mutex> l(mu_);
    size_t n = std::min(max, hapticL_.size());
    std::copy(hapticL_.begin(), hapticL_.begin() + long(n), outL);
    std::copy(hapticR_.begin(), hapticR_.begin() + long(n), outR);
    hapticL_.erase(hapticL_.begin(), hapticL_.begin() + long(n));
    hapticR_.erase(hapticR_.begin(), hapticR_.begin() + long(n));
    return n;
}

std::string AudioAnalyzer::status() const {
    char b[200];
    std::snprintf(b, sizeof b, "audio: level %.3f, voice duck %.0f%%, engine %.0f Hz, drive %.2f, combat %.2f, shots %d, booms %d, steps %d",
                  slowLevel_, chain_.voiceDuck() * 100.0f, engineHz_, driveScore_, combatScore_, counts[int(EventType::Shot)],
                  counts[int(EventType::Explosion)], counts[int(EventType::Footstep)]);
    return b;
}

} // namespace sf
