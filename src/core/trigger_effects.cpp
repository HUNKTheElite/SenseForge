#include "trigger_effects.h"
#include <algorithm>
#include <cstdio>

namespace sf {

namespace {
constexpr uint8_t MODE_OFF            = 0x05;
constexpr uint8_t MODE_SIMPLE_RIGID   = 0x01;
constexpr uint8_t MODE_SIMPLE_SECTION = 0x02;
constexpr uint8_t MODE_FEEDBACK       = 0x21;
constexpr uint8_t MODE_BOW            = 0x22;
constexpr uint8_t MODE_WEAPON         = 0x25;
constexpr uint8_t MODE_VIBRATION      = 0x26;
constexpr uint8_t MODE_GALLOPING      = 0x23;
constexpr uint8_t MODE_MACHINE        = 0x27;

int clampi(int v, int lo, int hi) { return std::max(lo, std::min(hi, v)); }

void putZonesAndForces(TriggerEffect& e, uint16_t zones, uint32_t forces) {
    e.bytes[1] = uint8_t(zones & 0xFF);
    e.bytes[2] = uint8_t(zones >> 8);
    e.bytes[3] = uint8_t(forces & 0xFF);
    e.bytes[4] = uint8_t((forces >> 8) & 0xFF);
    e.bytes[5] = uint8_t((forces >> 16) & 0xFF);
    e.bytes[6] = uint8_t((forces >> 24) & 0xFF);
}
} // namespace

TriggerEffect TriggerEffect::Off() {
    TriggerEffect e;
    e.bytes[0] = MODE_OFF;
    return e;
}

TriggerEffect TriggerEffect::MultiFeedback(const std::array<int, 10>& strengths) {
    uint16_t zones = 0;
    uint32_t forces = 0;
    for (int i = 0; i < 10; ++i) {
        int s = clampi(strengths[i], 0, 8);
        if (s > 0) {
            zones |= uint16_t(1u << i);
            forces |= uint32_t((s - 1) & 7) << (3 * i);
        }
    }
    if (zones == 0) return Off();
    TriggerEffect e;
    e.bytes[0] = MODE_FEEDBACK;
    putZonesAndForces(e, zones, forces);
    return e;
}

TriggerEffect TriggerEffect::Feedback(int startZone, int strength) {
    startZone = clampi(startZone, 0, 9);
    strength = clampi(strength, 0, 8);
    if (strength == 0) return Off();
    std::array<int, 10> s{};
    for (int i = startZone; i < 10; ++i) s[i] = strength;
    return MultiFeedback(s);
}

TriggerEffect TriggerEffect::Slope(int startZone, int endZone, int startStrength, int endStrength) {
    startZone = clampi(startZone, 0, 8);
    endZone = clampi(endZone, startZone + 1, 9);
    std::array<int, 10> s{};
    for (int i = startZone; i < 10; ++i) {
        float t = i >= endZone ? 1.0f : float(i - startZone) / float(endZone - startZone);
        s[i] = clampi(int(startStrength + (endStrength - startStrength) * t + 0.5f), 0, 8);
    }
    return MultiFeedback(s);
}

TriggerEffect TriggerEffect::Weapon(int startZone, int endZone, int strength) {
    startZone = clampi(startZone, 2, 7);
    endZone = clampi(endZone, startZone + 1, 8);
    strength = clampi(strength, 0, 8);
    if (strength == 0) return Off();
    TriggerEffect e;
    e.bytes[0] = MODE_WEAPON;
    uint16_t zones = uint16_t((1u << startZone) | (1u << endZone));
    e.bytes[1] = uint8_t(zones & 0xFF);
    e.bytes[2] = uint8_t(zones >> 8);
    e.bytes[3] = uint8_t(strength - 1);
    return e;
}

TriggerEffect TriggerEffect::MultiVibration(const std::array<int, 10>& amplitudes, int frequency) {
    frequency = clampi(frequency, 0, 255);
    if (frequency == 0) return Off();
    uint16_t zones = 0;
    uint32_t forces = 0;
    for (int i = 0; i < 10; ++i) {
        int a = clampi(amplitudes[i], 0, 8);
        if (a > 0) {
            zones |= uint16_t(1u << i);
            forces |= uint32_t((a - 1) & 7) << (3 * i);
        }
    }
    if (zones == 0) return Off();
    TriggerEffect e;
    e.bytes[0] = MODE_VIBRATION;
    putZonesAndForces(e, zones, forces);
    e.bytes[9] = uint8_t(frequency);
    return e;
}

TriggerEffect TriggerEffect::Vibration(int startZone, int amplitude, int frequency) {
    startZone = clampi(startZone, 0, 9);
    amplitude = clampi(amplitude, 0, 8);
    if (amplitude == 0) return Off();
    std::array<int, 10> a{};
    for (int i = startZone; i < 10; ++i) a[i] = amplitude;
    return MultiVibration(a, frequency);
}

TriggerEffect TriggerEffect::Bow(int startZone, int endZone, int strength, int snapForce) {
    startZone = clampi(startZone, 0, 8);
    endZone = clampi(endZone, startZone + 1, 8);
    strength = clampi(strength, 1, 8);
    snapForce = clampi(snapForce, 1, 8);
    TriggerEffect e;
    e.bytes[0] = MODE_BOW;
    uint16_t zones = uint16_t((1u << startZone) | (1u << endZone));
    uint16_t pair = uint16_t(((strength - 1) & 7) | (((snapForce - 1) & 7) << 3));
    e.bytes[1] = uint8_t(zones & 0xFF);
    e.bytes[2] = uint8_t(zones >> 8);
    e.bytes[3] = uint8_t(pair & 0xFF);
    e.bytes[4] = uint8_t(pair >> 8);
    return e;
}

TriggerEffect TriggerEffect::Galloping(int startZone, int endZone, int firstFoot, int secondFoot, int frequency) {
    startZone = clampi(startZone, 0, 8);
    endZone = clampi(endZone, startZone + 1, 9);
    firstFoot = clampi(firstFoot, 0, 6);
    secondFoot = clampi(secondFoot, firstFoot + 1, 7);
    frequency = clampi(frequency, 0, 255);
    if (frequency == 0) return Off();
    TriggerEffect e;
    e.bytes[0] = MODE_GALLOPING;
    uint16_t zones = uint16_t((1u << startZone) | (1u << endZone));
    e.bytes[1] = uint8_t(zones & 0xFF);
    e.bytes[2] = uint8_t(zones >> 8);
    e.bytes[3] = uint8_t((secondFoot & 7) | ((firstFoot & 7) << 3));
    e.bytes[4] = uint8_t(frequency);
    return e;
}

TriggerEffect TriggerEffect::Machine(int startZone, int endZone, int amplitudeA, int amplitudeB, int frequency, int period) {
    startZone = clampi(startZone, 0, 8);
    endZone = clampi(endZone, startZone + 1, 9);
    amplitudeA = clampi(amplitudeA, 0, 7);
    amplitudeB = clampi(amplitudeB, 0, 7);
    frequency = clampi(frequency, 0, 255);
    period = clampi(period, 0, 255);
    if (frequency == 0 || (amplitudeA == 0 && amplitudeB == 0)) return Off();
    TriggerEffect e;
    e.bytes[0] = MODE_MACHINE;
    uint16_t zones = uint16_t((1u << startZone) | (1u << endZone));
    e.bytes[1] = uint8_t(zones & 0xFF);
    e.bytes[2] = uint8_t(zones >> 8);
    e.bytes[3] = uint8_t((amplitudeA & 7) | ((amplitudeB & 7) << 3));
    e.bytes[4] = uint8_t(frequency);
    e.bytes[5] = uint8_t(period);
    return e;
}

TriggerEffect TriggerEffect::SimpleRigid(uint8_t start, uint8_t force) {
    TriggerEffect e;
    e.bytes[0] = MODE_SIMPLE_RIGID;
    e.bytes[1] = start;
    e.bytes[2] = force;
    return e;
}

TriggerEffect TriggerEffect::SimpleSection(uint8_t start, uint8_t end, uint8_t force) {
    TriggerEffect e;
    e.bytes[0] = MODE_SIMPLE_SECTION;
    e.bytes[1] = start;
    e.bytes[2] = end;
    e.bytes[3] = force;
    return e;
}

TriggerEffect TriggerEffect::scaled(float k) const {
    if (k <= 0.01f) return Off();
    if (k > 0.99f && k < 1.01f) return *this;
    auto sc = [k](int v1based) { return clampi(int(v1based * k + 0.5f), 1, 8); };
    TriggerEffect e = *this;
    switch (bytes[0]) {
        case MODE_FEEDBACK:
        case MODE_VIBRATION: {
            uint32_t f = uint32_t(bytes[3]) | (uint32_t(bytes[4]) << 8) | (uint32_t(bytes[5]) << 16) | (uint32_t(bytes[6]) << 24);
            uint16_t z = uint16_t(bytes[1] | (bytes[2] << 8));
            uint32_t out = 0;
            for (int i = 0; i < 10; ++i)
                if (z & (1u << i)) out |= uint32_t((sc(int((f >> (3 * i)) & 7) + 1) - 1) & 7) << (3 * i);
            e.bytes[3] = uint8_t(out); e.bytes[4] = uint8_t(out >> 8);
            e.bytes[5] = uint8_t(out >> 16); e.bytes[6] = uint8_t(out >> 24);
            break;
        }
        case MODE_WEAPON:
            e.bytes[3] = uint8_t(sc(bytes[3] + 1) - 1);
            break;
        case MODE_BOW: {
            int s = (bytes[3] & 7) + 1, snap = ((bytes[3] >> 3) & 7) + 1;
            uint16_t pair = uint16_t(((sc(s) - 1) & 7) | (((sc(snap) - 1) & 7) << 3));
            e.bytes[3] = uint8_t(pair);
            e.bytes[4] = uint8_t(pair >> 8);
            break;
        }
        case MODE_MACHINE: {
            int a = bytes[3] & 7, b = (bytes[3] >> 3) & 7;
            auto s7 = [k](int v) { return clampi(int(v * k + 0.5f), 0, 7); };
            e.bytes[3] = uint8_t(s7(a) | (s7(b) << 3));
            break;
        }
        case MODE_SIMPLE_RIGID: e.bytes[2] = uint8_t(std::min(255.0f, bytes[2] * k)); break;
        case MODE_SIMPLE_SECTION: e.bytes[3] = uint8_t(std::min(255.0f, bytes[3] * k)); break;
        default: break;
    }
    return e;
}

std::string TriggerEffect::describe() const {
    const char* n = "custom";
    switch (bytes[0]) {
        case MODE_OFF: n = "off"; break;
        case MODE_FEEDBACK: n = "feedback"; break;
        case MODE_WEAPON: n = "weapon"; break;
        case MODE_VIBRATION: n = "vibration"; break;
        case MODE_BOW: n = "bow"; break;
        case MODE_GALLOPING: n = "galloping"; break;
        case MODE_MACHINE: n = "machine"; break;
        case MODE_SIMPLE_RIGID: n = "rigid"; break;
        case MODE_SIMPLE_SECTION: n = "section"; break;
    }
    char buf[96];
    std::snprintf(buf, sizeof buf, "%s[%02X %02X%02X %02X%02X%02X%02X f%u]", n, bytes[0], bytes[2], bytes[1],
                  bytes[6], bytes[5], bytes[4], bytes[3], bytes[9]);
    return buf;
}

} // namespace sf
