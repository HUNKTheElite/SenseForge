#include "dualsense.h"
#include <algorithm>
#include <cstring>

namespace sf {

bool OutputState::operator==(const OutputState& o) const {
    return ownTriggers == o.ownTriggers && ownLightbar == o.ownLightbar && ownPlayerLeds == o.ownPlayerLeds &&
           ownRumble == o.ownRumble && ownSpeakerRouting == o.ownSpeakerRouting && left == o.left &&
           right == o.right && r == o.r && g == o.g && b == o.b && playerLeds == o.playerLeds &&
           ledBrightness == o.ledBrightness && rumbleLeft == o.rumbleLeft && rumbleRight == o.rumbleRight &&
           speakerVolume == o.speakerVolume && muteLed == o.muteLed;
}

uint32_t crc32(const uint8_t* data, size_t len, uint32_t crc) {
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return crc;
}

uint32_t dsCrc(uint8_t seed, const uint8_t* data, size_t len) {
    uint32_t c = crc32(&seed, 1);
    c = crc32(data, len, c);
    return ~c;
}

void fillCommon(const OutputState& s, uint8_t* c) {
    using namespace ds_off;
    std::memset(c, 0, COMMON_SIZE);
    uint8_t f0 = 0, f1 = 0, f2 = 0;

    if (s.ownRumble) {
        // Compatible vibration + "improved rumble emulation" (vibration2).
        f0 |= 0x01;
        if (s.vibrationV2) f2 |= 0x04;
        c[MOTOR_RIGHT] = s.rumbleRight;
        c[MOTOR_LEFT] = s.rumbleLeft;
    }
    if (s.ownTriggers) {
        f0 |= 0x04 | 0x08;  // right + left trigger effect valid
        TriggerEffect r = s.right.isSafe() ? s.right : TriggerEffect::Off();
        TriggerEffect l = s.left.isSafe() ? s.left : TriggerEffect::Off();
        std::memcpy(c + TRIGGER_R, r.bytes.data(), 11);
        std::memcpy(c + TRIGGER_L, l.bytes.data(), 11);
    }
    if (s.ownSpeakerRouting) {
        // Route source R channel to internal speaker, mute headphone sink (path 3),
        // set speaker volume and +6 dB preamp. Mirrors the Linux driver behaviour.
        f0 |= 0x80 | 0x20;
        c[AUDIO_CTRL] = uint8_t(0x3 << 4);
        c[SP_VOL] = s.speakerVolume;
        f1 |= 0x80;
        c[AUDIO_CTRL2] = 0x2;
    }
    if (s.ownLightbar) {
        f1 |= 0x04;
        c[RED] = s.r;
        c[GREEN] = s.g;
        c[BLUE] = s.b;
    }
    if (s.ownPlayerLeds) {
        f1 |= 0x10;
        c[PLAYER_LEDS] = s.playerLeds;
        c[LED_BRIGHT] = s.ledBrightness;
    }
    if (s.ownLightbar) {   // mic LED only when we own the lights (never fight a game's LED)
        f1 |= 0x01;
        c[MUTE_LED] = s.muteLed ? 1 : 0;
    }

    c[FLAG0] = f0;
    c[FLAG1] = f1;
    c[FLAG2] = f2;
}

std::vector<uint8_t> buildOutputReport(const OutputState& s, Transport t, size_t reportLength, uint8_t& btSeq) {
    if (t == Transport::Bluetooth) {
        if (reportLength < 78) reportLength = 78;
        std::vector<uint8_t> r(reportLength, 0);
        r[0] = 0x31;
        r[1] = uint8_t((btSeq & 0x0F) << 4);
        r[2] = 0x10;
        btSeq = uint8_t((btSeq + 1) & 0x0F);
        fillCommon(s, &r[3]);
        uint32_t crc = dsCrc(0xA2, r.data(), 74);
        r[74] = uint8_t(crc);
        r[75] = uint8_t(crc >> 8);
        r[76] = uint8_t(crc >> 16);
        r[77] = uint8_t(crc >> 24);
        return r;
    }
    if (reportLength < 48) reportLength = 48;
    std::vector<uint8_t> r(reportLength, 0);
    r[0] = 0x02;
    fillCommon(s, &r[1]);
    return r;
}

bool parseInputReport(const uint8_t* d, size_t len, Transport t, InputState& out) {
    const uint8_t* p = nullptr;
    if (t == Transport::Usb && len >= 64 && d[0] == 0x01) p = d + 1;
    else if (t == Transport::Bluetooth && len >= 78 && d[0] == 0x31) p = d + 2;
    else if (t == Transport::Bluetooth && len >= 10 && d[0] == 0x01) {
        // Simple BT mode (before the full-report switch): sticks/buttons/triggers only.
        out.lx = d[1]; out.ly = d[2]; out.rx = d[3]; out.ry = d[4];
        out.buttons = uint32_t(d[5]) | (uint32_t(d[6]) << 8) | (uint32_t(d[7]) << 16);
        out.l2 = d[8]; out.r2 = d[9];
        out.valid = true;
        return true;
    }
    if (!p) return false;
    out.lx = p[0]; out.ly = p[1]; out.rx = p[2]; out.ry = p[3];
    out.l2 = p[4]; out.r2 = p[5];
    out.buttons = uint32_t(p[7]) | (uint32_t(p[8]) << 8) | (uint32_t(p[9]) << 16) | (uint32_t(p[10]) << 24);
    // Trigger effect status bytes (firmware feedback) at common offsets 41/42.
    out.triggerFeedbackR = p[41];
    out.triggerFeedbackL = p[42];
    uint8_t status0 = p[52];
    uint8_t status1 = p[53];
    int level = status0 & 0x0F;
    int chargeState = (status0 >> 4) & 0x0F;
    out.charging = chargeState == 0x1;
    switch (chargeState) {
        case 0x0: out.batteryState = InputState::Discharging; break;
        case 0x1: out.batteryState = InputState::Charging; break;
        case 0x2: out.batteryState = InputState::Full; level = 10; break;
        case 0xA: case 0xB: out.batteryState = InputState::TemperatureFault; level = 0; break;
        default: out.batteryState = InputState::ChargeError; level = 0; break;
    }
    out.battery = uint8_t(std::min(100, level * 10 + 5));
    if (out.batteryState == InputState::Full) out.battery = 100;
    out.headphones = (status1 & 0x01) != 0;
    out.micConnected = (status1 & 0x02) != 0;
    out.valid = true;
    return true;
}

} // namespace sf

namespace sf {

bool parseFirmwareInfo(const uint8_t* d, size_t len, FirmwareInfo& f) {
    if (len < 46 || d[0] != 0x20) return false;
    std::memcpy(f.buildDate, d + 1, 11);
    std::memcpy(f.buildTime, d + 12, 8);
    f.hardware = uint32_t(d[24]) | (uint32_t(d[25]) << 8) | (uint32_t(d[26]) << 16) | (uint32_t(d[27]) << 24);
    f.firmware = uint32_t(d[28]) | (uint32_t(d[29]) << 8) | (uint32_t(d[30]) << 16) | (uint32_t(d[31]) << 24);
    f.updateVersion = uint16_t(d[44] | (d[45] << 8));
    f.valid = true;
    return true;
}

const char* batteryStateName(InputState::Battery b) {
    switch (b) {
        case InputState::Charging: return "charging";
        case InputState::Full: return "fully charged";
        case InputState::TemperatureFault: return "battery temperature/voltage fault";
        case InputState::ChargeError: return "charging error";
        default: return "on battery";
    }
}

} // namespace sf
