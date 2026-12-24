// SenseForge unit tests (portable; run on Linux in CI and on Windows).
#include "../src/core/controller_probe.h"
#include "../src/core/dualsense.h"
#include "../src/core/feedback_engine.h"
#include "../src/core/profile.h"
#include "../src/core/scenarios.h"
#include "../src/core/settings_menus.h"
#include "../src/adapters/adapters.h"
#include "../src/core/audio_haptics.h"
#include "../src/core/update_info.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace sf;

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static void testCrc() {
    const char* s = "123456789";
    CHECK(~crc32(reinterpret_cast<const uint8_t*>(s), 9) == 0xCBF43926u);   // standard CRC-32 check value
}

static void testReports() {
    OutputState st;
    st.left = TriggerEffect::Feedback(2, 5);
    st.right = TriggerEffect::Weapon(4, 6, 7);
    st.r = 10; st.g = 20; st.b = 30;
    st.playerLeds = 0x1F;
    uint8_t seq = 0;
    auto usb = buildOutputReport(st, Transport::Usb, 48, seq);
    CHECK(usb.size() == 48);
    CHECK(usb[0] == 0x02);
    CHECK((usb[1] & 0x0C) == 0x0C);           // both trigger valid bits
    CHECK((usb[2] & 0x04) != 0);              // lightbar valid
    CHECK(usb[1 + 10] == 0x25);               // right trigger = weapon mode
    CHECK(usb[1 + 21] == 0x21);               // left trigger = feedback mode
    CHECK(usb[1 + 44] == 10 && usb[1 + 45] == 20 && usb[1 + 46] == 30);
    CHECK(usb[1 + 43] == 0x1F);

    auto bt = buildOutputReport(st, Transport::Bluetooth, 78, seq);
    CHECK(bt.size() == 78 && bt[0] == 0x31 && bt[2] == 0x10);
    CHECK(seq == 1);
    uint32_t crc = dsCrc(0xA2, bt.data(), 74);
    uint32_t stored = uint32_t(bt[74]) | (uint32_t(bt[75]) << 8) | (uint32_t(bt[76]) << 16) | (uint32_t(bt[77]) << 24);
    CHECK(crc == stored);
    CHECK(bt[3 + 10] == 0x25);                // common block shifted by 3 on BT

    // Unowned features keep their valid flags clear.
    st.ownTriggers = false; st.ownLightbar = false;
    auto u2 = buildOutputReport(st, Transport::Usb, 48, seq);
    CHECK((u2[1] & 0x0C) == 0 && (u2[2] & 0x04) == 0);
}

static void testTriggers() {
    auto w = TriggerEffect::Weapon(4, 6, 7);
    CHECK(w.bytes[0] == 0x25 && w.bytes[1] == 0x50 && w.bytes[2] == 0x00 && w.bytes[3] == 6);
    auto f = TriggerEffect::Feedback(0, 8);
    CHECK(f.bytes[0] == 0x21 && f.bytes[1] == 0xFF && f.bytes[2] == 0x03);
    uint32_t forces = uint32_t(f.bytes[3]) | (uint32_t(f.bytes[4]) << 8) | (uint32_t(f.bytes[5]) << 16) | (uint32_t(f.bytes[6]) << 24);
    CHECK(forces == 0x3FFFFFFF);              // 10 zones x 3 bits of "7"
    auto v = TriggerEffect::Vibration(3, 5, 40);
    CHECK(v.bytes[0] == 0x26 && v.bytes[9] == 40 && v.isVibration());
    CHECK(TriggerEffect::Feedback(3, 0) == TriggerEffect::Off());
    auto half = TriggerEffect::Feedback(0, 8).scaled(0.5f);
    uint32_t hf = uint32_t(half.bytes[3]) | (uint32_t(half.bytes[4]) << 8);
    CHECK((hf & 7) == 3);                     // strength 8 -> 4 (stored as 3)
    CHECK(TriggerEffect::Weapon(4, 6, 8).scaled(0).mode() == 0x05);
    auto bow = TriggerEffect::Bow(1, 6, 5, 7);
    CHECK(bow.bytes[0] == 0x22 && bow.bytes[1] == 0x42 && bow.bytes[3] == ((4) | (6 << 3)));
}

