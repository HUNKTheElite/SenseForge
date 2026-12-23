// SenseForge - scripted gameplay scenarios. They drive the full pipeline with
// synthetic telemetry: the app's "Test" buttons use them, and the offline
// simulator renders them to WAV for verification without hardware.
#pragma once
#include "game_state.h"
#include <string>
#include <vector>
#include <cstdint>

namespace sf {

class ScenarioPlayer {
public:
    static std::vector<std::string> names();   // drive, offroad, combat, onfoot, weather, vitals, flight
    bool start(const std::string& name);
    void stop() { active_ = false; }
    bool active() const { return active_; }
    const std::string& current() const { return name_; }
    double duration() const;
    double progress() const { return duration() > 0 ? t_ / duration() : 0; }
    // Advances the scenario, writes state + events into ctx. Returns false when finished.
    bool step(GameContext& ctx, float dt);
private:
    bool active_ = false;
    std::string name_;
    double t_ = 0;
    int ammo_ = 12;
    float speed_ = 0;
    uint32_t rng_ = 12345;
    double nextShot_ = 0;
};

// Converts the haptic actuator signal into the two classic rumble motors, for
// Bluetooth connections where Windows cannot reach the HD haptic channels.
class RumbleFallback {
public:
    void process(const float* L, const float* R, int n, int sampleRate);
    uint8_t heavy() const { return heavy_; }
    uint8_t light() const { return light_; }
private:
    float lpL_ = 0, lpR_ = 0, envHeavy_ = 0, envLight_ = 0;
    uint8_t heavy_ = 0, light_ = 0;
};

} // namespace sf
