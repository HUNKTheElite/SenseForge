// SenseForge - DualSense HID protocol (output report building, input parsing).
// Layout matches the Linux kernel hid-playstation driver's documented structs.
#pragma once
#include "trigger_effects.h"
#include <cstdint>
#include <cstddef>
#include <vector>

namespace sf {

enum class Transport { None, Usb, Bluetooth };

constexpr uint16_t SONY_VID = 0x054C;
constexpr uint16_t DUALSENSE_PID = 0x0CE6;
constexpr uint16_t DUALSENSE_EDGE_PID = 0x0DF2;

// Everything SenseForge may drive on the controller. "own*" flags decide which
// fields we actually claim in the report: unclaimed fields keep their valid
// flags cleared so the controller ignores them (important when a game or Steam
// is driving some features natively).
struct OutputState {
    bool ownTriggers = true;
    bool ownLightbar = true;
    bool ownPlayerLeds = true;
    bool ownRumble = false;     // compatible vibration (used for BT haptics fallback)
    bool ownSpeakerRouting = false;

    TriggerEffect left = TriggerEffect::Off();
    TriggerEffect right = TriggerEffect::Off();
    uint8_t r = 0, g = 0, b = 64;
    uint8_t playerLeds = 0;      // bits 0-4, bit5 = instant (no fade)
    uint8_t ledBrightness = 0;   // 0 high, 1 mid, 2 low
    uint8_t rumbleLeft = 0;      // heavy motor
    uint8_t rumbleRight = 0;     // light motor
    uint8_t speakerVolume = 0x64;   // accepted range ~0x3d..0x64
    bool muteLed = false;
    bool vibrationV2 = true;     // "improved rumble emulation" (firmware feature version >= 2.21)

    bool operator==(const OutputState& o) const;
    bool operator!=(const OutputState& o) const { return !(*this == o); }
};

// Byte offsets inside the 47-byte common block.
namespace ds_off {
constexpr int FLAG0 = 0, FLAG1 = 1, MOTOR_RIGHT = 2, MOTOR_LEFT = 3, HP_VOL = 4, SP_VOL = 5,
              MIC_VOL = 6, AUDIO_CTRL = 7, MUTE_LED = 8, POWER_SAVE = 9, TRIGGER_R = 10,
              TRIGGER_L = 21, AUDIO_CTRL2 = 37, FLAG2 = 38, LIGHT_SETUP = 41, LED_BRIGHT = 42,
              PLAYER_LEDS = 43, RED = 44, GREEN = 45, BLUE = 46, COMMON_SIZE = 47;
}

// Builds a report ready for WriteFile/HidD_SetOutputReport. reportLength is the
// device's OutputReportByteLength (48 USB / 78+ BT on Windows); the buffer is
// zero-padded to it. btSeq is incremented for every Bluetooth report.
std::vector<uint8_t> buildOutputReport(const OutputState& s, Transport t, size_t reportLength, uint8_t& btSeq);
void fillCommon(const OutputState& s, uint8_t* common47);

uint32_t crc32(const uint8_t* data, size_t len, uint32_t crc = 0xFFFFFFFFu); // returns non-finalised
uint32_t dsCrc(uint8_t seed, const uint8_t* data, size_t len);                // finalised (~)

struct InputState {
    bool valid = false;
    uint8_t lx = 128, ly = 128, rx = 128, ry = 128;
    uint8_t l2 = 0, r2 = 0;          // analog trigger position 0..255
    uint32_t buttons = 0;
    uint8_t battery = 0;            // 0..100 %
    bool charging = false;
    enum Battery : uint8_t { Discharging, Charging, Full, TemperatureFault, ChargeError } batteryState = Discharging;
    bool micConnected = false;
    bool headphones = false;
    uint8_t triggerFeedbackR = 0;   // firmware-reported trigger effect state bytes
    uint8_t triggerFeedbackL = 0;
};

struct FirmwareInfo {
    bool valid = false;
    uint32_t hardware = 0, firmware = 0;
    uint16_t updateVersion = 0;      // feature version, e.g. 0x0215 = 2.21
    char buildDate[12] = {}, buildTime[9] = {};
    bool supportsVibrationV2() const { return updateVersion >= 0x0215; }
};
// Parses feature report 0x20 (64 bytes incl. report id).
bool parseFirmwareInfo(const uint8_t* d, size_t len, FirmwareInfo& out);
const char* batteryStateName(InputState::Battery b);

// Parses a raw HID input report (including report id). Handles USB 0x01 and BT 0x31.
bool parseInputReport(const uint8_t* data, size_t len, Transport t, InputState& out);

} // namespace sf
