#include "feedback_engine.h"
#include "waveforms.h"
#include <algorithm>
#include <cmath>

namespace sf {

namespace {
using Layers = wave::Layers;
float clamp01(float v) { return std::max(0.0f, std::min(1.0f, v)); }
Layers scaled(Layers l, float gain) {
    for (auto& t : l) t.amp *= gain;
    return l;
}
} // namespace

FeedbackEngine::FeedbackEngine(HapticSynth& s) : synth_(s) {}

void FeedbackEngine::inputHaptics(const InputState& in) {
    float g = profile_.gains.inputHaptics * user_.inputHaptics;
    if (!in.valid) return;
    uint32_t b = in.buttons;
    if (g > 0.01f && hapticOk(false) && haveInput_) {
        auto click = [&](float pan, float strength) {
            Transient t;
            t.f0 = 230; t.f1 = 200; t.decay = 0.006f; t.amp = 0.35f * strength * g; t.pan = pan;
            synth_.play(t);
        };
        // Face buttons (bits 4-7), shoulders/create/options/sticks (bits 8-15), PS/touchpad (16-17).
        static const float pan[18] = {0, 0, 0, 0, 0.6f, 0.6f, 0.6f, 0.6f, -0.8f, 0.8f, 0, 0, -0.3f, 0.3f, -0.5f, 0.5f, 0, 0};
        for (int bit = 4; bit < 18; ++bit) {
            if (bit == 10 || bit == 11) continue;   // L2/R2 digital bits: handled as travel below
            if ((b & (1u << bit)) && !(prevButtons_ & (1u << bit))) click(pan[bit], 1.0f);
        }
        uint32_t hat = b & 0x0F, prevHat = prevButtons_ & 0x0F;
        if (hat != 8 && hat != prevHat) click(-0.6f, 0.8f);
        // Trigger travel ticks every 10% when no adaptive effect is holding the trigger.
        int l = in.l2 / 26, r = in.r2 / 26;
        if (l > prevL2Tick_ && !triggerActiveL_) click(-0.9f, 0.4f);
        if (r > prevR2Tick_ && !triggerActiveR_) click(0.9f, 0.4f);
        prevL2Tick_ = l;
        prevR2Tick_ = r;
    }
    prevButtons_ = b;
    haveInput_ = true;
}

bool FeedbackEngine::hapticOk(bool functional) const {
    if (!own_.haptics) return false;
    VibrationMode vm = user_.vibration != VibrationMode::Experiential ? user_.vibration : profile_.gains.vibration;
    return vm == VibrationMode::Experiential || (vm == VibrationMode::Functional && functional);
}

bool FeedbackEngine::isFunctional(EventType t) {
    switch (t) {
        case EventType::Impact: case EventType::Shot: case EventType::DryFire: case EventType::ReloadStart:
        case EventType::ReloadEnd: case EventType::DamageTaken: case EventType::Explosion: case EventType::Death:
        case EventType::MeleeHit: case EventType::WantedUp: case EventType::GearShift:
            return true;
        default:
            return false;   // footsteps, weather, swimming, landings, switches = experiential
    }
}

void FeedbackEngine::reset() {
    drivetrain_.reset();
    prevGear_ = -100;
    prevAirborne_ = false;
    for (float& v : prevSusp_) v = -1;
    lastShot_ = -10;
    reloadUntil_ = 0;
    prevInWater_ = false;
    prevWanted_ = 0;
    prevDead_ = false;
    synth_.stopAll();
}

void FeedbackEngine::setProfile(const Profile& p, bool usbAudio) {
    profile_ = p;
    usbAudio_ = usbAudio;
    own_ = p.ownership(usbAudio);
    reset();
}

int FeedbackEngine::ts(int strength) const {
    float k = profile_.gains.triggers * user_.triggers;
    if (strength <= 0 || k <= 0.01f) return 0;
    return std::max(1, std::min(8, int(std::lround(strength * k))));
}

void FeedbackEngine::testSpeaker() {
    float vol = profile_.gains.speakerVolume * user_.speakerVolume;
    SpeakerCue c;
    c.kind = SpeakerCue::Chirp;
    c.amp = 0.9f * vol;
    synth_.playSpeaker(c);
    c.kind = SpeakerCue::Clunk;
    synth_.playSpeaker(c, 0.25f);
    c.kind = SpeakerCue::Blip;
    synth_.playSpeaker(c, 0.5f);
}

void FeedbackEngine::speaker(SpeakerCue::Kind k, float amp, float delay) {
    if (!own_.speaker) return;
    float vol = profile_.gains.speakerVolume * user_.speakerVolume;
    float gain = profile_.gains.speaker * user_.speaker * vol;
    if (vol <= 0.01f || gain <= 0.01f) return;
    SpeakerCue c;
    c.kind = k;
    c.amp = amp * gain;
    synth_.playSpeaker(c, delay);
}

PlayContext FeedbackEngine::decideContext(const GameContext& ctx, double now) const {
    const GameState& s = ctx.state;
    if (s.env.paused) return PlayContext::Menu;
    if (ctx.context != PlayContext::Unknown && !ctx.telemetryLive) return ctx.context;  // recognised context
    if (s.vehicle.active) {
        if (s.vehicle.kind == VehicleKind::Helicopter || s.vehicle.kind == VehicleKind::Plane) return PlayContext::Flying;
        return PlayContext::Driving;
    }
    if (s.foot.loco == Locomotion::Swim || s.foot.loco == Locomotion::SwimUnderwater) return PlayContext::Swimming;
    if (now - lastCombat_ < 6.0 || s.weapon.aiming) return PlayContext::Combat;
    if (s.foot.active) return PlayContext::OnFoot;
    return ctx.context;
}

void FeedbackEngine::handleEvent(const GameEvent& e, const GameState& s, double now) {
    ++eventsProcessed;
    const auto& pg = profile_.gains;
    float conf = clamp01(e.confidence);
    const VibrationMode vm = user_.vibration != VibrationMode::Experiential ? user_.vibration : pg.vibration;
    const bool functional = isFunctional(e.type);
    const bool allowed = vm == VibrationMode::Experiential || (vm == VibrationMode::Functional && functional);
    auto play = [&](const Layers& l, float gain) {
        if (own_.haptics && allowed && gain > 0.01f) synth_.playLayers(scaled(l, gain * conf));
    };
    if ((pg.combatCues || user_.combatCues) && own_.haptics && vm != VibrationMode::Off &&
        (e.type == EventType::DamageTaken || e.type == EventType::WantedUp)) {
        // Accessibility cue: unmistakable double pulse, panned to the threat side.
        synth_.playLayers(scaled(wave::damage(0.8f, e.x), 0.9f));
        synth_.playLayers(scaled(wave::damage(0.8f, e.x), 0.9f), 0.12f);
    }
    switch (e.type) {
        case EventType::Impact:
            play(wave::impact(e.a, e.x, e.y), g(pg.vehicle, user_.vehicle));
            if (e.a > 0.5f) speaker(SpeakerCue::Clunk, 0.4f + 0.4f * e.a);
            break;
        case EventType::Shot:
            lastShot_ = now;
            lastCombat_ = now;
            play(wave::shot(e.weapon != WeaponClass::None ? e.weapon : s.weapon.cls), g(pg.weapon, user_.weapon));
            break;
        case EventType::DryFire:
            play(wave::dryFire(), g(pg.weapon, user_.weapon));
            speaker(SpeakerCue::Click, 0.8f);
            break;
        case EventType::ReloadStart: {
            lastCombat_ = now;
            WeaponClass c = e.weapon != WeaponClass::None ? e.weapon : s.weapon.cls;
            auto seq = wave::reload(c);
            float gain = g(pg.weapon, user_.weapon);
            for (auto& st : seq) {
                if (own_.haptics) synth_.playLayers(scaled(st.layers, gain), st.delay);
                speaker(c == WeaponClass::Shotgun ? SpeakerCue::Clunk : SpeakerCue::Click, 0.5f, st.delay);
            }
            reloadUntil_ = now + (seq.empty() ? 0.5 : seq.back().delay + 0.15);
            break;
        }
        case EventType::ReloadEnd:
            reloadUntil_ = std::min(reloadUntil_, now + 0.05);
            break;
        case EventType::GearShift:
            play(wave::gearShift(e.i1 > e.i0, s.vehicle.throttle), g(pg.vehicle, user_.vehicle));
            if (e.i1 > e.i0 && s.vehicle.throttle > 0.4f) shiftCutUntil_ = now + 0.09;
            break;
        case EventType::Footstep:
            play(wave::footstep(e.surface, e.a, e.i0), g(pg.footsteps, user_.footsteps));
            break;
        case EventType::Landing:
            play(wave::landing(e.a), g(pg.footsteps, user_.footsteps));
            break;
        case EventType::Explosion:
            lastCombat_ = now;
            play(wave::explosion(e.a, e.x), g(pg.environment, user_.environment) * 1.3f);
            break;
        case EventType::DamageTaken:
            play(wave::damage(e.a, e.x), g(pg.vitals, user_.vitals));
            break;
        case EventType::WaterEntry:
            play(wave::waterEntry(), g(pg.environment, user_.environment));
            speaker(SpeakerCue::Splash, 0.6f);
            break;
        case EventType::Thunder:
            play(wave::thunder(e.a), g(pg.environment, user_.environment));
            break;
        case EventType::SwimStroke:
            play(wave::swimStroke(e.i0), g(pg.footsteps, user_.footsteps));
            break;
        case EventType::WeaponSwitch:
            play(wave::weaponSwitch(), g(pg.weapon, user_.weapon));
            speaker(SpeakerCue::Click, 0.35f);
            break;
        case EventType::WantedUp:
            speaker(SpeakerCue::Blip, 0.6f);
            break;
        case EventType::Death:
            play(wave::explosion(0.4f, 0), g(pg.vitals, user_.vitals));
            break;
        case EventType::MeleeHit:
            lastCombat_ = now;
            play(wave::meleeHit(e.a), g(pg.weapon, user_.weapon));
            break;
        default: break;
    }
}

void FeedbackEngine::vehicle(const GameState& s, const InputState& in, float dt, EngineFrame& f, double now) {
    (void)in;
    const VehicleState& v = s.vehicle;
    const float gain = g(profile_.gains.vehicle, user_.vehicle);
    ContinuousParams& c = f.continuous;
    float top = std::max(10.0f, v.topSpeed);
    float spd = std::fabs(v.speed);
    float speedK = clamp01(spd / top);
    float load = clamp01(v.throttle * (1.0f - speedK));
    bool flying = v.kind == VehicleKind::Helicopter || v.kind == VehicleKind::Plane;

    // ---------- Haptics ----------
    if (v.engineRunning && v.kind != VehicleKind::Bicycle && v.rpmNorm >= 0) {
        int cyl = v.cylinders > 0 ? v.cylinders
                : v.kind == VehicleKind::Motorcycle ? 2
                : (v.kind == VehicleKind::Sports || v.kind == VehicleKind::Muscle) ? 8
                : v.kind == VehicleKind::Heavy ? 6 : 4;
        float rpm = v.rpm > 0 ? v.rpm : 800 + v.rpmNorm * (std::max(2000.0f, v.maxRpm) - 800);
        float hz = rpm / 60.0f * float(cyl) / 2.0f;
        while (hz > 150) hz *= 0.5f;   // fold into the actuator's sweet spot, keeps pitch contour
        c.engineHz = std::max(18.0f, hz);
        c.engineAmp = gain * (0.035f + 0.08f * v.rpmNorm + 0.10f * v.throttle) * (v.airborne ? 0.7f : 1.0f);
        if (v.kind == VehicleKind::Boat) c.engineAmp *= 0.7f;
        c.engineRough = clamp01((0.5f - v.engineHealth) * 2.0f);
        c.limiter = (v.rpmNorm > 0.965f && v.throttle > 0.5f) ? 1.0f : 0.0f;
    }
    if (!flying && !v.airborne && v.speed >= 0 && v.kind != VehicleKind::Boat) {
        Surface surf = v.onRumbleStrip ? Surface::RumbleStrip : (v.surface == Surface::Unknown ? Surface::Tarmac : v.surface);
        auto tex = wave::roadTexture(surf == Surface::RumbleStrip ? Surface::Tarmac : surf);
        float speedFactor = std::pow(clamp01(spd / 25.0f), 0.7f);
        float provided = v.surfaceRumble >= 0 ? 0.6f + 1.6f * clamp01(v.surfaceRumble) : 1.0f;
        c.roadAmp = gain * tex.amp * speedFactor * provided * (1.0f + v.puddle);
        c.roadHz = tex.hz;
        c.roadGrain = tex.grain;
        c.slipAmp = gain * (0.22f * clamp01((v.wheelSlip - 0.15f) * 1.6f) + (v.burnout ? 0.25f : 0.0f));
        // Rumble strips: periodic bumps every ~0.45 m of travel, alternating sides.
        if (v.onRumbleStrip && spd > 2 && hapticOk(false)) {
            rumbleStripTimer_ += dt;
            double period = std::max(0.03, 0.45 / spd);
            while (rumbleStripTimer_ >= period) {
                rumbleStripTimer_ -= period;
                synth_.playLayers(scaled(wave::suspensionBump(0.35f, 0), gain));
            }
        }
    } else if (v.kind == VehicleKind::Boat) {
        c.roadAmp = gain * 0.12f * clamp01(spd / 15.0f);
        c.roadHz = 40;
        c.roadGrain = 0.05f;
    }
    if (v.kind == VehicleKind::Helicopter) {
        c.rotorHz = 17.0f + 6.0f * v.throttle;
        c.rotorAmp = gain * 0.22f;
    } else if (v.kind == VehicleKind::Plane) {
        c.windAmp = std::max(c.windAmp, gain * 0.06f * speedK);
    }
    // Suspension bumps from per-wheel travel velocity.
    for (int w = 0; w < 4; ++w) {
        if (v.suspension[w] >= 0 && prevSusp_[w] >= 0 && dt > 0 && own_.haptics) {
            float vel = (v.suspension[w] - prevSusp_[w]) / dt;
            if (vel > 4.0f && hapticOk(false)) synth_.playLayers(scaled(wave::suspensionBump(clamp01(vel / 12.0f), (w % 2) ? 0.6f : -0.6f), gain));
        }
        prevSusp_[w] = v.suspension[w];
    }
    // Landings after jumps.
    if (v.airborne && !prevAirborne_) airborneSince_ = now;
    if (!v.airborne && prevAirborne_) {
        double air = now - airborneSince_;
        if (air > 0.35 && hapticOk(false)) synth_.playLayers(scaled(wave::impact(clamp01(float(air) / 2.0f), 0, -1), gain));
    }
    prevAirborne_ = v.airborne;

    // ---------- Adaptive triggers ----------
    int base = 2;
    switch (v.kind) {
        case VehicleKind::Muscle: case VehicleKind::Offroad: base = 3; break;
        case VehicleKind::Heavy: base = 5; break;
        case VehicleKind::Motorcycle: base = 1; break;
        default: break;
    }
    TriggerEffect R, L;
    if (v.kind == VehicleKind::Bicycle) {
        // Pedal strokes: two taps per crank turn, cadence follows speed.
        int cadence = std::max(1, std::min(6, int(spd * 0.45f)));
        R = spd > 1 ? TriggerEffect::Galloping(2, 9, 1, 4, cadence).scaled(profile_.gains.triggers * user_.triggers)
                    : TriggerEffect::Feedback(2, ts(3 + int(3 * load)));
        L = TriggerEffect::Feedback(1, ts(3));
    } else if (v.kind == VehicleKind::Helicopter) {
        // Rotor beat: alternating strong/weak pulses.
        R = TriggerEffect::Machine(3, 9, std::min(7, ts(3)), std::min(7, ts(1)), 18 + int(6 * v.throttle), 4);
        L = TriggerEffect::Feedback(3, ts(3));
    } else if (v.kind == VehicleKind::Plane) {
        R = TriggerEffect::Slope(1, 8, ts(1), ts(5));
        L = TriggerEffect::Feedback(2, ts(2));
    } else if (v.kind == VehicleKind::Boat) {
        R = spd > 5 ? TriggerEffect::Vibration(3, ts(2 + int(3 * speedK)), 14) : TriggerEffect::Feedback(2, ts(2));
        L = TriggerEffect::Feedback(2, ts(2));
    } else {
        bool wheelspin = v.burnout || (v.wheelSlip > 0.3f && v.throttle > 0.3f) || v.tcActive;
        if (!v.engineRunning || v.engineHealth <= 0.05f) R = TriggerEffect::Off();  // dead pedal
        else if (now < shiftCutUntil_) R = TriggerEffect::Feedback(5, ts(1));            // torque cut on upshift
        else if (wheelspin) R = TriggerEffect::Vibration(3, ts(3 + int(4 * clamp01(v.wheelSlip))), 28 + int(30 * clamp01(v.wheelSlip)));
        else if (v.rpmNorm > 0.965f && v.throttle > 0.5f) R = TriggerEffect::Vibration(4, ts(3), 18);
        else if (v.engineHealth < 0.35f) R = TriggerEffect::Galloping(2, 9, 1, 3, 7);   // misfiring stumble
        else if (v.kind == VehicleKind::Heavy && spd < 1 && v.throttle < 0.1f)
            R = TriggerEffect::Machine(2, 9, std::min(7, ts(2)), std::min(7, ts(1)), 12, 8);   // diesel idle
        else if (v.airborne) R = TriggerEffect::Feedback(2, ts(1));
        else R = TriggerEffect::Slope(1, 8, ts(base), ts(base + 1 + int(3 * load)));

        bool abs = v.absActive || (v.brake > 0.7f && spd > 6 && v.wheelSlip > 0.25f);
        if (abs) L = TriggerEffect::Vibration(2, ts(5), 26);
        else if (spd > 1) L = TriggerEffect::Slope(1, 6, ts(1), ts(3 + int(4 * clamp01(speedK * 1.5f))));
        else L = TriggerEffect::Feedback(3, ts(1));
    }
    f.hid.right = R;
    f.hid.left = L;
}

void FeedbackEngine::weapon(const GameState& s, const InputState& in, EngineFrame& f, double now) {
    const WeaponState& w = s.weapon;
    TriggerEffect R = TriggerEffect::Off(), L = TriggerEffect::Off();
    bool reloading = w.reloading || now < reloadUntil_;
    bool empty = w.clipSize > 0 && w.ammoInClip == 0 && !reloading;
    bool firing = now - lastShot_ < 0.16;
    bool autoClass = w.automatic || w.cls == WeaponClass::SMG || w.cls == WeaponClass::Rifle ||
                     w.cls == WeaponClass::MachineGun || w.cls == WeaponClass::Minigun;
    bool firearm = w.cls >= WeaponClass::Pistol && w.cls <= WeaponClass::Launcher;

    if (reloading) {
        R = TriggerEffect::Off();
        L = firearm ? TriggerEffect::Feedback(2, ts(1)) : TriggerEffect::Off();
    } else if (empty) {
        R = TriggerEffect::Feedback(2, ts(8));   // dry: hard wall early in travel
        bool pressed = in.r2 > 200;
        if (pressed && !prevR2Pressed_ && hapticOk(true)) {
            synth_.playLayers(scaled(wave::dryFire(), g(profile_.gains.weapon, user_.weapon)));
            speaker(SpeakerCue::Click, 0.8f);
        }
    } else if (firing && autoClass) {
        switch (w.cls) {
            case WeaponClass::SMG: R = TriggerEffect::Vibration(3, ts(4), 16); break;
            case WeaponClass::MachineGun: R = TriggerEffect::Vibration(3, ts(7), 9); break;
            case WeaponClass::Minigun: R = TriggerEffect::Machine(2, 9, std::min(7, ts(5)), std::min(7, ts(3)), 30, 2); break;
            default: R = TriggerEffect::Vibration(4, ts(5), 11); break;
        }
    } else {
        switch (w.cls) {
            case WeaponClass::Pistol: R = TriggerEffect::Weapon(4, 6, ts(5)); break;
            case WeaponClass::HeavyPistol: R = TriggerEffect::Weapon(4, 7, ts(7)); break;
            case WeaponClass::SMG: R = TriggerEffect::Weapon(3, 5, ts(3)); break;
            case WeaponClass::Rifle: R = TriggerEffect::Weapon(4, 6, ts(5)); break;
            case WeaponClass::MachineGun: R = TriggerEffect::Feedback(3, ts(6)); break;
            case WeaponClass::Minigun: R = TriggerEffect::Feedback(2, ts(3)); break;
            case WeaponClass::Shotgun: R = TriggerEffect::Weapon(3, 7, ts(8)); break;
            case WeaponClass::Sniper: R = TriggerEffect::Weapon(5, 7, ts(8)); break;
            case WeaponClass::Launcher: R = TriggerEffect::Weapon(2, 7, ts(8)); break;
            case WeaponClass::Bow: R = TriggerEffect::Bow(1, 6, ts(5), ts(7)); break;
            case WeaponClass::Electric: R = TriggerEffect::Weapon(3, 5, ts(4)); break;
            case WeaponClass::Thrown: R = TriggerEffect::Feedback(3, ts(3)); break;
            case WeaponClass::Melee: R = TriggerEffect::Feedback(4, ts(2)); break;
            default: break;
        }
        if (firearm || w.cls == WeaponClass::Bow) {
            int aimStrength = w.cls == WeaponClass::Sniper ? 4 : w.cls == WeaponClass::Launcher ? 5 : 2;
            L = w.aiming ? TriggerEffect::Feedback(2, ts(aimStrength)) : TriggerEffect::Feedback(3, ts(1));
        }
    }
    prevR2Pressed_ = in.r2 > 200;
    f.hid.right = R;
    f.hid.left = L;
}

void FeedbackEngine::locomotion(GameContext& ctx, float dt, EngineFrame& f, double now) {
    const GameState& s = ctx.state;
    const OnFootState& ft = s.foot;
    const float envGain = g(profile_.gains.environment, user_.environment);
    if (ft.active && !ft.footstepsProvided) {
        GameEvent e{EventType::Footstep};
        if (cadence_.update(ft, dt, e)) handleEvent(e, s, now);
    }
    bool swimming = ft.loco == Locomotion::Swim || ft.loco == Locomotion::SwimUnderwater;
    if (swimming) {
        f.continuous.swimSwell = envGain * 0.35f;
        strokeTimer_ += dt;
        if (ft.speed > 0.6f && strokeTimer_ > 1.15) {
            strokeTimer_ = 0;
            static int side = 0;
            side ^= 1;
            GameEvent e{EventType::SwimStroke};
            e.i0 = side;
            handleEvent(e, s, now);
        }
    }
    if (s.env.underwater) f.continuous.underwater = envGain * 0.5f;
    if (s.env.inWater && !prevInWater_ && !s.vehicle.active) handleEvent(GameEvent{EventType::WaterEntry}, s, now);
    prevInWater_ = s.env.inWater;
}

void FeedbackEngine::environment(const GameState& s, EngineFrame& f) {
    const float gain = g(profile_.gains.environment, user_.environment);
    if (s.env.underwater) return;
    float shelter = s.vehicle.active ? 0.6f : 1.0f;   // roof hits feel softer inside a car
    f.continuous.rainDensity = (s.env.rain * 70.0f + s.env.snow * 12.0f) * gain * shelter;
    f.continuous.windAmp = std::max(f.continuous.windAmp, s.env.wind * 0.07f * gain);
}

void FeedbackEngine::vitals(const GameState& s, float dt, EngineFrame& f, double now) {
    (void)f;
    const VitalsState& v = s.vitals;
    if (v.dead) { heartTimer_ = 0; return; }
    float danger = std::max(clamp01((0.35f - v.health) / 0.35f), clamp01((0.2f - v.stamina) / 0.2f) * 0.7f);
    if (danger <= 0) { heartTimer_ = 0; return; }
    float bpm = 72 + 70 * danger;
    heartTimer_ += dt;
    double period = 60.0 / bpm;
    if (heartTimer_ >= period) {
        heartTimer_ -= period;
        float strength = (0.4f + 0.6f * danger) * g(profile_.gains.vitals, user_.vitals);
        if (hapticOk(true)) {
            synth_.playLayers(wave::heartbeatLub(strength));
            synth_.playLayers(wave::heartbeatDub(strength), 0.17f);
        }
        if (danger > 0.6f) speaker(SpeakerCue::Thump, 0.35f * danger);
    }
    (void)now;
}

void FeedbackEngine::lights(const GameState& s, EngineFrame& f, double now) {
    auto set = [&](float r, float g_, float b) {
        f.hid.r = uint8_t(clamp01(r) * 255);
        f.hid.g = uint8_t(clamp01(g_) * 255);
        f.hid.b = uint8_t(clamp01(b) * 255);
    };
    const VitalsState& v = s.vitals;
    double t = now;
    if (s.env.paused) set(0.1f, 0.1f, 0.25f);
    else if (v.dead) set(0.25f, 0, 0);
    else if (v.wanted > 0) {
        float k = 0.35f + 0.13f * float(v.wanted);
        bool red = std::fmod(t * 2.5, 1.0) < 0.5;
        bool strobe = std::fmod(t * 10.0, 1.0) < 0.6;  // double-flash look
        float i = k * (strobe ? 1.0f : 0.25f);
        if (red) set(i, 0, 0); else set(0, 0, i);
    } else if (v.health < 0.25f) {
        float pulse = 0.5f + 0.5f * float(std::sin(t * 2 * 3.14159 * (1.2 + (0.25 - v.health) * 4)));
        set(0.2f + 0.8f * pulse, 0, 0);
    } else if (s.env.underwater) set(0, 0.35f, 0.5f);
    else if (s.vehicle.active && s.vehicle.rpmNorm >= 0 && s.vehicle.kind != VehicleKind::Bicycle &&
             s.vehicle.kind != VehicleKind::Helicopter && s.vehicle.kind != VehicleKind::Plane &&
             s.vehicle.kind != VehicleKind::Boat) {
        float r = s.vehicle.rpmNorm;
        if (r > 0.96f && std::fmod(t * 8, 1.0) < 0.5) set(0, 0, 0);
        else if (r > 0.9f) set(1, 0, 0);
        else if (r > 0.7f) set(1, 0.6f, 0);
        else set(0, 0.6f + 0.4f * r, 0.1f);
    } else {
        switch (v.character) {
            case Character::Protagonist1: set(0.23f, 0.56f, 0.85f); break;  // cool blue
            case Character::Protagonist2: set(0.35f, 0.75f, 0.35f); break;  // green
            case Character::Protagonist3: set(0.91f, 0.52f, 0.16f); break;  // orange
            default: set(0.3f, 0.35f, 0.9f); break;
        }
    }
    // Player LEDs: ammo gauge when armed, otherwise wanted level.
    int n = 0;
    if (s.weapon.clipSize > 0 && s.weapon.ammoInClip >= 0 && !s.vehicle.active)
        n = int(std::ceil(5.0f * float(s.weapon.ammoInClip) / float(s.weapon.clipSize)));
    else
        n = std::min(5, std::max(0, v.wanted));
    n = std::max(0, std::min(5, n));
    f.hid.playerLeds = uint8_t((1u << n) - 1u);
}

void FeedbackEngine::applySettings(EngineFrame& f) const {
    const ModuleGains& pg = profile_.gains;
    VibrationMode vm = user_.vibration != VibrationMode::Experiential ? user_.vibration : pg.vibration;
    HapticStyle style = user_.style == HapticStyle::Classic ? HapticStyle::Classic : pg.style;
    ContinuousParams& c = f.continuous;
    if (vm == VibrationMode::Off) {
        float m = c.master, p = c.passthroughGain;
        c = ContinuousParams{0};
        c.master = m;
        c.passthroughGain = 0;
        (void)p;
    } else if (vm == VibrationMode::Functional) {
        // Keep only warnings: traction loss, rev limiter pulse; drop ambience.
        c.engineAmp = c.limiter > 0 ? c.engineAmp : 0;
        c.roadAmp = 0; c.roadGrain = 0; c.rainDensity = 0; c.windAmp = 0;
        c.swimSwell = 0; c.underwater = 0; c.rotorAmp = 0;
    }
    if (style == HapticStyle::Classic) {
        // Rumble-style: broad low-frequency body only, no fine texture.
        c.roadGrain = 0; c.rainDensity = 0; c.roadHz = std::min(c.roadHz, 60.0f);
        c.engineAmp *= 0.6f;
    }
    // Trigger settings: resistance / vibration toggles and per-trigger strength.
    auto post = [&](TriggerEffect e, float sideGain) {
        bool res = pg.triggerResistance && user_.triggerResistance;
        bool vib = pg.triggerVibration && user_.triggerVibration;
        if (e.isVibration() && !vib) return TriggerEffect::Off();
        if (e.isResistance() && !res) return TriggerEffect::Off();
        return e.scaled(sideGain);
    };
    f.hid.left = post(f.hid.left, pg.leftTrigger * user_.leftTrigger);
    f.hid.right = post(f.hid.right, pg.rightTrigger * user_.rightTrigger);
    float br = std::max(0.0f, std::min(1.0f, pg.lightbarBrightness * user_.lightbarBrightness));
    f.hid.r = uint8_t(f.hid.r * br); f.hid.g = uint8_t(f.hid.g * br); f.hid.b = uint8_t(f.hid.b * br);
    f.hid.ledBrightness = br > 0.8f ? 0 : br > 0.45f ? 1 : 2;
    // Controller speaker: hardware volume (0x3D..0x64 is the range the pad accepts).
    float vol = std::max(0.0f, std::min(1.0f, pg.speakerVolume * user_.speakerVolume));
    f.hid.speakerVolume = uint8_t(0x3D + std::lround(vol * (0x64 - 0x3D)));
}

EngineFrame FeedbackEngine::update(GameContext& ctx, const InputState& in, double now, float dt) {
    EngineFrame f;
    f.own = own_;
    GameState& s = ctx.state;

    // Fill telemetry gaps (virtual RPM/gear) before any module looks at it.
    if (s.vehicle.active) {
        if (!prevVehicleActive_) drivetrain_.reset();
        drivetrain_.apply(s.vehicle, dt);
    }
    prevVehicleActive_ = s.vehicle.active;
    if (s.vehicle.active && s.vehicle.gear > 0 && prevGear_ > 0 && s.vehicle.gear != prevGear_) {
        GameEvent e{EventType::GearShift};
        e.i0 = prevGear_;
        e.i1 = s.vehicle.gear;
        ctx.push(e);
    }
    prevGear_ = s.vehicle.active ? s.vehicle.gear : -100;
    if (s.vitals.wanted > prevWanted_) ctx.push(GameEvent{EventType::WantedUp});
    prevWanted_ = s.vitals.wanted;
    if (s.vitals.dead && !prevDead_) ctx.push(GameEvent{EventType::Death});
    prevDead_ = s.vitals.dead;

    bool muted = s.env.paused || s.vitals.dead;
    inputHaptics(in);
    for (auto& e : ctx.events)
        if (!muted || e.type == EventType::Death) handleEvent(e, s, now);
    ctx.events.clear();

    f.context = decideContext(ctx, now);
    ctx.context = f.context;

    f.continuous.master = profile_.gains.master * user_.master;
    f.continuous.passthroughGain = profile_.gains.passthrough * user_.passthrough;

    if (!muted) {
        bool inVehicle = s.vehicle.active;
        bool weaponPriority = s.weapon.aiming || (!inVehicle && s.weapon.cls != WeaponClass::None &&
                                                   s.weapon.cls != WeaponClass::Unarmed);
        if (inVehicle) vehicle(s, in, dt, f, now);
        if (weaponPriority) weapon(s, in, f, now);
        else if (!inVehicle) { f.hid.left = TriggerEffect::Off(); f.hid.right = TriggerEffect::Off(); }
        if (!inVehicle) locomotion(ctx, dt, f, now);
        environment(s, f);
        vitals(s, dt, f, now);
    }
    lights(s, f, now);

    applySettings(f);
    if (!own_.haptics) f.continuous = ContinuousParams{0};
    synth_.setContinuous(f.continuous);

    f.hid.ownTriggers = own_.triggers && triggersEnabled_;
    f.hid.ownLightbar = own_.lightbar;
    f.hid.ownPlayerLeds = own_.playerLeds;
    f.hid.ownSpeakerRouting = own_.speaker;
    if (!f.hid.ownTriggers) { f.hid.left = TriggerEffect::Off(); f.hid.right = TriggerEffect::Off(); }
    triggerActiveL_ = f.hid.ownTriggers && f.hid.left.mode() != 0x05;
    triggerActiveR_ = f.hid.ownTriggers && f.hid.right.mode() != 0x05;
    lastTriggerL = f.hid.left.describe();
    lastTriggerR = f.hid.right.describe();
    return f;
}

} // namespace sf