static void testInputParse() {
    uint8_t usb[64] = {0x01, 10, 20, 30, 40, 50, 200};
    usb[1 + 52] = 0x07;   // battery level 7, discharging
    InputState in;
    CHECK(parseInputReport(usb, 64, Transport::Usb, in));
    CHECK(in.lx == 10 && in.l2 == 50 && in.r2 == 200 && in.battery == 75 && !in.charging);
}

static void testOutGaugeAndForza() {
    uint8_t og[96] = {};
    float spd = 20, rpm = 4500, thr = 0.7f;
    std::memcpy(og + 12, &spd, 4); std::memcpy(og + 16, &rpm, 4); std::memcpy(og + 48, &thr, 4);
    og[10] = 4;   // 3rd gear
    OutGauge g;
    CHECK(parseOutGauge(og, 96, g));
    GameContext ctx;
    OutGaugeTranslator ot;
    ot.apply(g, ctx, 0.016f);
    CHECK(ctx.state.vehicle.gear == 3 && std::fabs(ctx.state.vehicle.throttle - 0.7f) < 1e-5f);

    std::vector<uint8_t> fz(324, 0);
    int32_t on = 1;
    float maxr = 8000, idle = 900, cur = 6000, sp = 40;
    std::memcpy(&fz[0], &on, 4); std::memcpy(&fz[8], &maxr, 4); std::memcpy(&fz[12], &idle, 4); std::memcpy(&fz[16], &cur, 4);
    std::memcpy(&fz[256], &sp, 4);
    fz[307 + 12] = 5;      // gear
    fz[303 + 12] = 255;    // full throttle
    for (int w = 0; w < 4; ++w) { float s = 0.5f; std::memcpy(&fz[size_t(68 + 4 * w)], &s, 4); }
    ForzaData fd;
    CHECK(parseForza(fz.data(), fz.size(), fd));
    CHECK(fd.hasDash && fd.gear == 5 && std::fabs(fd.speed - 40) < 1e-4f);
    GameContext c2;
    ForzaTranslator ft;
    ft.apply(fd, c2, 0.016f);
    CHECK(c2.state.vehicle.active && c2.state.vehicle.gear == 5 && c2.state.vehicle.rpmNorm > 0.7f);
}

