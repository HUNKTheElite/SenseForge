// SenseForge - adaptive trigger effect encoding.
//
// The DualSense stores one 11-byte effect block per trigger inside the output
// report. Byte 0 selects the effect mode, the rest are mode parameters.
// The trigger travel is split into 10 zones (0 = rest, 9 = fully pressed).
// Encoders below are an independent implementation of the publicly documented
// community layout (zone bitmasks + 3-bit strength packing).
#pragma once
#include <cstdint>
#include <array>
#include <string>

namespace sf {

struct TriggerEffect {
    std::array<uint8_t, 11> bytes{};   // raw block written into the report

    bool operator==(const TriggerEffect& o) const { return bytes == o.bytes; }
    bool operator!=(const TriggerEffect& o) const { return !(*this == o); }

    // --- Factory functions. Strength / amplitude values are 0..8 (0 = off). ---
    static TriggerEffect Off();
    // Uniform resistance from startZone (0-9) to the end of travel.
    static TriggerEffect Feedback(int startZone, int strength);
    // Individual resistance per zone (10 values 0..8). Allows ramps/slopes.
    static TriggerEffect MultiFeedback(const std::array<int, 10>& strengths);
    // Linear ramp of resistance between two zones (built on MultiFeedback).
    static TriggerEffect Slope(int startZone, int endZone, int startStrength, int endStrength);
    // "Gun trigger": resistance that breaks (snaps) between startZone(2-7) and endZone(start+1..8).
    static TriggerEffect Weapon(int startZone, int endZone, int strength);
    // Vibration from startZone to end of travel. frequency in Hz (1..255).
    static TriggerEffect Vibration(int startZone, int amplitude, int frequency);
    // Per-zone vibration amplitudes.
    static TriggerEffect MultiVibration(const std::array<int, 10>& amplitudes, int frequency);
    // Bow: tension builds from start to end zone, then snaps back with snapForce.
    static TriggerEffect Bow(int startZone, int endZone, int strength, int snapForce);
    // Galloping: two "hoof" taps per cycle between start (0-8) and end (start+1..9) zones.
    // feet are the tap positions inside the cycle (0..6, first < second), frequency in Hz.
    static TriggerEffect Galloping(int startZone, int endZone, int firstFoot, int secondFoot, int frequency);
    // Machine: alternates between two amplitudes (0..7) at frequency Hz, switching every
    // period (tenths of a second). Engines idling, jackhammers, rotary weapons.
    static TriggerEffect Machine(int startZone, int endZone, int amplitudeA, int amplitudeB, int frequency, int period);
    // Simple legacy modes (supported by all firmware).
    static TriggerEffect SimpleRigid(uint8_t start, uint8_t force);
    static TriggerEffect SimpleSection(uint8_t start, uint8_t end, uint8_t force);

    uint8_t mode() const { return bytes[0]; }
    // False for modes that must never be sent (0xFC-0xFE debug modes corrupt trigger
    // state until the controller is reset). Every report passes through this check.
    bool isSafe() const { return bytes[0] < 0xFC; }
    bool isVibration() const { return bytes[0] == 0x26 || bytes[0] == 0x06 || bytes[0] == 0x23 || bytes[0] == 0x27; }
    bool isResistance() const { return !isVibration() && bytes[0] != 0x05 && bytes[0] != 0x00; }
    // Rescales every encoded strength/amplitude by k (k<=0 turns the effect off).
    TriggerEffect scaled(float k) const;
    std::string describe() const;
};

} // namespace sf
