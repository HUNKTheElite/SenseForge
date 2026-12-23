// SenseForge - the genre-level feedback engine.
//
// Reads the universal GameContext and produces haptic synthesis, adaptive
// trigger effects, lightbar/player-LED state and speaker cues. It contains the
// reusable systems (vehicle, weapon, locomotion, environment, vitals, lights);
// adapters never talk to the controller directly.
#pragma once
#include "game_state.h"
#include "haptic_synth.h"
#include "dualsense.h"
#include "profile.h"
#include "derive.h"
#include <string>

namespace sf {

struct EngineFrame {
    OutputState hid;
    Ownership own;
    PlayContext context = PlayContext::Unknown;
    ContinuousParams continuous;
};

class FeedbackEngine {
public:
    explicit FeedbackEngine(HapticSynth& synth);

    void setProfile(const Profile& p, bool usbAudio);
    const Profile& profile() const { return profile_; }
    void setUserGains(const ModuleGains& g) { user_ = g; }   // global multipliers from the UI
    void setTriggersEnabled(bool on) { triggersEnabled_ = on; }
    void reset();
    void testSpeaker();   // plays a short cue sequence at the current speaker volume

    EngineFrame update(GameContext& ctx, const InputState& in, double now, float dt);

    // Diagnostics
    std::string lastTriggerL, lastTriggerR;
    int eventsProcessed = 0;

private:
    float g(float profileGain, float userGain) const { return profileGain * userGain; }
    int ts(int strength) const;   // trigger strength scaled by gains
    void handleEvent(const GameEvent& e, const GameState& s, double now);
    void vehicle(const GameState& s, const InputState& in, float dt, EngineFrame& f, double now);
    void weapon(const GameState& s, const InputState& in, EngineFrame& f, double now);
    void locomotion(GameContext& ctx, float dt, EngineFrame& f, double now);
    void environment(const GameState& s, EngineFrame& f);
    void vitals(const GameState& s, float dt, EngineFrame& f, double now);
    void lights(const GameState& s, EngineFrame& f, double now);
    void speaker(SpeakerCue::Kind k, float amp, float delay = 0);
    void applySettings(EngineFrame& f) const;
    static bool isFunctional(EventType t);
    bool hapticOk(bool functional) const;
    void inputHaptics(const InputState& in);
    uint32_t prevButtons_ = 0;
    int prevL2Tick_ = 0, prevR2Tick_ = 0;
    bool haveInput_ = false, triggerActiveL_ = false, triggerActiveR_ = false;
    PlayContext decideContext(const GameContext& ctx, double now) const;

    HapticSynth& synth_;
    Profile profile_;
    ModuleGains user_;
    Ownership own_;
    bool usbAudio_ = true;
    bool triggersEnabled_ = true;

    VirtualDrivetrain drivetrain_;
    FootstepCadence cadence_;
    int prevGear_ = -100;
    bool prevAirborne_ = false;
    double airborneSince_ = 0;
    float prevSusp_[4] = {-1, -1, -1, -1};
    double rumbleStripTimer_ = 0;
    double shiftCutUntil_ = 0;
    double lastShot_ = -10;
    double lastCombat_ = -100;
    double reloadUntil_ = 0;
    bool prevInWater_ = false;
    double strokeTimer_ = 0;
    double heartTimer_ = 0;
    int prevWanted_ = 0;
    bool prevR2Pressed_ = false;
    bool prevDead_ = false;
    bool prevVehicleActive_ = false;
};

} // namespace sf