static void testProfilesAndMenus() {
    Profile p;
    std::string err;
    CHECK(parseProfile("[game]\nid=gta5\nname=GTA\nprocess=GTA5_Enhanced.exe, gta5.exe\nadapter=gta5\nnative_dualsense=triggers\n"
                       "mode=augment\ngenre=action\n[settings]\nmenu=spiderman2\ntrigger_intensity=weak\n"
                       "", p, &err));
    CHECK(p.processes.size() == 2 && p.processes[0] == "gta5_enhanced.exe");
    CHECK(p.native == NativeSupport::Triggers && p.mode == IntegrationMode::Augment);
    CHECK(std::fabs(p.gains.triggers - 0.5f) < 1e-5f);
    CHECK(p.settingsMenu == "spiderman2");
    Ownership o = p.ownership(true);
    CHECK(o.haptics && !o.triggers && !o.lightbar);       // native triggers + lightbar preserved
    p.takeoverTriggers = true;
    CHECK(p.ownership(true).triggers);
    CHECK(!p.ownership(false).haptics);                    // augment over BT: game owns rumble

    // PS5 parity: supply exactly what the PC version lacks.
    Profile par;
    CHECK(parseProfile("[game]\nid=x\nprocess=x.exe\nmode=parity\n[ps5]\nfeatures=triggers,haptics,lightbar\n[pc]\nnative=triggers,lightbar\n", par));
    Ownership po = par.ownership(true);
    CHECK(po.haptics && !po.triggers && !po.lightbar && !po.speaker);
    Profile fh;
    CHECK(parseProfile("[game]\nid=f\nprocess=f.exe\nmode=parity\n[ps5]\nfeatures=triggers,haptics\n[pc]\nnative=none\n", fh));
    CHECK(fh.ownership(true).triggers && fh.ownership(true).haptics && !fh.ownership(true).lightbar);
    Profile pas;
    CHECK(parseProfile("[game]\nid=p\nprocess=p.exe\nmode=passive\n", pas));
    Ownership pp = pas.ownership(true);
    CHECK(!pp.haptics && !pp.triggers && !pp.lightbar && !pp.speaker);
    CHECK(parseFeatures("all") == FeatAll && featureNames(FeatHaptics) == "haptics");

    // Speaker volume maps onto the controller's hardware volume range.
    {
        HapticSynth syn(48000);
        FeedbackEngine e(syn);
        Profile rp;
        e.setProfile(rp, true);
        ModuleGains ug;
        ug.speakerVolume = 1.0f;
        e.setUserGains(ug);
        GameContext c;
        InputState i;
        CHECK(e.update(c, i, 0, 0.01f).hid.speakerVolume == 0x64);
        ug.speakerVolume = 0.0f;
        e.setUserGains(ug);
        CHECK(e.update(c, i, 0, 0.01f).hid.speakerVolume == 0x3D);
    }
    OutputState quiet;
    quiet.ownTriggers = quiet.ownLightbar = quiet.ownPlayerLeds = false;
    uint8_t sq = 0;
    auto qr = buildOutputReport(quiet, Transport::Usb, 48, sq);
    CHECK(qr[1] == 0 && qr[2] == 0 && qr[1 + 38] == 0);   // no valid flags at all

    ModuleGains g;
    applyMenuValue(findSettingsMenu("ps5system")->options[2], 5, g);
    CHECK(std::fabs(g.speakerVolume - 0.5f) < 1e-5f);
    auto* sm = findSettingsMenu("spiderman2");
    CHECK(sm != nullptr);
    applyMenuValue(sm->options[0], 1, g);
    CHECK(g.vibration == VibrationMode::Functional);
    applyMenuValue(sm->options[1], 5, g);
    CHECK(std::fabs(g.master - 0.5f) < 1e-5f);
    auto* gt = findSettingsMenu("gt7");
    applyMenuValue(gt->options[1], 1, g);   // accelerator weak
    CHECK(std::fabs(g.rightTrigger - 0.55f) < 1e-5f);
    auto* g6 = findSettingsMenu("gta6");
    applyMenuValue(g6->options[1], 0, g);
    CHECK(!g.triggerVibration);
    CHECK(settingsMenus().size() >= 12);
    CHECK(findSettingsMenu("gta5ps5") && findSettingsMenu("cyberpunk"));
    CHECK(loadProfiles("profiles").size() >= 20);
    CHECK(genreTemplates().size() >= 8);
}

static double runScenario(const std::string& name, const ModuleGains& user, int* events = nullptr, std::string* lastR = nullptr) {
    HapticSynth synth(48000);
    FeedbackEngine eng(synth);
    Profile p;
    eng.setProfile(p, true);
    eng.setUserGains(user);
    ScenarioPlayer sp;
    sp.start(name);
    GameContext ctx;
    InputState in;
    std::vector<float> L(400), R(400);
    double e = 0;
    double t = 0;
    while (sp.step(ctx, 1.0f / 120)) {
        eng.update(ctx, in, t, 1.0f / 120);
        synth.render(L.data(), R.data(), 400);
        for (int i = 0; i < 400; ++i) { e += double(L[size_t(i)]) * L[size_t(i)]; if (!std::isfinite(L[size_t(i)])) return -1; }
        t += 1.0 / 120;
        if (lastR && t > 9 && t < 9.05) *lastR = eng.lastTriggerR;
    }
    if (events) *events = eng.eventsProcessed;
    return e;
}

