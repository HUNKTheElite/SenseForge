// SenseForge - game adapters. Each turns one game's data source into the
// universal GameContext. Parsers are pure functions (unit-tested on any OS);
// the adapter classes own the transport (UDP socket / audio feed).
#pragma once
#include "../core/game_state.h"
#include "../core/derive.h"
#include "../core/profile.h"
#include "../core/audio_haptics.h"
#include <cstdint>
#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <mutex>

namespace sf {

class UdpReceiver {
public:
    ~UdpReceiver();
    bool open(uint16_t port);     // binds 127.0.0.1:port, non-blocking
    void close();
    int recv(uint8_t* buf, int cap);   // >0 bytes, 0 nothing pending, <0 error
    bool isOpen() const { return sock_ >= 0; }
private:
    long long sock_ = -1;
};

class GameAdapter {
public:
    virtual ~GameAdapter() = default;
    virtual const char* name() const = 0;
    virtual bool start(const Profile& p) = 0;
    virtual void stop() {}
    // Called by the engine thread at its tick rate.
    virtual void poll(GameContext& ctx, double now, float dt) = 0;
    virtual std::string status() const { return {}; }
};

std::unique_ptr<GameAdapter> makeAdapter(const std::string& kind);

// ---------------- BeamNG / LFS OutGauge ----------------
struct OutGauge {
    uint32_t time; char car[4]; uint16_t flags; uint8_t gear, plid;
    float speed, rpm, turbo, engTemp, fuel, oilPressure, oilTemp;
    uint32_t dashLights, showLights;
    float throttle, brake, clutch;
    char display1[16], display2[16];
};
bool parseOutGauge(const uint8_t* d, size_t len, OutGauge& out);
class OutGaugeTranslator {
public:
    void apply(const OutGauge& g, GameContext& ctx, float dt);
private:
    ImpactDetector impacts_;
    float prevSpeed_ = -1;
    float maxRpmSeen_ = 3000;
};

// ---------------- Forza "Data Out" (Motorsport sled/dash, Horizon 4/5) ----------------
struct ForzaData {
    bool raceOn = false;
    float maxRpm = 0, idleRpm = 0, rpm = 0;
    float accel[3]{}, vel[3]{};
    float suspNorm[4]{}, slipRatio[4]{}, rumble[4]{}, puddle[4]{}, surfaceRumble[4]{}, combinedSlip[4]{};
    int32_t carClass = 0, drivetrain = 0, cylinders = 0;
    float speed = 0;
    uint8_t accelIn = 0, brakeIn = 0, clutch = 0, handbrake = 0, gear = 0;
    bool hasDash = false;
};
bool parseForza(const uint8_t* d, size_t len, ForzaData& out);
class ForzaTranslator {
public:
    void apply(const ForzaData& f, GameContext& ctx, float dt);
private:
    ImpactDetector impacts_;
};

// ---------------- EA SPORTS F1 (22-25) official UDP telemetry ----------------
struct F1Data {
    int packetId = -1;
    int format = 0;
    int player = 0;
    // telemetry (id 6)
    float speedKmh = 0, throttle = 0, brake = 0;
    int gear = 0, rpm = 0, revPercent = 0;
    uint8_t surface[4] = {0, 0, 0, 0};   // RL RR FL FR
    // motion (id 0)
    float gLat = 0, gLong = 0, gVert = 0;
    // status (id 7)
    int maxRpm = 0, idleRpm = 0, maxGears = 0, tc = 0, abs = 0;
    // event (id 3)
    char event[5] = {};
    int collA = -1, collB = -1;
};
bool parseF1(const uint8_t* d, size_t len, F1Data& out);
Surface f1Surface(uint8_t t);
class F1Translator {
public:
    void apply(const F1Data& f, GameContext& ctx, float dt);
private:
    ImpactDetector impacts_;
    int maxRpm_ = 13000, idleRpm_ = 4000, maxGears_ = 8;
    bool init_ = false;
};

// ---------------- Assetto Corsa / ACC official shared memory ----------------
struct AcPhysics {
    int packetId = 0;
    float gas = 0, brake = 0;
    int gear = 0, rpm = 0;
    float speedKmh = 0;
    float accG[3] = {0, 0, 0};          // x lateral, y vertical, z longitudinal (g)
    float wheelSlip[4] = {0, 0, 0, 0};
    float suspensionTravel[4] = {0, 0, 0, 0};
    float tc = 0, abs = 0;
    int tyresOut = 0;
};
bool parseAcPhysics(const uint8_t* d, size_t len, AcPhysics& out);
class AcTranslator {
public:
    void apply(const AcPhysics& p, bool live, GameContext& ctx, float dt);
private:
    ImpactDetector impacts_;
    float maxSusp_ = 0.05f;
    int maxRpm_ = 3000;
};

// ---------------- Audio recognition fallback ----------------
// Works on any game: analyses the game's audio output, classifies moments
// (gunshots, explosions, impacts, footsteps, engine tone) and the overall
// play context, and produces a low-passed haptic feed.
class AudioAnalyzer {
public:
    explicit AudioAnalyzer(int sampleRate = 48000);
    void setBias(const std::string& genreBias) { bias_ = genreBias; }
    void setDialogueHaptics(bool on) { dialogue_ = on; }
    void setHapticSettings(const AudioHapticsSettings& s);
    // Interleaved stereo float frames.
    void process(const float* interleaved, int frames, int channels);
    // Moves recognised events and context into the game context.
    void drain(GameContext& ctx, double now);
    // Haptic feed (stereo actuators, analyser sample rate) from the audio-to-haptics chain.
    size_t takeHaptic(float* outL, float* outR, size_t max);
    float voiceDuck() const { return chain_.voiceDuck(); }
    float engineHz() const { return engineHz_; }
    float level() const { return slowLevel_; }
    std::string status() const;
    int counts[int(EventType::Count)] = {};
private:
    struct OnePole { float a = 0, y = 0; void set(float sr, float hz); float lp(float x) { y += a * (x - y); return y; } };
    void analyseBlock();
    int sr_;
    std::string bias_ = "auto";
    bool dialogue_ = false;
    OnePole low1_, low2_, midHp_, midLp_, hi_, voiceHp_, voiceLp_;
    AudioHapticsChain chain_;
    std::vector<float> chL_, chR_;
    std::vector<float> block_, blockLow_;
    size_t blockFill_ = 0, lowW_ = 0;
    bool lowFull_ = false;
    float fastLevel_ = 0, slowLevel_ = 0, lowE_ = 0, midE_ = 0, hiE_ = 0;
    float noiseFloor_ = 1e-4f;
    float voiceEnv_ = 0, carrier_ = 0;
    int holdoff_ = 0;
    double blocksSeen_ = 0;
    float engineHz_ = 0, engineConf_ = 0;
    double lastShot_ = -100, lastEngine_ = -100;
    double t_ = 0;
    std::mutex mu_;
    std::vector<GameEvent> pending_;
    std::vector<float> hapticL_, hapticR_;
    std::vector<double> stepTimes_;
    float combatScore_ = 0, driveScore_ = 0;
};

} // namespace sf
