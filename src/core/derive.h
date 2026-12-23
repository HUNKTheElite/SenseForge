// SenseForge - shared derivation helpers used by adapters and the engine to
// fill gaps in what a game exposes (missing RPM/gear, collision moments,
// footstep timing). Keeps every adapter small and every game consistent.
#pragma once
#include "game_state.h"
#include <cmath>

namespace sf {

// Synthesises RPM and gear from speed + throttle for games that only expose speed.
class VirtualDrivetrain {
public:
    void reset() { gear_ = 1; rpm_ = 0.15f; }
    // Fills rpmNorm/gear/gearCount where unknown.
    void apply(VehicleState& v, float dt) {
        int gears = v.gearCount > 0 ? v.gearCount : defaultGears(v.kind);
        if (v.kind == VehicleKind::Boat || v.kind == VehicleKind::Helicopter || v.kind == VehicleKind::Plane ||
            v.kind == VehicleKind::Bicycle) {
            if (v.rpmNorm < 0) v.rpmNorm = 0.15f + 0.85f * std::min(1.0f, v.throttle * 0.7f + v.speed / std::max(5.0f, v.topSpeed) * 0.3f);
            return;
        }
        bool needGear = v.gear == -100;
        bool needRpm = v.rpmNorm < 0;
        if (!needGear && !needRpm) return;
        float spd = std::fabs(v.speed);
        float top = std::max(10.0f, v.topSpeed);
        if (needGear) {
            float r = rpmFor(spd, gear_, gears, top);
            float upAt = 0.62f + 0.30f * v.throttle;
            if (r > upAt && gear_ < gears) ++gear_;
            else if (gear_ > 1 && rpmFor(spd, gear_ - 1, gears, top) < upAt - 0.25f) --gear_;
            v.gear = v.speed < -0.5f ? -1 : gear_;
            v.gearCount = gears;
        }
        if (needRpm) {
            int g = v.gear > 0 ? v.gear : 1;
            float target = rpmFor(spd, g, gears, top);
            if (spd < 2.0f) target = std::max(target, 0.12f + 0.6f * v.throttle);  // revving at standstill
            float k = 1.0f - std::exp(-dt / 0.08f);
            rpm_ += (target - rpm_) * k;
            v.rpmNorm = std::max(0.0f, std::min(1.0f, rpm_));
        }
    }
private:
    static int defaultGears(VehicleKind k) {
        switch (k) {
            case VehicleKind::Sports: return 7;
            case VehicleKind::Heavy: return 8;
            case VehicleKind::Motorcycle: return 6;
            default: return 6;
        }
    }
    static float rpmFor(float spd, int gear, int gears, float top) {
        float gearTop = top * std::pow(float(gear) / float(gears), 0.85f);
        return std::max(0.12f, std::min(1.05f, 0.12f + 0.88f * spd / std::max(1.0f, gearTop)));
    }
    int gear_ = 1;
    float rpm_ = 0.15f;
};

// Detects collisions from either measured local acceleration or velocity deltas.
class ImpactDetector {
public:
    float threshold = 28.0f;   // m/s^2 beyond what driving/braking produces
    // Velocity in local frame (x right, y forward). Returns true + fills event.
    bool feedVelocity(float vx, float vy, float vz, float dt, GameEvent& out) {
        if (dt <= 0) return false;
        bool hit = false;
        if (has_) {
            float ax = (vx - px_) / dt, ay = (vy - py_) / dt, az = (vz - pz_) / dt;
            hit = feedAccel(ax, ay, az * 0.5f, out);
        }
        px_ = vx; py_ = vy; pz_ = vz; has_ = true;
        return hit;
    }
    bool feedAccel(float ax, float ay, float az, GameEvent& out) {
        float m = std::sqrt(ax * ax + ay * ay + az * az);
        cooldown_ = std::max(0, cooldown_ - 1);
        if (m < threshold || cooldown_ > 0) return false;
        cooldown_ = 6;
        out = GameEvent{EventType::Impact};
        // Impulse direction is opposite to where we were hit from: a hit on the
        // left pushes the car right, so negate to get the contact side.
        out.x = -ax / m;
        out.y = -ay / m;
        out.a = std::min(1.0f, (m - threshold) / 120.0f + 0.15f);
        return true;
    }
    void reset() { has_ = false; cooldown_ = 0; }
private:
    bool has_ = false;
    float px_ = 0, py_ = 0, pz_ = 0;
    int cooldown_ = 0;
};

// Generates footstep timing from locomotion state for games without step events.
class FootstepCadence {
public:
    bool update(const OnFootState& f, float dt, GameEvent& out) {
        float interval = 0;
        float intensity = 0;
        switch (f.loco) {
            case Locomotion::Walk: interval = 0.56f; intensity = 0.4f; break;
            case Locomotion::Run: interval = 0.37f; intensity = 0.7f; break;
            case Locomotion::Sprint: interval = 0.29f; intensity = 1.0f; break;
            default: phase_ = 0.3f; return false;
        }
        phase_ += dt;
        if (phase_ < interval) return false;
        phase_ -= interval;
        side_ ^= 1;
        out = GameEvent{EventType::Footstep};
        out.surface = f.surface;
        out.a = intensity;
        out.i0 = side_;
        return true;
    }
private:
    float phase_ = 0.3f;
    int side_ = 0;
};

} // namespace sf
