// SenseForge - universal gameplay model.
//
// Every adapter (dedicated telemetry, mod plugin, audio recognition) translates
// its game into this one vocabulary. Feedback modules only ever read this, so a
// vehicle system written for GTA V drives BeamNG or Forza unchanged.
//
// Two kinds of information:
//   * GameState  - continuous channels, refreshed by the adapter every update.
//                  Fields an adapter cannot supply stay at their "unknown" value
//                  and the engine synthesises a substitute (e.g. virtual RPM).
//   * GameEvent  - discrete moments (shot, impact, footstep, gear change...).
#pragma once
#include <cstdint>
#include <vector>
#include <string>

namespace sf {

enum class Surface : uint8_t {
    Unknown, Tarmac, Concrete, Gravel, Dirt, Mud, Grass, Sand, Snow, Ice, Wood, Metal,
    Water, Rock, Carpet, Tile, Glass, RumbleStrip, Count
};
const char* surfaceName(Surface s);

enum class VehicleKind : uint8_t { None, Car, Sports, Muscle, Heavy, Offroad, Motorcycle, Bicycle, Boat, Helicopter, Plane, Count };
const char* vehicleKindName(VehicleKind k);

enum class WeaponClass : uint8_t {
    None, Unarmed, Melee, Pistol, HeavyPistol, SMG, Rifle, MachineGun, Shotgun, Sniper, Launcher,
    Thrown, Bow, Electric, Minigun, Count
};
const char* weaponClassName(WeaponClass c);

enum class Locomotion : uint8_t { Idle, Walk, Run, Sprint, Swim, SwimUnderwater, Climb, Fall, Ragdoll, Jump };

enum class Character : uint8_t { Generic, Protagonist1, Protagonist2, Protagonist3 };

struct VehicleState {
    bool active = false;
    VehicleKind kind = VehicleKind::None;
    float speed = 0;            // m/s
    float topSpeed = 60;        // m/s, adapter estimate (used for load calculations)
    float rpmNorm = -1;         // 0..1 idle->redline, -1 unknown
    float rpm = -1;             // absolute rpm if known
    float maxRpm = 7000;
    int gear = -100;            // -1 reverse, 0 neutral, 1..n; -100 unknown
    int gearCount = 0;
    float throttle = 0;         // 0..1
    float brake = 0;            // 0..1
    float handbrake = 0;
    float accelLocal[3] = {0, 0, 0};   // m/s^2  x=right, y=forward, z=up (optional)
    bool accelValid = false;
    float suspension[4] = {-1, -1, -1, -1};  // normalised travel per wheel FL FR RL RR, -1 unknown
    float surfaceRumble = -1;  // 0..1 game-provided road texture, -1 unknown
    float wheelSlip = 0;       // 0..1 combined slip / traction loss
    float puddle = 0;          // 0..1
    bool onRumbleStrip = false;
    Surface surface = Surface::Unknown;
    bool airborne = false;
    bool engineRunning = true;
    float engineHealth = 1;    // 0..1
    bool absActive = false;
    bool tcActive = false;
    bool burnout = false;
    int cylinders = 0;         // 0 unknown
};

struct OnFootState {
    bool active = false;
    Locomotion loco = Locomotion::Idle;
    float speed = 0;
    Surface surface = Surface::Unknown;
    bool inCover = false;
    bool footstepsProvided = false;  // adapter emits Footstep events itself
};

struct WeaponState {
    WeaponClass cls = WeaponClass::None;
    uint32_t id = 0;
    int ammoInClip = -1;   // -1 unknown
    int clipSize = -1;
    bool aiming = false;
    bool shooting = false;
    bool reloading = false;
    bool automatic = false;
};

struct VitalsState {
    float health = 1;    // 0..1
    float armor = 0;     // 0..1
    float stamina = 1;   // 0..1
    bool dead = false;
    int wanted = 0;      // 0..5 "threat level" (police / alert state)
    Character character = Character::Generic;
};

struct EnvironmentState {
    float rain = 0, snow = 0, wind = 0;   // 0..1
    bool underwater = false;
    bool inWater = false;
    float hour = 12;
    bool paused = false;    // menus / cutscenes -> feedback muted
};

struct GameState {
    VehicleState vehicle;
    OnFootState foot;
    WeaponState weapon;
    VitalsState vitals;
    EnvironmentState env;
};

enum class EventType : uint8_t {
    Impact,        // a=magnitude 0..1, x/y=direction in local frame (x right, y forward)
    Shot,          // weapon cls in 'weapon'
    DryFire,
    ReloadStart, ReloadEnd,
    GearShift,     // i0=from, i1=to
    Footstep,      // surface, a=intensity, i0=0 left/1 right
    Landing,       // a=intensity
    Explosion,     // a=intensity, x=pan
    DamageTaken,   // a=amount 0..1, x=pan
    WaterEntry,
    Thunder,       // a=intensity
    SwimStroke,
    WeaponSwitch,
    WantedUp,
    Death,
    MeleeHit,
    Count
};
const char* eventName(EventType t);

struct GameEvent {
    EventType type;
    float a = 0, x = 0, y = 0;
    int i0 = 0, i1 = 0;
    Surface surface = Surface::Unknown;
    WeaponClass weapon = WeaponClass::None;
    float confidence = 1;   // <1 for recognised (audio/visual) events
};

enum class PlayContext : uint8_t { Unknown, Driving, OnFoot, Combat, Swimming, Flying, Menu };
const char* contextName(PlayContext c);

struct GameContext {
    GameState state;
    std::vector<GameEvent> events;   // drained by the engine every update
    PlayContext context = PlayContext::Unknown;
    double lastTelemetry = -1;       // engine clock time of last adapter data
    bool telemetryLive = false;
    std::string source;              // adapter description

    void push(const GameEvent& e) { events.push_back(e); }
};

} // namespace sf