static void testEngine() {
    ModuleGains user;
    int ev = 0;
    std::string r;
    double drive = runScenario("drive", user, &ev, &r);
    CHECK(drive > 1.0 && ev > 3);
    CHECK(r.rfind("feedback", 0) == 0 || r.rfind("vibration", 0) == 0);   // accelerator effect active
    double combat = runScenario("combat", user, &ev);
    CHECK(combat > 1.0 && ev > 20);
    for (auto& n : ScenarioPlayer::names()) CHECK(runScenario(n, user) >= 0);

    ModuleGains functional = user;
    functional.vibration = VibrationMode::Functional;
    double weatherFull = runScenario("weather", user), weatherFunc = runScenario("weather", functional);
    CHECK(weatherFunc < weatherFull * 0.2);   // rain/wind are experiential only
    ModuleGains off = user;
    off.vibration = VibrationMode::Off;
    CHECK(runScenario("drive", off) < 1e-6);
    ModuleGains noVib = user;
    noVib.triggerVibration = false;
    {
        HapticSynth s(48000);
        FeedbackEngine e2(s);
        Profile p;
        e2.setProfile(p, true);
        e2.setUserGains(noVib);
        GameContext ctx;
        ctx.state.vehicle.active = true;
        ctx.state.vehicle.burnout = true;   // would normally vibrate the accelerator
        ctx.state.vehicle.throttle = 1;
        ctx.state.vehicle.rpmNorm = 0.5f;
        ctx.state.vehicle.gear = 1;
        InputState in;
        auto f = e2.update(ctx, in, 0, 0.01f);
        CHECK(!f.hid.right.isVibration());
    }
}

static void testAudioAnalyzer() {
    AudioAnalyzer a(48000);
    std::vector<float> buf(48000 * 2 * 3, 0.0f);
    // 1 s silence, then sharp broadband bursts every 0.3 s (gunfire-like), plus noise floor.
    uint32_t rng = 1;
    auto rnd = [&] { rng = rng * 1664525u + 1013904223u; return float(int32_t(rng)) / 2147483648.0f; };
    for (int i = 0; i < 48000 * 3; ++i) {
        float x = rnd() * 0.002f;
        double t = i / 48000.0;
        double ph = std::fmod(t, 0.3);
        if (t > 1.0 && ph < 0.02) x += rnd() * 0.6f * float(std::exp(-ph / 0.006));
        buf[size_t(i) * 2] = buf[size_t(i) * 2 + 1] = x;
    }
    a.process(buf.data(), 48000 * 3, 2);
    CHECK(a.counts[int(EventType::Shot)] >= 4);
    GameContext ctx;
    a.drain(ctx, 3.0);
    CHECK(!ctx.events.empty());
    float hl[4800], hr[4800];
    CHECK(a.takeHaptic(hl, hr, 4800) == 4800);
}

static void testRumbleFallback() {
    RumbleFallback rf;
    std::vector<float> L(400), R(400);
    for (int i = 0; i < 400; ++i) L[size_t(i)] = R[size_t(i)] = 0.6f * float(std::sin(6.2831853 * 40 * i / 48000.0));
    rf.process(L.data(), R.data(), 400, 48000);
    CHECK(rf.heavy() > 60);
}

static void testNewEffectsAndInfo() {
    auto g = TriggerEffect::Galloping(2, 9, 1, 4, 6);
    CHECK(g.bytes[0] == 0x23 && g.bytes[1] == 0x04 && g.bytes[2] == 0x02 && g.bytes[3] == ((4) | (1 << 3)) && g.bytes[4] == 6);
    auto m = TriggerEffect::Machine(3, 9, 5, 2, 30, 4);
    CHECK(m.bytes[0] == 0x27 && m.bytes[3] == (5 | (2 << 3)) && m.bytes[4] == 30 && m.bytes[5] == 4);
    CHECK(m.isVibration() && !m.isResistance());
    CHECK((m.scaled(0.5f).bytes[3] & 7) == 3);
    TriggerEffect bad; bad.bytes[0] = 0xFC;
    CHECK(!bad.isSafe());
    OutputState st; st.right = bad;
    uint8_t seq = 0;
    auto r = buildOutputReport(st, Transport::Usb, 48, seq);
    CHECK(r[1 + 10] == 0x05);                 // debug mode replaced by Off

    uint8_t fw[64] = {0x20};
    std::memcpy(fw + 1, "Jun 10 2025", 11);
    fw[28] = 0x34; fw[29] = 0x12; fw[44] = 0x24; fw[45] = 0x02;
    FirmwareInfo fi;
    CHECK(parseFirmwareInfo(fw, 64, fi) && fi.firmware == 0x1234 && fi.updateVersion == 0x0224 && fi.supportsVibrationV2());

    uint8_t usb[64] = {0x01};
    usb[1 + 52] = 0x13;   // charging, level 3
    InputState in;
    parseInputReport(usb, 64, Transport::Usb, in);
    CHECK(in.batteryState == InputState::Charging && in.battery == 35);
    usb[1 + 52] = 0x2A;   // full
    parseInputReport(usb, 64, Transport::Usb, in);
    CHECK(in.batteryState == InputState::Full && in.battery == 100);
}

