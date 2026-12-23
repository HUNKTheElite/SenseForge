#include "waveforms.h"
#include <algorithm>
#include <cmath>

namespace sf::wave {

namespace {
float clamp01(float v) { return std::max(0.0f, std::min(1.0f, v)); }
Transient T(float f0, float f1, float decay, float amp) {
    Transient t;
    t.f0 = f0; t.f1 = f1; t.decay = decay; t.amp = amp;
    return t;
}
} // namespace

Layers impact(float m, float dx, float dy) {
    m = clamp01(m);
    float pan = std::max(-1.0f, std::min(1.0f, dx * 1.2f));
    Layers L;
    // Body thud: low, long, panned toward the side that was hit.
    Transient thud = T(55, 28, 0.06f + 0.22f * m, 0.45f + 0.55f * m);
    thud.pan = pan; thud.noise = 0.25f; thud.noiseHz = 70; thud.noiseQ = 0.9f;
    L.push_back(thud);
    // Metal crunch for heavier hits.
    if (m > 0.25f) {
        Transient crunch = T(240, 160, 0.03f + 0.04f * m, 0.35f * m);
        crunch.noise = 0.8f; crunch.noiseHz = 260; crunch.noiseQ = 1.4f;
        crunch.grains = int(4 + 10 * m); crunch.grainSpread = 0.05f + 0.1f * m;
        crunch.pan = pan * 0.6f;
        L.push_back(crunch);
    }
    // Frontal / rear hits add a centred chassis jolt.
    if (std::fabs(dy) > std::fabs(dx)) {
        Transient jolt = T(38, 30, 0.12f + 0.2f * m, 0.4f * m);
        L.push_back(jolt);
    }
    return L;
}

Layers shot(WeaponClass c) {
    Layers L;
    Transient body, snap;
    snap = T(420, 300, 0.004f, 0.35f);  // mechanical click component, common to all firearms
    snap.noise = 0.4f; snap.noiseHz = 900;
    switch (c) {
        case WeaponClass::Pistol:      body = T(95, 60, 0.035f, 0.75f); body.noise = 0.3f; body.noiseHz = 140; break;
        case WeaponClass::HeavyPistol: body = T(80, 45, 0.06f, 0.95f); body.noise = 0.35f; body.noiseHz = 120; break;
        case WeaponClass::SMG:         body = T(120, 90, 0.022f, 0.6f); body.noise = 0.25f; body.noiseHz = 180; break;
        case WeaponClass::Rifle:       body = T(85, 55, 0.04f, 0.8f); body.noise = 0.35f; body.noiseHz = 150; break;
        case WeaponClass::MachineGun:  body = T(70, 48, 0.045f, 0.85f); body.noise = 0.4f; body.noiseHz = 110; break;
        case WeaponClass::Minigun:     body = T(140, 120, 0.012f, 0.5f); body.noise = 0.2f; break;
        case WeaponClass::Shotgun:     body = T(60, 30, 0.11f, 1.0f); body.noise = 0.55f; body.noiseHz = 90; body.noiseQ = 0.7f; break;
        case WeaponClass::Sniper:      body = T(48, 26, 0.16f, 1.0f); body.noise = 0.4f; body.noiseHz = 80; break;
        case WeaponClass::Launcher:    body = T(40, 22, 0.25f, 1.0f); body.noise = 0.6f; body.noiseHz = 60; snap.amp = 0.15f; break;
        case WeaponClass::Bow:         body = T(140, 70, 0.05f, 0.6f); body.partialRatio = 2.7f; body.partialAmp = 0.3f; snap.amp = 0; break;
        case WeaponClass::Electric:    body = T(180, 180, 0.12f, 0.45f); body.noise = 0.7f; body.noiseHz = 220; body.grains = 10; body.grainSpread = 0.25f; snap.amp = 0; break;
        case WeaponClass::Thrown:      body = T(110, 60, 0.05f, 0.4f); snap.amp = 0; break;
        default:                       body = T(90, 60, 0.04f, 0.6f); break;
    }
    L.push_back(body);
    if (snap.amp > 0) L.push_back(snap);
    return L;
}

Layers dryFire() {
    Transient t = T(320, 280, 0.006f, 0.5f);
    t.noise = 0.5f; t.noiseHz = 700;
    return {t};
}

Sequence reload(WeaponClass c) {
    Sequence s;
    Transient magOut = T(160, 120, 0.02f, 0.45f); magOut.noise = 0.3f; magOut.noiseHz = 400;
    Transient magIn = T(120, 85, 0.035f, 0.7f); magIn.noise = 0.25f; magIn.noiseHz = 300;
    Transient seat = T(300, 260, 0.008f, 0.5f); seat.noise = 0.5f; seat.noiseHz = 800;
    Transient slideBack = T(220, 180, 0.015f, 0.45f); slideBack.pan = 0.3f;
    Transient slideFwd = T(110, 70, 0.04f, 0.75f); slideFwd.pan = 0.2f;
    Transient shell = T(140, 110, 0.025f, 0.5f); shell.noise = 0.35f; shell.noiseHz = 350;
    switch (c) {
        case WeaponClass::Shotgun:
            for (int i = 0; i < 4; ++i) s.push_back({0.25f + i * 0.42f, {shell}});
            s.push_back({2.05f, {slideBack}});
            s.push_back({2.18f, {slideFwd}});
            break;
        case WeaponClass::Sniper:
        case WeaponClass::Rifle:
        case WeaponClass::MachineGun:
            s.push_back({0.20f, {magOut}});
            s.push_back({0.95f, {magIn, seat}});
            s.push_back({1.45f, {slideBack}});
            s.push_back({1.58f, {slideFwd}});
            break;
        case WeaponClass::Launcher:
            s.push_back({0.4f, {T(70, 50, 0.08f, 0.6f)}});
            s.push_back({1.6f, {T(55, 40, 0.12f, 0.9f), seat}});
            break;
        case WeaponClass::Bow:
            s.push_back({0.2f, {T(200, 150, 0.03f, 0.3f)}});
            break;
        default:  // pistols, SMGs
            s.push_back({0.15f, {magOut}});
            s.push_back({0.70f, {magIn, seat}});
            s.push_back({1.05f, {slideFwd}});
            break;
    }
    return s;
}

Layers gearShift(bool up, float load) {
    Transient clunk = T(up ? 75.0f : 60.0f, 45, 0.045f, 0.45f + 0.35f * clamp01(load));
    clunk.noise = 0.2f; clunk.noiseHz = 120;
    Transient gate = T(260, 220, 0.006f, 0.35f);
    gate.pan = 0.4f;   // shifter sits under the right hand
    return {clunk, gate};
}

Layers footstep(Surface s, float in, int side) {
    in = clamp01(in);
    float pan = side == 0 ? -0.55f : 0.55f;
    Transient t;
    switch (s) {
        case Surface::Grass:   t = T(70, 50, 0.03f, 0.35f); t.noise = 0.7f; t.noiseHz = 90; t.noiseQ = 0.6f; break;
        case Surface::Gravel:  t = T(180, 140, 0.008f, 0.5f); t.noise = 0.8f; t.noiseHz = 240; t.grains = 9; t.grainSpread = 0.06f; break;
        case Surface::Dirt:    t = T(80, 55, 0.03f, 0.45f); t.noise = 0.5f; t.noiseHz = 110; break;
        case Surface::Mud:     t = T(50, 35, 0.07f, 0.45f); t.noise = 0.6f; t.noiseHz = 70; t.noiseQ = 0.8f; break;
        case Surface::Sand:    t = T(60, 45, 0.05f, 0.35f); t.noise = 0.75f; t.noiseHz = 120; t.grains = 6; t.grainSpread = 0.05f; break;
        case Surface::Snow:    t = T(90, 70, 0.012f, 0.45f); t.noise = 0.85f; t.noiseHz = 160; t.grains = 7; t.grainSpread = 0.08f; break;
        case Surface::Ice:     t = T(240, 200, 0.02f, 0.4f); t.partialRatio = 2.3f; t.partialAmp = 0.3f; break;
        case Surface::Wood:    t = T(130, 105, 0.04f, 0.55f); t.partialRatio = 1.7f; t.partialAmp = 0.35f; break;
        case Surface::Metal:   t = T(290, 270, 0.09f, 0.45f); t.partialRatio = 2.76f; t.partialAmp = 0.45f; break;
        case Surface::Water:   t = T(55, 40, 0.08f, 0.4f); t.noise = 0.8f; t.noiseHz = 100; t.noiseQ = 0.5f; break;
        case Surface::Carpet:  t = T(60, 45, 0.025f, 0.25f); t.noise = 0.3f; t.noiseHz = 70; break;
        case Surface::Tile:
        case Surface::Glass:   t = T(210, 180, 0.018f, 0.5f); t.partialRatio = 2.1f; t.partialAmp = 0.2f; break;
        case Surface::Rock:    t = T(150, 120, 0.02f, 0.5f); t.noise = 0.35f; t.noiseHz = 300; break;
        case Surface::Tarmac:
        case Surface::Concrete:
        default:               t = T(160, 120, 0.02f, 0.5f); t.noise = 0.25f; t.noiseHz = 350; break;
    }
    t.amp *= 0.35f + 0.65f * in;
    t.pan = pan;
    // Heel-strike body weight under every surface.
    Transient heel = T(45, 35, 0.04f, 0.22f * (0.3f + 0.7f * in));
    heel.pan = pan * 0.5f;
    return {t, heel};
}

Layers landing(float in) {
    in = clamp01(in);
    Transient t = T(42, 28, 0.08f + 0.15f * in, 0.4f + 0.6f * in);
    t.noise = 0.3f; t.noiseHz = 80;
    return {t};
}

Layers explosion(float in, float pan) {
    in = clamp01(in);
    Transient boom = T(34, 18, 0.25f + 0.45f * in, 0.6f + 0.4f * in);
    boom.noise = 0.45f; boom.noiseHz = 50; boom.noiseQ = 0.6f; boom.pan = pan * 0.5f;
    Transient debris = T(200, 150, 0.02f, 0.3f * in);
    debris.noise = 0.9f; debris.noiseHz = 220; debris.grains = 14; debris.grainSpread = 0.6f; debris.pan = pan;
    return {boom, debris};
}

Layers damage(float a, float pan) {
    a = clamp01(a);
    Transient t = T(65, 40, 0.06f + 0.08f * a, 0.4f + 0.5f * a);
    t.noise = 0.35f; t.noiseHz = 120; t.pan = pan;
    return {t};
}

Layers thunder(float in) {
    in = clamp01(in);
    Transient t = T(28, 20, 0.6f, 0.35f + 0.4f * in);
    t.noise = 0.7f; t.noiseHz = 35; t.noiseQ = 0.5f; t.attack = 0.08f; t.length = 2.5f;
    return {t};
}

Layers waterEntry() {
    Transient t = T(45, 25, 0.18f, 0.7f);
    t.noise = 0.7f; t.noiseHz = 70; t.noiseQ = 0.5f;
    return {t};
}

Layers swimStroke(int side) {
    Transient t = T(40, 32, 0.15f, 0.3f);
    t.attack = 0.08f; t.noise = 0.6f; t.noiseHz = 55; t.pan = side ? 0.5f : -0.5f;
    return {t};
}

Layers heartbeatLub(float s) { Transient t = T(58, 40, 0.06f, 0.55f * s); t.attack = 0.008f; return {t}; }
Layers heartbeatDub(float s) { Transient t = T(48, 36, 0.05f, 0.38f * s); t.attack = 0.006f; return {t}; }

Layers meleeHit(float s) {
    Transient t = T(70, 45, 0.05f, 0.5f + 0.4f * clamp01(s));
    t.noise = 0.3f; t.noiseHz = 150;
    return {t};
}

Layers weaponSwitch() {
    Transient a = T(200, 170, 0.01f, 0.3f);
    Transient b = T(110, 90, 0.02f, 0.3f);
    return {a, b};
}

Layers suspensionBump(float s, float pan) {
    Transient t = T(45, 32, 0.05f + 0.05f * clamp01(s), 0.25f + 0.55f * clamp01(s));
    t.pan = pan;
    return {t};
}

RoadTexture roadTexture(Surface s) {
    switch (s) {
        case Surface::Tarmac:      return {95, 0.10f, 0.00f};
        case Surface::Concrete:    return {110, 0.14f, 0.05f};
        case Surface::Gravel:      return {150, 0.30f, 0.80f};
        case Surface::Dirt:        return {70, 0.24f, 0.25f};
        case Surface::Mud:         return {45, 0.22f, 0.10f};
        case Surface::Grass:       return {60, 0.20f, 0.15f};
        case Surface::Sand:        return {55, 0.22f, 0.35f};
        case Surface::Snow:        return {75, 0.16f, 0.30f};
        case Surface::Ice:         return {120, 0.05f, 0.00f};
        case Surface::Rock:        return {85, 0.32f, 0.55f};
        case Surface::Wood:        return {100, 0.20f, 0.10f};
        case Surface::Metal:       return {180, 0.18f, 0.05f};
        case Surface::RumbleStrip: return {60, 0.45f, 0.00f};
        default:                   return {95, 0.12f, 0.03f};
    }
}

} // namespace sf::wave
