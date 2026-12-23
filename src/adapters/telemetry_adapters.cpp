// UDP transport, BeamNG/LFS OutGauge and Forza Data Out adapters.
#include "adapters.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef int socklen_t;
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace sf {

namespace {
float clamp01(float v) { return std::max(0.0f, std::min(1.0f, v)); }
template <class T> T rd(const uint8_t* d, size_t off) { T v; std::memcpy(&v, d + off, sizeof(T)); return v; }
} // namespace

// ---------------------------------------------------------------- UDP
UdpReceiver::~UdpReceiver() { close(); }

bool UdpReceiver::open(uint16_t port) {
    close();
#ifdef _WIN32
    static bool wsa = [] { WSADATA w; return WSAStartup(MAKEWORD(2, 2), &w) == 0; }();
    if (!wsa) return false;
    SOCKET s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return false;
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
#else
    int s = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return false;
    fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
#endif
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // local machine only
    if (::bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
#ifdef _WIN32
        closesocket(s);
#else
        ::close(s);
#endif
        return false;
    }
    sock_ = (long long)s;
    return true;
}

void UdpReceiver::close() {
    if (sock_ < 0) return;
#ifdef _WIN32
    closesocket(SOCKET(sock_));
#else
    ::close(int(sock_));
#endif
    sock_ = -1;
}

int UdpReceiver::recv(uint8_t* buf, int cap) {
    if (sock_ < 0) return -1;
#ifdef _WIN32
    int n = ::recv(SOCKET(sock_), reinterpret_cast<char*>(buf), cap, 0);
    if (n == SOCKET_ERROR) return WSAGetLastError() == WSAEWOULDBLOCK ? 0 : (WSAGetLastError() == WSAEMSGSIZE ? 0 : -1);
#else
    int n = int(::recv(int(sock_), buf, size_t(cap), 0));
    if (n < 0) return 0;
#endif
    return n;
}

// ---------------------------------------------------------------- OutGauge
bool parseOutGauge(const uint8_t* d, size_t len, OutGauge& g) {
    if (len != 92 && len != 96) return false;
    g.time = rd<uint32_t>(d, 0);
    std::memcpy(g.car, d + 4, 4);
    g.flags = rd<uint16_t>(d, 8);
    g.gear = d[10];
    g.plid = d[11];
    g.speed = rd<float>(d, 12);
    g.rpm = rd<float>(d, 16);
    g.turbo = rd<float>(d, 20);
    g.engTemp = rd<float>(d, 24);
    g.fuel = rd<float>(d, 28);
    g.oilPressure = rd<float>(d, 32);
    g.oilTemp = rd<float>(d, 36);
    g.dashLights = rd<uint32_t>(d, 40);
    g.showLights = rd<uint32_t>(d, 44);
    g.throttle = rd<float>(d, 48);
    g.brake = rd<float>(d, 52);
    g.clutch = rd<float>(d, 56);
    std::memcpy(g.display1, d + 60, 16);
    std::memcpy(g.display2, d + 76, 16);
    return std::isfinite(g.speed) && std::isfinite(g.rpm);
}

void OutGaugeTranslator::apply(const OutGauge& g, GameContext& ctx, float dt) {
    constexpr uint32_t DL_HANDBRAKE = 1u << 2, DL_TC = 1u << 4, DL_ABS = 1u << 10;
    VehicleState& v = ctx.state.vehicle;
    v.active = true;
    v.kind = VehicleKind::Car;
    v.speed = g.speed;
    v.topSpeed = 60;
    maxRpmSeen_ = std::max(maxRpmSeen_, g.rpm * 1.05f);
    v.rpm = g.rpm;
    v.maxRpm = maxRpmSeen_;
    v.rpmNorm = clamp01((g.rpm - 800.0f) / std::max(1000.0f, maxRpmSeen_ - 800.0f));
    v.gear = g.gear == 0 ? -1 : int(g.gear) - 1;    // OutGauge: 0=R, 1=N, 2=first
    v.throttle = clamp01(g.throttle);
    v.brake = clamp01(g.brake);
    bool active = g.showLights & g.dashLights;
    v.absActive = (g.showLights & DL_ABS) && (g.dashLights & DL_ABS);
    v.tcActive = (g.showLights & DL_TC) && (g.dashLights & DL_TC);
    v.handbrake = ((g.showLights & DL_HANDBRAKE) && (g.dashLights & DL_HANDBRAKE)) ? 1.0f : 0.0f;
    (void)active;
    v.engineRunning = g.rpm > 200;
    ctx.state.foot.active = false;
    // OutGauge has no acceleration vector: detect crashes from speed loss.
    if (prevSpeed_ >= 0 && dt > 0) {
        float decel = (prevSpeed_ - g.speed) / dt;
        GameEvent hit{EventType::Impact};
        if (impacts_.feedAccel(0, -decel * (decel > 0 ? 1.0f : 0.0f), 0, hit)) {
            hit.x = 0;
            hit.y = 1;   // assume frontal
            ctx.push(hit);
        }
    }
    prevSpeed_ = g.speed;
    ctx.telemetryLive = true;
    ctx.source = "OutGauge telemetry";
}

// ---------------------------------------------------------------- Forza
bool parseForza(const uint8_t* d, size_t len, ForzaData& f) {
    if (len < 232) return false;
    f.raceOn = rd<int32_t>(d, 0) != 0;
    f.maxRpm = rd<float>(d, 8);
    f.idleRpm = rd<float>(d, 12);
    f.rpm = rd<float>(d, 16);
    for (int i = 0; i < 3; ++i) { f.accel[i] = rd<float>(d, 20 + 4 * i); f.vel[i] = rd<float>(d, 32 + 4 * i); }
    for (int w = 0; w < 4; ++w) {
        f.suspNorm[w] = rd<float>(d, 68 + 4 * w);
        f.slipRatio[w] = rd<float>(d, 84 + 4 * w);
        f.rumble[w] = float(rd<int32_t>(d, 116 + 4 * w));
        f.puddle[w] = rd<float>(d, 132 + 4 * w);
        f.surfaceRumble[w] = rd<float>(d, 148 + 4 * w);
        f.combinedSlip[w] = rd<float>(d, 180 + 4 * w);
    }
    f.carClass = rd<int32_t>(d, 216);
    f.drivetrain = rd<int32_t>(d, 224);
    f.cylinders = rd<int32_t>(d, 228);
    f.hasDash = false;
    size_t base = 0;
    if (len == 324) base = 12;              // Horizon 4/5: 12 extra bytes after the sled block
    else if (len == 311 || len == 331) base = 0;   // Motorsport 7 / Motorsport (2023)
    else return true;                        // sled only
    f.speed = rd<float>(d, 244 + base);
    f.accelIn = d[303 + base];
    f.brakeIn = d[304 + base];
    f.clutch = d[305 + base];
    f.handbrake = d[306 + base];
    f.gear = d[307 + base];
    f.hasDash = true;
    return true;
}

void ForzaTranslator::apply(const ForzaData& f, GameContext& ctx, float dt) {
    (void)dt;
    VehicleState& v = ctx.state.vehicle;
    if (!f.raceOn) {   // menus / paused
        ctx.state.env.paused = true;
        v.active = false;
        ctx.telemetryLive = true;
        return;
    }
    ctx.state.env.paused = false;
    v.active = true;
    v.kind = f.carClass >= 4 ? VehicleKind::Sports : VehicleKind::Car;
    v.topSpeed = f.carClass >= 4 ? 80 : 60;
    float speed = f.hasDash ? f.speed : std::sqrt(f.vel[0] * f.vel[0] + f.vel[1] * f.vel[1] + f.vel[2] * f.vel[2]);
    v.speed = f.vel[2] < -0.5f ? -speed : speed;
    v.rpm = f.rpm;
    v.maxRpm = std::max(1000.0f, f.maxRpm);
    v.rpmNorm = clamp01((f.rpm - f.idleRpm) / std::max(500.0f, f.maxRpm - f.idleRpm));
    v.cylinders = f.cylinders;
    if (f.hasDash) {
        v.gear = f.gear == 0 ? -1 : f.gear;
        v.throttle = f.accelIn / 255.0f;
        v.brake = f.brakeIn / 255.0f;
        v.handbrake = f.handbrake / 255.0f;
    }
    // Forza frame: x right, y up, z forward -> ours: x right, y forward, z up.
    v.accelLocal[0] = f.accel[0];
    v.accelLocal[1] = f.accel[2];
    v.accelLocal[2] = f.accel[1];
    v.accelValid = true;
    float rumbleSum = 0, puddle = 0, slip = 0;
    bool strip = false;
    for (int w = 0; w < 4; ++w) {
        v.suspension[w] = clamp01(f.suspNorm[w]);
        rumbleSum += f.surfaceRumble[w];
        puddle += f.puddle[w];
        slip = std::max(slip, std::fabs(f.combinedSlip[w]));
        strip |= f.rumble[w] != 0;
    }
    v.surfaceRumble = clamp01(rumbleSum / 4.0f);
    v.puddle = clamp01(puddle / 4.0f);
    v.wheelSlip = clamp01((slip - 0.5f) / 1.5f);   // combined slip > ~1 = sliding
    v.onRumbleStrip = strip;
    v.airborne = v.suspension[0] < 0.02f && v.suspension[1] < 0.02f && v.suspension[2] < 0.02f && v.suspension[3] < 0.02f;
    v.absActive = v.brake > 0.8f && slip > 1.0f && std::fabs(v.speed) > 5;
    v.engineRunning = f.rpm > 100;
    GameEvent hit{EventType::Impact};
    if (impacts_.feedAccel(v.accelLocal[0], v.accelLocal[1], v.accelLocal[2], hit)) ctx.push(hit);
    ctx.telemetryLive = true;
    ctx.source = "Forza Data Out";
}

// ---------------------------------------------------------------- F1
Surface f1Surface(uint8_t t) {
    switch (t) {
        case 0: return Surface::Tarmac;   case 1: return Surface::RumbleStrip; case 2: return Surface::Concrete;
        case 3: return Surface::Rock;     case 4: return Surface::Gravel;      case 5: return Surface::Mud;
        case 6: return Surface::Sand;     case 7: return Surface::Grass;       case 8: return Surface::Water;
        case 9: return Surface::Rock;     case 10: return Surface::Metal;      case 11: return Surface::RumbleStrip;
        default: return Surface::Unknown;
    }
}

bool parseF1(const uint8_t* d, size_t len, F1Data& f) {
    if (len < 24) return false;
    f.format = rd<uint16_t>(d, 0);
    size_t hdr;
    if (f.format >= 2023 && f.format <= 2030) {
        if (len < 29) return false;
        f.packetId = d[6];
        f.player = d[27];
        hdr = 29;
    } else if (f.format == 2022) {
        f.packetId = d[5];
        f.player = d[22];
        hdr = 24;
    } else {
        return false;
    }
    if (f.player >= 22) return false;
    const size_t car = 60;
    switch (f.packetId) {
        case 0: {   // motion
            size_t o = hdr + size_t(f.player) * car;
            if (len < o + car) return false;
            f.gLat = rd<float>(d, o + 36);
            f.gLong = rd<float>(d, o + 40);
            f.gVert = rd<float>(d, o + 44);
            return true;
        }
        case 3: {   // event
            if (len < hdr + 6) return false;
            std::memcpy(f.event, d + hdr, 4);
            f.event[4] = 0;
            if (std::strcmp(f.event, "COLL") == 0) { f.collA = d[hdr + 4]; f.collB = d[hdr + 5]; }
            return true;
        }
        case 6: {   // car telemetry
            size_t o = hdr + size_t(f.player) * car;
            if (len < o + car) return false;
            f.speedKmh = rd<uint16_t>(d, o);
            f.throttle = rd<float>(d, o + 2);
            f.brake = rd<float>(d, o + 10);
            f.gear = int8_t(d[o + 15]);
            f.rpm = rd<uint16_t>(d, o + 16);
            f.revPercent = d[o + 19];
            for (int w = 0; w < 4; ++w) f.surface[w] = d[o + 56 + size_t(w)];
            return true;
        }
        case 7: {   // car status
            size_t sz = f.format == 2022 ? 47 : 55;
            size_t o = hdr + size_t(f.player) * sz;
            if (len < o + 22) return false;
            f.tc = d[o];
            f.abs = d[o + 1];
            f.maxRpm = rd<uint16_t>(d, o + 17);
            f.idleRpm = rd<uint16_t>(d, o + 19);
            f.maxGears = d[o + 21];
            return true;
        }
        default:
            return true;   // other packet types are valid but unused
    }
}

void F1Translator::apply(const F1Data& f, GameContext& ctx, float dt) {
    (void)dt;
    VehicleState& v = ctx.state.vehicle;
    if (!init_) { impacts_.threshold = 75.0f; init_ = true; }   // F1 cars pull 5-6 g legitimately
    switch (f.packetId) {
        case 0: {
            GameEvent hit{EventType::Impact};
            if (impacts_.feedAccel(f.gLat * 9.81f, f.gLong * 9.81f, (f.gVert - 1.0f) * 9.81f * 0.5f, hit)) ctx.push(hit);
            v.accelLocal[0] = f.gLat * 9.81f;
            v.accelLocal[1] = f.gLong * 9.81f;
            v.accelLocal[2] = f.gVert * 9.81f;
            v.accelValid = true;
            break;
        }
        case 3:
            if (f.collA == f.player || f.collB == f.player) {
                GameEvent e{EventType::Impact};
                e.a = 0.8f;
                e.y = 1;
                ctx.push(e);
            }
            break;
        case 6: {
            v.active = true;
            v.kind = VehicleKind::Sports;
            v.topSpeed = 95;
            v.cylinders = 6;
            v.speed = f.speedKmh / 3.6f;
            v.throttle = f.throttle;
            v.brake = f.brake;
            v.gear = f.gear;              // -1 R, 0 N, 1..8
            v.gearCount = maxGears_;
            v.rpm = float(f.rpm);
            v.maxRpm = float(maxRpm_);
            v.rpmNorm = maxRpm_ > idleRpm_ ? std::max(0.0f, std::min(1.0f, float(f.rpm - idleRpm_) / float(maxRpm_ - idleRpm_)))
                                           : f.revPercent / 100.0f;
            bool strip = false;
            int counts[int(Surface::Count)] = {};
            for (int w = 0; w < 4; ++w) {
                Surface sfc = f1Surface(f.surface[w]);
                if (sfc == Surface::RumbleStrip) strip = true;
                else counts[int(sfc)]++;
            }
            int best = int(Surface::Tarmac);
            for (int i = 1; i < int(Surface::Count); ++i) if (counts[i] > counts[best]) best = i;
            v.surface = Surface(best);
            v.onRumbleStrip = strip;
            v.engineRunning = f.rpm > 500;
            ctx.state.foot.active = false;
            ctx.state.env.paused = false;
            break;
        }
        case 7:
            if (f.maxRpm > 1000) maxRpm_ = f.maxRpm;
            if (f.idleRpm > 0) idleRpm_ = f.idleRpm;
            if (f.maxGears > 0) maxGears_ = f.maxGears;
            v.tcActive = false;   // assist settings, not activity
            break;
        default: break;
    }
    ctx.telemetryLive = true;
    ctx.source = "F1 UDP telemetry";
}

// ---------------------------------------------------------------- Assetto Corsa / ACC
bool parseAcPhysics(const uint8_t* d, size_t len, AcPhysics& p) {
    if (len < 256) return false;
    p.packetId = rd<int32_t>(d, 0);
    p.gas = rd<float>(d, 4);
    p.brake = rd<float>(d, 8);
    p.gear = rd<int32_t>(d, 16);          // 0 = R, 1 = N, 2 = 1st
    p.rpm = rd<int32_t>(d, 20);
    p.speedKmh = rd<float>(d, 28);
    for (int i = 0; i < 3; ++i) p.accG[i] = rd<float>(d, 44 + 4 * size_t(i));
    for (int w = 0; w < 4; ++w) {
        p.wheelSlip[w] = rd<float>(d, 56 + 4 * size_t(w));
        p.suspensionTravel[w] = rd<float>(d, 184 + 4 * size_t(w));
    }
    p.tc = rd<float>(d, 204);
    p.tyresOut = rd<int32_t>(d, 244);
    p.abs = rd<float>(d, 252);
    return std::isfinite(p.speedKmh) && std::isfinite(p.gas);
}

void AcTranslator::apply(const AcPhysics& p, bool live, GameContext& ctx, float dt) {
    (void)dt;
    VehicleState& v = ctx.state.vehicle;
    ctx.state.env.paused = !live;
    v.active = live;
    if (!live) { ctx.telemetryLive = true; return; }
    v.kind = VehicleKind::Sports;
    v.topSpeed = 80;
    v.speed = p.speedKmh / 3.6f;
    v.throttle = clamp01(p.gas);
    v.brake = clamp01(p.brake);
    v.gear = p.gear == 0 ? -1 : p.gear - 1;
    maxRpm_ = std::max(maxRpm_, int(p.rpm * 1.03f));
    v.rpm = float(p.rpm);
    v.maxRpm = float(maxRpm_);
    v.rpmNorm = clamp01(float(p.rpm - 900) / float(std::max(1500, maxRpm_ - 900)));
    float slip = 0;
    for (int w = 0; w < 4; ++w) {
        maxSusp_ = std::max(maxSusp_, p.suspensionTravel[w]);
        v.suspension[w] = clamp01(p.suspensionTravel[w] / maxSusp_);
        slip = std::max(slip, std::fabs(p.wheelSlip[w]));
    }
    v.wheelSlip = clamp01((slip - 0.3f) / 2.0f);
    v.absActive = p.brake > 0.5f && p.abs > 0 && slip > 0.8f;
    v.tcActive = p.gas > 0.5f && p.tc > 0 && slip > 0.8f;
    v.surface = p.tyresOut >= 2 ? Surface::Grass : Surface::Tarmac;
    v.accelLocal[0] = p.accG[0] * 9.81f;
    v.accelLocal[1] = p.accG[2] * 9.81f;
    v.accelLocal[2] = p.accG[1] * 9.81f;
    v.accelValid = true;
    v.engineRunning = p.rpm > 200;
    impacts_.threshold = 45.0f;
    GameEvent hit{EventType::Impact};
    if (impacts_.feedAccel(v.accelLocal[0], v.accelLocal[1], v.accelLocal[2] * 0.3f, hit)) ctx.push(hit);
    ctx.state.foot.active = false;
    ctx.telemetryLive = true;
    ctx.source = "Assetto Corsa shared memory";
}

// ---------------------------------------------------------------- adapters
namespace {

class UdpAdapterBase : public GameAdapter {
public:
    bool start(const Profile& p) override {
        port_ = uint16_t(p.port > 0 ? p.port : defaultPort());
        overrides_ = p.surfaces;
        ok_ = rx_.open(port_);
        return ok_;
    }
    void stop() override { rx_.close(); }
    void poll(GameContext& ctx, double now, float dt) override {
        uint8_t buf[2048];
        int n;
        bool any = false;
        while ((n = rx_.recv(buf, sizeof buf)) > 0) {
            if (handle(buf, size_t(n), ctx, std::max(0.001f, float(now - lastPacket_)))) {
                lastPacket_ = now;
                ctx.lastTelemetry = now;
                ++packets_;
                any = true;
            }
        }
        (void)dt;
        if (!any && now - ctx.lastTelemetry > 1.5) {
            // Telemetry lost (game closed, plugin missing, menu): release everything.
            if (ctx.telemetryLive) ctx.state = GameState{};
            ctx.telemetryLive = false;
        }
        if (now - rateT_ > 1.0) { rate_ = packets_ / (now - rateT_); packets_ = 0; rateT_ = now; }
    }
    std::string status() const override {
        char b[128];
        std::snprintf(b, sizeof b, "%s on UDP %u: %s (%.0f packets/s)", name(), port_, ok_ ? "listening" : "port busy", rate_);
        return b;
    }
protected:
    virtual uint16_t defaultPort() const = 0;
    virtual bool handle(const uint8_t* d, size_t n, GameContext& ctx, float dt) = 0;
    std::map<std::string, std::string> overrides_;
private:
    UdpReceiver rx_;
    uint16_t port_ = 0;
    bool ok_ = false;
    double lastPacket_ = 0, rateT_ = 0, rate_ = 0;
    int packets_ = 0;
};

class OutGaugeAdapter : public UdpAdapterBase {
public:
    const char* name() const override { return "OutGauge"; }
protected:
    uint16_t defaultPort() const override { return 4444; }
    bool handle(const uint8_t* d, size_t n, GameContext& ctx, float dt) override {
        OutGauge g;
        if (!parseOutGauge(d, n, g)) return false;
        tr_.apply(g, ctx, dt);
        return true;
    }
    OutGaugeTranslator tr_;
};

class ForzaAdapter : public UdpAdapterBase {
public:
    const char* name() const override { return "Forza Data Out"; }
protected:
    uint16_t defaultPort() const override { return 5300; }
    bool handle(const uint8_t* d, size_t n, GameContext& ctx, float dt) override {
        ForzaData f;
        if (!parseForza(d, n, f)) return false;
        tr_.apply(f, ctx, dt);
        return true;
    }
    ForzaTranslator tr_;
};

class F1Adapter : public UdpAdapterBase {
public:
    const char* name() const override { return "F1 UDP telemetry"; }
protected:
    uint16_t defaultPort() const override { return 20777; }
    bool handle(const uint8_t* d, size_t n, GameContext& ctx, float dt) override {
        F1Data f;
        if (!parseF1(d, n, f)) return false;
        tr_.apply(f, ctx, dt);
        return true;
    }
    F1Translator tr_;
};

// Reads the telemetry pages Kunos publishes for dashboards and motion rigs
// ("Local\\acpmf_physics" / "acpmf_graphics"). Opening a named file mapping is
// read-only and does not touch the game process.
class AcSharedMemoryAdapter : public GameAdapter {
public:
    const char* name() const override { return "Assetto Corsa shared memory"; }
    bool start(const Profile&) override { return true; }
    void stop() override { close(); }
    ~AcSharedMemoryAdapter() override { close(); }
    void poll(GameContext& ctx, double now, float dt) override {
#ifdef _WIN32
        if (!phys_ && now - lastTry_ > 2.0) { lastTry_ = now; open(); }
        if (!phys_) { ctx.telemetryLive = false; return; }
        AcPhysics p;
        int status = graph_ ? *reinterpret_cast<const volatile int32_t*>(static_cast<const uint8_t*>(graph_) + 4) : 2;
        uint8_t buf[256];
        std::memcpy(buf, phys_, sizeof buf);
        if (parseAcPhysics(buf, sizeof buf, p)) {
            if (p.packetId != lastPacket_) { lastPacket_ = p.packetId; ctx.lastTelemetry = now; ++count_; }
            tr_.apply(p, status == 2, ctx, dt);
            if (now - ctx.lastTelemetry > 1.5) ctx.telemetryLive = false;
        }
        if (now - rateT_ > 1) { rate_ = count_ / (now - rateT_); count_ = 0; rateT_ = now; }
#else
        (void)ctx; (void)now; (void)dt;
#endif
    }
    std::string status() const override {
        char b[128];
        std::snprintf(b, sizeof b, "Assetto Corsa shared memory: %s (%.0f updates/s)", phys_ ? "connected" : "waiting for the game", rate_);
        return b;
    }
private:
    void open() {
#ifdef _WIN32
        hPhys_ = OpenFileMappingW(FILE_MAP_READ, FALSE, L"Local\\acpmf_physics");
        if (hPhys_) phys_ = MapViewOfFile(hPhys_, FILE_MAP_READ, 0, 0, 0);
        hGraph_ = OpenFileMappingW(FILE_MAP_READ, FALSE, L"Local\\acpmf_graphics");
        if (hGraph_) graph_ = MapViewOfFile(hGraph_, FILE_MAP_READ, 0, 0, 0);
#endif
    }
    void close() {
#ifdef _WIN32
        if (phys_) UnmapViewOfFile(phys_);
        if (graph_) UnmapViewOfFile(graph_);
        if (hPhys_) CloseHandle(hPhys_);
        if (hGraph_) CloseHandle(hGraph_);
        hPhys_ = hGraph_ = nullptr;
#endif
        phys_ = graph_ = nullptr;
    }
    AcTranslator tr_;
    const void* phys_ = nullptr;
    const void* graph_ = nullptr;
#ifdef _WIN32
    HANDLE hPhys_ = nullptr, hGraph_ = nullptr;
#endif
    double lastTry_ = -10, rateT_ = 0, rate_ = 0;
    int lastPacket_ = -1, count_ = 0;
};

} // namespace

std::unique_ptr<GameAdapter> makeAdapter(const std::string& kind) {
    if (kind == "f1") return std::make_unique<F1Adapter>();
    if (kind == "acshm" || kind == "assettocorsa") return std::make_unique<AcSharedMemoryAdapter>();
    if (kind == "outgauge" || kind == "beamng") return std::make_unique<OutGaugeAdapter>();
    if (kind == "forza") return std::make_unique<ForzaAdapter>();
    return nullptr;   // "audio"/"none": handled by the audio recognition path
}

} // namespace sf