static void testF1AndAc() {
    std::vector<uint8_t> t(29 + 22 * 60 + 3, 0);
    uint16_t fmt = 2024; std::memcpy(&t[0], &fmt, 2);
    t[6] = 6;           // car telemetry
    t[27] = 2;          // player car index
    size_t o = 29 + 2 * 60;
    uint16_t spd = 216; std::memcpy(&t[o], &spd, 2);
    float thr = 1.0f; std::memcpy(&t[o + 2], &thr, 4);
    t[o + 15] = 5;
    uint16_t rpm = 11000; std::memcpy(&t[o + 16], &rpm, 2);
    t[o + 56] = 1; t[o + 57] = 0; t[o + 58] = 0; t[o + 59] = 0;   // one wheel on a kerb
    F1Data f;
    CHECK(parseF1(t.data(), t.size(), f) && f.packetId == 6 && f.gear == 5 && f.rpm == 11000);
    GameContext c;
    F1Translator tr;
    tr.apply(f, c, 0.016f);
    CHECK(c.state.vehicle.active && std::fabs(c.state.vehicle.speed - 60) < 0.01f && c.state.vehicle.onRumbleStrip);
    CHECK(f1Surface(4) == Surface::Gravel);

    std::vector<uint8_t> ev(29 + 6, 0);
    std::memcpy(&ev[0], &fmt, 2); ev[6] = 3; ev[27] = 2;
    std::memcpy(&ev[29], "COLL", 4); ev[33] = 7; ev[34] = 2;
    F1Data fe;
    CHECK(parseF1(ev.data(), ev.size(), fe) && fe.collB == 2);
    tr.apply(fe, c, 0.016f);
    bool hit = false;
    for (auto& e : c.events) hit |= e.type == EventType::Impact;
    CHECK(hit);

    std::vector<uint8_t> ac(800, 0);
    float gas = 0.8f, kmh = 144; int32_t gear = 4, arpm = 6500, out = 3;
    std::memcpy(&ac[4], &gas, 4); std::memcpy(&ac[16], &gear, 4); std::memcpy(&ac[20], &arpm, 4); std::memcpy(&ac[28], &kmh, 4);
    std::memcpy(&ac[244], &out, 4);
    AcPhysics ap;
    CHECK(parseAcPhysics(ac.data(), ac.size(), ap) && ap.gear == 4 && ap.rpm == 6500);
    GameContext c2;
    AcTranslator at;
    at.apply(ap, true, c2, 0.016f);
    CHECK(c2.state.vehicle.gear == 3 && std::fabs(c2.state.vehicle.speed - 40) < 0.01f && c2.state.vehicle.surface == Surface::Grass);
}

static double engineEnergy(float userPass, float userInput) {
    HapticSynth syn(48000);
    FeedbackEngine e(syn);
    Profile p;
    parseProfile("[game]\nid=a\nprocess=a.exe\nadapter=audio\n", p);
    e.setProfile(p, true);
    ModuleGains u;
    u.passthrough = userPass;
    u.inputHaptics = userInput;
    e.setUserGains(u);
    GameContext c;
    InputState in;
    in.valid = true;
    in.buttons = 8;                          // hat neutral
    std::vector<float> L(400), R(400), a(400);
    double sum = 0;
    for (int t = 0; t < 60; ++t) {
        in.buttons = 8u | ((t / 10) % 2 ? 0x20u : 0u);   // tap a face button
        e.update(c, in, t / 120.0, 1.0f / 120);
        for (int i = 0; i < 400; ++i) a[size_t(i)] = 0.5f * float(std::sin(6.2831853 * 60 * (t * 400 + i) / 48000.0));
        syn.pushPassthrough(a.data(), a.data(), 400);
        syn.render(L.data(), R.data(), 400);
        for (float x : L) sum += double(x) * x;
    }
    return sum;
}

static void testUserSliders() {
    CHECK(engineEnergy(0, 0) < 1e-6);
    CHECK(engineEnergy(1, 0) > 10);          // audio-to-haptics reaches the actuators
    CHECK(engineEnergy(0, 1) > 0.01);        // button clicks work with a stock profile
}

