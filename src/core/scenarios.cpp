#include "scenarios.h"
#include <algorithm>
#include <cmath>

namespace sf {

std::vector<std::string> ScenarioPlayer::names() {
    return {"drive", "offroad", "combat", "onfoot", "weather", "vitals", "flight"};
}

double ScenarioPlayer::duration() const {
    if (name_ == "drive") return 26;
    if (name_ == "offroad") return 16;
    if (name_ == "combat") return 18;
    if (name_ == "onfoot") return 20;
    if (name_ == "weather") return 14;
    if (name_ == "vitals") return 12;
    if (name_ == "flight") return 12;
    return 0;
}

bool ScenarioPlayer::start(const std::string& n) {
    auto all = names();
    if (std::find(all.begin(), all.end(), n) == all.end()) return false;
    name_ = n;
    active_ = true;
    t_ = 0;
    ammo_ = 12;
    speed_ = 0;
    nextShot_ = 1.0;
    return true;
}

bool ScenarioPlayer::step(GameContext& ctx, float dt) {
    if (!active_) return false;
    t_ += dt;
    GameState& s = ctx.state;
    s = GameState{};
    s.vitals.character = Character::Protagonist2;
    ctx.telemetryLive = true;
    ctx.source = "test scenario: " + name_;
    auto ev = [&](EventType t) -> GameEvent& { ctx.events.push_back(GameEvent{t}); return ctx.events.back(); };
    const double t = t_;

    if (name_ == "drive" || name_ == "offroad") {
        bool off = name_ == "offroad";
        auto& v = s.vehicle;
        v.active = true;
        v.kind = off ? VehicleKind::Offroad : VehicleKind::Sports;
        v.topSpeed = off ? 40 : 65;
        // Throttle plan: launch, cruise, rumble strip, crash, hard brake.
        float thr = 0, brk = 0;
        if (t < 1.0) thr = 0.0f;                         // idle rev
        else if (t < 1.6) thr = 0.9f;                    // blip
        else if (t < 2.2) thr = 0.0f;
        else if (t < 12) thr = 1.0f;                     // full acceleration through gears
        else if (t < 16) thr = 0.45f;
        else if (t < 19) { thr = 0; brk = 1.0f; }        // ABS stop
        else if (t < 22) thr = 0.8f;
        else { thr = 0; brk = 0.6f; }
        v.throttle = thr;
        v.brake = brk;
        float accel = thr * (off ? 4.5f : 7.0f) * (1.0f - speed_ / v.topSpeed) - brk * 9.0f - 0.3f;
        speed_ = std::max(0.0f, speed_ + accel * dt);
        if (!off && t >= 20.0 && t < 20.0 + dt) { ev(EventType::Impact) = GameEvent{EventType::Impact, 0.85f, -1.0f, 0.0f}; speed_ *= 0.4f; }
        v.speed = speed_;
        v.surface = off ? (t < 8 ? Surface::Dirt : Surface::Gravel) : (t > 13 && t < 15 ? Surface::Gravel : Surface::Tarmac);
        v.onRumbleStrip = !off && t > 15 && t < 16;
        v.burnout = t > 2.2 && t < 3.0;
        v.wheelSlip = v.burnout ? 0.8f : (brk > 0.9f && speed_ > 5 ? 0.4f : 0.0f);
        v.absActive = brk > 0.9f && speed_ > 5;
        if (off) {
            v.airborne = t > 10.0 && t < 11.0;
            v.surfaceRumble = 0.6f;
        }
        v.engineHealth = (!off && t > 20) ? 0.3f : 1.0f;
    } else if (name_ == "combat") {
        auto& w = s.weapon;
        s.foot.active = true;
        s.foot.surface = Surface::Concrete;
        if (t < 6) { w.cls = WeaponClass::Pistol; w.clipSize = 12; }
        else if (t < 12) { w.cls = WeaponClass::Rifle; w.clipSize = 30; w.automatic = true; }
        else { w.cls = WeaponClass::Shotgun; w.clipSize = 6; }
        if ((t >= 6 && t - dt < 6) || (t >= 12 && t - dt < 12)) { ammo_ = w.clipSize; ev(EventType::WeaponSwitch); }
        w.aiming = true;
        bool reloading = (t > 4.0 && t < 5.2) || (t > 10.0 && t < 11.6);
        if ((t > 4.0 && t - dt <= 4.0) || (t > 10.0 && t - dt <= 10.0)) { auto& e = ev(EventType::ReloadStart); e.weapon = w.cls; }
        if ((t > 5.2 && t - dt <= 5.2) || (t > 11.6 && t - dt <= 11.6)) { ev(EventType::ReloadEnd); ammo_ = w.clipSize; }
        double interval = w.cls == WeaponClass::Rifle ? 0.09 : w.cls == WeaponClass::Shotgun ? 0.9 : 0.35;
        bool burst = w.cls != WeaponClass::Rifle || std::fmod(t, 2.0) < 1.1;
        if (!reloading && t > nextShot_ && ammo_ > 0 && burst && !(t > 15.5 && t < 17)) {
            nextShot_ = t + interval;
            --ammo_;
            auto& e = ev(EventType::Shot);
            e.weapon = w.cls;
            w.shooting = true;
        }
        if (t > 15.5 && t < 17) ammo_ = 0;       // empty: dry trigger
        if (t > 8.0 && t - dt <= 8.0) { auto& e = ev(EventType::Explosion); e.a = 0.9f; e.x = 0.5f; }
        if (t > 13.0 && t - dt <= 13.0) { auto& e = ev(EventType::DamageTaken); e.a = 0.5f; e.x = -0.6f; }
        w.reloading = reloading;
        w.ammoInClip = ammo_;
        s.vitals.wanted = t > 9 ? 3 : 0;
    } else if (name_ == "onfoot") {
        auto& f = s.foot;
        f.active = true;
        Surface seq[] = {Surface::Concrete, Surface::Grass, Surface::Gravel, Surface::Wood, Surface::Metal, Surface::Sand, Surface::Snow};
        int idx = std::min(6, int(t / 2.2));
        f.surface = seq[idx];
        f.loco = t < 4 ? Locomotion::Walk : t < 10 ? Locomotion::Run : Locomotion::Sprint;
        if (t > 15.5) { f.loco = Locomotion::Swim; f.speed = 1.2f; s.env.inWater = true; }
        if (t > 18.0) { f.loco = Locomotion::SwimUnderwater; s.env.underwater = true; }
        if (t > 14.5 && t - dt <= 14.5) ev(EventType::Landing).a = 0.8f;
        s.vitals.stamina = f.loco == Locomotion::Sprint ? std::max(0.05f, float(1.0 - (t - 10) / 5.0)) : 1.0f;
    } else if (name_ == "weather") {
        s.foot.active = true;
        s.env.rain = float(std::min(1.0, t / 6.0));
        s.env.wind = 0.6f;
        if ((t > 5 && t - dt <= 5) || (t > 10 && t - dt <= 10)) ev(EventType::Thunder).a = 0.9f;
    } else if (name_ == "vitals") {
        s.foot.active = true;
        s.vitals.health = float(std::max(0.05, 0.6 - t / 12.0));
        s.vitals.wanted = t > 3 ? 4 : 0;
        if (t > 2 && t - dt <= 2) { auto& e = ev(EventType::DamageTaken); e.a = 0.7f; e.x = 0.7f; }
    } else if (name_ == "flight") {
        auto& v = s.vehicle;
        v.active = true;
        v.kind = VehicleKind::Helicopter;
        v.throttle = float(0.4 + 0.4 * std::sin(t * 0.8));
        v.speed = 30;
        s.env.wind = 0.8f;
    }
    if (t_ >= duration()) { active_ = false; return false; }
    return true;
}

void RumbleFallback::process(const float* L, const float* R, int n, int sr) {
    if (n <= 0) return;
    // Split: below ~70 Hz -> heavy motor, the rest -> light motor.
    float a = 1.0f - std::exp(-6.2831853f * 70.0f / float(sr));
    float eH = 0, eL = 0;
    for (int i = 0; i < n; ++i) {
        float m = 0.5f * (std::fabs(L[i]) + std::fabs(R[i]));
        float x = 0.5f * (L[i] + R[i]);
        lpL_ += a * (x - lpL_);
        float low = std::fabs(lpL_);
        eH = std::max(eH, low);
        eL = std::max(eL, std::max(0.0f, m - low));
    }
    float rel = std::exp(-float(n) / (0.06f * float(sr)));   // 60 ms release
    envHeavy_ = std::max(eH, envHeavy_ * rel);
    envLight_ = std::max(eL, envLight_ * rel);
    heavy_ = uint8_t(std::min(255.0f, envHeavy_ * 420.0f));
    light_ = uint8_t(std::min(255.0f, envLight_ * 380.0f));
}

} // namespace sf