static void testAudioHapticsChain() {
    AudioHapticsChain ch(48000);
    std::vector<float> in(48000 * 2), L, R;
    // Left-only 60 Hz rumble: should appear on the left actuator only (stereo haptics).
    for (int i = 0; i < 48000; ++i) in[size_t(i) * 2] = 0.5f * float(std::sin(6.2831853 * 60 * i / 48000.0));
    ch.process(in.data(), 48000, 2, L, R);
    double eL = 0, eR = 0;
    for (int i = 24000; i < 48000; ++i) { eL += L[size_t(i)] * L[size_t(i)]; eR += R[size_t(i)] * R[size_t(i)]; }
    CHECK(eL > 10 * eR && eL > 1.0);
    // Speech-band tone (1.2 kHz) with a little low end: Voice Guard should duck.
    AudioHapticsChain v(48000);
    for (int i = 0; i < 48000; ++i) {
        float x = 0.5f * float(std::sin(6.2831853 * 1200 * i / 48000.0)) + 0.05f * float(std::sin(6.2831853 * 150 * i / 48000.0));
        in[size_t(i) * 2] = in[size_t(i) * 2 + 1] = x;
    }
    v.process(in.data(), 48000, 2, L, R);
    CHECK(v.voiceDuck() > 0.3f);
    // Steady quiet hiss gets gated out.
    AudioHapticsChain gch(48000);
    uint32_t rng = 7;
    for (int i = 0; i < 48000; ++i) { rng = rng * 1664525u + 1013904223u; in[size_t(i) * 2] = in[size_t(i) * 2 + 1] = float(int32_t(rng)) / 2147483648.0f * 0.01f; }
    for (int k = 0; k < 4; ++k) gch.process(in.data(), 48000, 2, L, R);
    double eg = 0;
    for (float x : L) eg += double(x) * x;
    CHECK(eg < 0.05);
    CHECK(tonePresets().size() >= 6 && findTonePreset("punchy"));
}

static void testUpdater() {
    CHECK(compareVersions("v1.4.1", "1.4.0") == 1 && compareVersions("1.10", "1.9.9") == 1 && compareVersions("1.4", "v1.4.0") == 0 && compareVersions("junk", "1.0") == -1);
    CHECK(sha256Hex(reinterpret_cast<const uint8_t*>("abc"), 3) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    std::string pre = "https://github.com/a/b/releases/download/", dig(64, 'a');
    auto js = [&](const std::string& url, const std::string& extra) {
        return "{\"tag_name\":\"v2.0.1\",\"html_url\":\"p\",\"body\":\"say \\\"hi\\\" \\u00e9 {[\"," + extra + "\"assets\":[{\"name\":\"x.txt\"},{\"name\":\"SenseForge-2.0.1-win64.zip\",\"size\":123,"
               "\"digest\":\"sha256:" + dig + "\",\"browser_download_url\":\"" + url + "\"}]}";
    };
    ReleaseInfo r;
    CHECK(parseRelease(js(pre + "v2.0.1/x.zip", ""), pre, r) && r.version == "2.0.1" && r.size == 123 && r.sha256 == dig);
    CHECK(!parseRelease(js("https://evil.example/x.zip", ""), pre, r));          // only our own downloads
    CHECK(!parseRelease(js(pre + "x.zip", "\"prerelease\":true,"), pre, r));
    CHECK(!parseRelease("{\"message\":\"Not Found\"}", pre, r) && !parseRelease("{{", pre, r));
    auto shipped = parseShipped(dig + " a.ini\r\n");
    CHECK(mayReplaceProfile("a.ini", dig, shipped) && !mayReplaceProfile("a.ini", "changed", shipped));
    CHECK(mayReplaceProfile("new.ini", "", shipped) && !mayReplaceProfile("mine.ini", "x", shipped));
    // stored zip with one entry, built by hand; then the same with a hostile path
    auto zip = [](const std::string& name) {
        std::vector<uint8_t> z;
        auto p = [&](uint32_t v, int n) { for (int i = 0; i < n; ++i) z.push_back(uint8_t(v >> (8 * i))); };
        uint32_t crc = 0x3610a686, nl = uint32_t(name.size());   // crc32("hello")
        p(0x04034b50, 4); p(20, 2); p(0, 2); p(0, 2); p(0, 4); p(crc, 4); p(5, 4); p(5, 4); p(nl, 2); p(0, 2);
        z.insert(z.end(), name.begin(), name.end());
        for (char c : std::string("hello")) z.push_back(uint8_t(c));
        uint32_t cd = uint32_t(z.size());
        p(0x02014b50, 4); p(20, 2); p(20, 2); p(0, 2); p(0, 2); p(0, 4); p(crc, 4); p(5, 4); p(5, 4); p(nl, 2); p(0, 2); p(0, 2); p(0, 2); p(0, 2); p(0, 4); p(0, 4);
        z.insert(z.end(), name.begin(), name.end());
        uint32_t cs = uint32_t(z.size()) - cd;
        p(0x06054b50, 4); p(0, 4); p(1, 2); p(1, 2); p(cs, 4); p(cd, 4); p(0, 2);
        return z;
    };
    FileMap f;
    CHECK(unzip(zip("SenseForge/profiles/a.ini"), f) && f.count("profiles/a.ini") && f["profiles/a.ini"].size() == 5);
    CHECK(!unzip(zip("SenseForge/../../evil.exe"), f) && !unzip(zip("other/a"), f));
    auto bad = zip("SenseForge/a");
    bad[44] ^= 1;
    CHECK(!unzip(bad, f));
    CHECK(!unzip(std::vector<uint8_t>(100, 0), f));
}

static void testControllerProbe() {
    CHECK(dualSensePath(L"\\\\?\\hid#vid_054c&pid_0ce6&mi_03#8&1&0&0000#{4d1e55b2}") == PathKind::Usb);
    CHECK(dualSensePath(L"\\\\?\\hid#{00001124-0000-1000-8000-00805f9b34fb}_vid&0002054c_pid&0ce6#9&1") == PathKind::Bluetooth);
    CHECK(dualSensePath(L"\\\\?\\hid#vid_054c&pid_05c4#1") == PathKind::Other);
    ControllerProbe p;
    CHECK(connectIssue(p) == ConnectIssue::NothingFound);
    p.usbFailed = true;
    CHECK(connectIssue(p) == ConnectIssue::UsbFailed);
    p.otherSonyPid = 0x05C4;
    CHECK(connectIssue(p) == ConnectIssue::OtherController);
    p.deviceFound = true;
    CHECK(connectIssue(p) == ConnectIssue::NotReady);
    p.hidFound = true; p.openError = 5;
    CHECK(connectIssue(p) == ConnectIssue::Hidden);
    p.openError = 32; p.blocker = "DS4Windows";
    CHECK(connectIssue(p) == ConnectIssue::Locked && connectAdvice(p).find("DS4Windows has locked") != std::string::npos);
    p.problem = 22;
    CHECK(connectIssue(p) == ConnectIssue::Disabled);
}

static void testReleaseTagFallback() {   // a release tagged "Releases" still updates people
    std::string sha(64, 'a'), u = "https://github.com/HUNKTheElite/SenseForge/releases/download/Releases/SenseForge-1.4.1-win64.zip";
    std::string j = "{\"tag_name\":\"Releases\",\"draft\":false,\"prerelease\":false,\"html_url\":\"x\",\"assets\":[{\"name\":\"SenseForge-1.4.1-win64.zip\",\"size\":5,\"digest\":\"sha256:" + sha + "\",\"browser_download_url\":\"" + u + "\"}]}";
    ReleaseInfo r;
    CHECK(parseRelease(j, "https://github.com/HUNKTheElite/SenseForge/releases/download/", r) && r.version == "1.4.1");
}

int main() {
    testControllerProbe();
    testReleaseTagFallback();
    testUpdater();
    testNewEffectsAndInfo();
    testF1AndAc();
    testAudioHapticsChain();
    testUserSliders();
    testCrc();
    testReports();
    testTriggers();
    testInputParse();
    testOutGaugeAndForza();
    testProfilesAndMenus();
    testEngine();
    testAudioAnalyzer();
    testRumbleFallback();
    std::printf("%d/%d checks passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}
