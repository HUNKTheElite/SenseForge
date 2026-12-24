#include "runtime.h"
#include <mmsystem.h>
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace sf {

// ------------------------------------------------------------ runtime
bool Runtime::start(const std::string& exeDir) {
    dir_ = exeDir;
    profiles_ = loadProfiles(dir_ + "\\profiles");
    generic_.id = "generic";
    generic_.name = "Unsupported game (audio recognition)";
    generic_.adapter = "audio";
    generic_.audioFallback = true;
    generic_.gains = genreTemplate("generic").gains;
    generic_.gains.passthrough = 0.5f;
    idle_.id = "idle";
    idle_.name = "No game running";
    idle_.adapter = "none";
    idle_.mode = IntegrationMode::Passive;
    {
        std::lock_guard<std::mutex> l(mu_);
        user_.load(dir_ + "\\settings.ini");
    }
    engine_.setUserGains(user_.effective());
    engine_.setProfile(idle_, false);
    log("SenseForge started, " + std::to_string(profiles_.size()) + " game profiles loaded");
    stop_ = false;
    th_ = std::thread(&Runtime::loop, this);
    return true;
}

void Runtime::stop() {
    stop_ = true;
    if (th_.joinable()) th_.join();
    capture_.stop();
    audio_.stop();
    if (adapter_) adapter_->stop();
    hid_.close();
    std::lock_guard<std::mutex> l(mu_);
    user_.save(dir_ + "\\settings.ini");
}

void Runtime::setSettings(const UserSettings& s, bool save) {
    std::lock_guard<std::mutex> l(mu_);
    user_ = s;
    if (save) user_.save(dir_ + "\\settings.ini");
}

UserSettings Runtime::settings() const {
    std::lock_guard<std::mutex> l(mu_);
    return user_;
}

void Runtime::runTest(const std::string& n) { std::lock_guard<std::mutex> l(mu_); testRequest_ = n; }
void Runtime::stopTest() { std::lock_guard<std::mutex> l(mu_); testStop_ = true; }
void Runtime::togglePause() {
    paused_ = !paused_;
    log(paused_ ? "ALL FEEDBACK STOPPED (press Ctrl+Alt+End or the button again to resume)" : "Feedback resumed");
}

void Runtime::testSpeaker() { std::lock_guard<std::mutex> l(mu_); speakerTestRequest_ = true; }

void Runtime::log(const std::string& s) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    char b[16];
    std::snprintf(b, sizeof b, "%02d:%02d:%02d ", t.wHour, t.wMinute, t.wSecond);
    std::lock_guard<std::mutex> l(mu_);
    log_.push_back(b + s);
    if (log_.size() > 500) log_.pop_front();
}

std::vector<std::string> Runtime::takeLog() {
    std::lock_guard<std::mutex> l(mu_);
    std::vector<std::string> v(log_.begin(), log_.end());
    log_.clear();
    return v;
}

// Streams to the actuators only while something can actually play. An open
// audio stream costs CPU and keeps the PC from sleeping, so it closes when idle.
void Runtime::updateAudioOut(bool speaker) {
    Ownership o = engine_.profile().ownership(true);
    bool usb = hid_.isOpen() && hid_.transport() == Transport::Usb;
    bool need = usb && !paused_ && !softPaused_ && (o.haptics || o.speaker || now_ < speakerTestUntil_);
    if (need) audioNeeded_ = now_;
    if (audio_.running()) {
        audio_.setSpeaker(speaker);
        if (!usb || now_ - audioNeeded_ > 5.0) audio_.stop();
        return;
    }
    if (!need || now_ - lastAudioTry_ < 3.0) return;
    lastAudioTry_ = now_;
    if (audio_.start(synth_, speaker)) {
        log("HD haptics streaming to " + win::narrow(audio_.deviceName()));
        audioNote_.clear();
    } else {
        if (audioNote_ != audio_.error()) log("HD haptics unavailable: " + audio_.error());   // log once, retry quietly
        audioNote_ = audio_.error();
    }
}

void Runtime::scanDevice() {
    if (hid_.isOpen()) {
        if (hid_.lost()) { hid_.close(); log("Controller disconnected"); }
        else if (hid_.transport() == Transport::Bluetooth && win::DualSenseHid::usbAvailable()) {
            hid_.close();
            log("USB cable plugged in - switching from Bluetooth");
        }
    }
    if (!hid_.isOpen()) {
        if (hid_.open()) {
            log(std::string(hid_.isEdge() ? "DualSense Edge" : "DualSense") + " connected via " +
                (hid_.transport() == Transport::Usb ? "USB (HD haptics + speaker available)" : "Bluetooth (haptics emulated with rumble motors)"));
            engine_.setProfile(engine_.profile(), hid_.transport() == Transport::Usb);
            FirmwareInfo fw = hid_.firmware();
            if (fw.valid) {
                char b[160];
                std::snprintf(b, sizeof b, "Firmware %08X (feature version %u.%02u, built %.11s)%s", fw.firmware,
                              unsigned(fw.updateVersion >> 8), unsigned(fw.updateVersion & 0xFF), fw.buildDate,
                              fw.supportsVibrationV2() ? "" : " - older firmware: using classic rumble emulation");
                log(b);
            }
            lowBatteryWarned_ = false;
            lastAudioTry_ = -10;
            connectNote_.clear();
            connectLogged_.clear();
        } else if (uiVisible_) {   // someone is looking: say why
            ControllerProbe p = hid_.probe();
            win::probeDevices(p);
            p.blocker = blocker_;
            connectNote_ = connectAdvice(p);
            std::string d = connectDetails(p);
            if (d != connectLogged_) { log(d); connectLogged_ = d; }
        }
    }
}

void Runtime::activate(const Profile* p, DWORD pid, const std::string& exe) {
    const Profile& prof = p ? *p : idle_;
    if (prof.id == activeId_ && pid == activePid_) return;
    if (adapter_) { adapter_->stop(); adapter_.reset(); }
    capture_.stop();
    analyzer_.reset();
    ctx_ = GameContext{};
    activeId_ = prof.id;
    activePid_ = pid;
    activeExe_ = exe;
    bool usb = hid_.transport() == Transport::Usb;
    engine_.setProfile(prof, usb);
    if (prof.id == "idle") { log("No game detected - controller released"); return; }

    if (anticheat_) log("Anti-cheat present: SenseForge stays external-only (controller + audio output); it never opens, reads or injects into the game process");
    if (prof.mode == IntegrationMode::Augment)
        log("PS5 parity - PS5 version: " + featureNames(prof.ps5Features) + "; PC native: " + featureNames(prof.pcNative) +
            "; SenseForge adds: " + featureNames(uint8_t(prof.ps5Features & ~prof.pcNative)));
    log("Game detected: " + prof.name + " (" + exe + "), mode " +
        (prof.mode == IntegrationMode::Replace ? "replace" : prof.mode == IntegrationMode::Augment ? "PS5 parity (adds what the PC version lacks)" : "passive (native features kept)"));
    if (prof.mode == IntegrationMode::Passive) { log("Native DualSense support preserved - SenseForge stays hands-off"); return; }
    adapter_ = makeAdapter(prof.adapter);
    if (adapter_) {
        if (adapter_->start(prof)) log("Telemetry: " + adapter_->status());
        else log("Telemetry port could not be opened (another tool using it?)");
    }
    audioRecognition_ = prof.adapter == "audio" || prof.audioFallback;
    if (audioRecognition_) {
        analyzer_ = std::make_unique<AudioAnalyzer>(48000);
        analyzer_->setBias(genreTemplate(prof.genre).audioBias);
        AudioAnalyzer* a = analyzer_.get();
        bool ok = capture_.start(pid, [a](const float* x, int frames, int ch, int rate) {
            if (rate == 48000) a->process(x, frames, ch);
            else {   // nearest-sample resample to the analyser rate
                static std::vector<float> tmp;
                int out = int(int64_t(frames) * 48000 / rate);
                tmp.resize(size_t(out) * size_t(ch));
                for (int i = 0; i < out; ++i)
                    for (int c = 0; c < ch; ++c) tmp[size_t(i * ch + c)] = x[size_t((int64_t(i) * rate / 48000) * ch + c)];
                a->process(tmp.data(), out, ch);
            }
        });
        log(std::string("Audio recognition ") + (ok ? "listening to " + capture_.mode() : "unavailable"));
    }
}

void Runtime::scanGame() {
    static const std::set<std::string> ignore = {
        "explorer.exe", "chrome.exe", "msedge.exe", "firefox.exe", "opera.exe", "brave.exe", "discord.exe", "steam.exe",
        "steamwebhelper.exe", "epicgameslauncher.exe", "senseforge.exe", "code.exe", "devenv.exe", "obs64.exe",
        "spotify.exe", "vlc.exe", "mpc-hc64.exe", "applicationframehost.exe", "searchhost.exe", "shellexperiencehost.exe",
        "textinputhost.exe", "lockapp.exe", "taskmgr.exe", "dwm.exe", "powerpnt.exe", "winword.exe", "excel.exe",
        "claude.exe", "rockstarlauncher.exe", "playnite.desktopapp.exe", "galaxyclient.exe", "battle.net.exe"};
    auto procs = win::listProcesses();
    static const std::set<std::string> anticheat = {
        "easyanticheat.exe", "easyanticheat_eos.exe", "beservice.exe", "beservice_x64.exe", "vgc.exe", "vgtray.exe",
        "faceit.exe", "faceitservice.exe", "eaanticheat.gameservice.exe", "pnkbstra.exe", "gamemon.des", "xigncode.exe"};
    anticheat_ = false;
    for (auto& pr : procs) if (anticheat.count(pr.exe)) anticheat_ = true;
    static const std::map<std::string, std::string> tools = {
        {"ds4windows.exe", "DS4Windows"}, {"dsx.exe", "DSX"}, {"dualsensex.exe", "DSX"}, {"rewasd.exe", "reWASD"},
        {"rewasdengine.exe", "reWASD"}, {"rewasdservice.exe", "reWASD"}, {"inputmapper.exe", "InputMapper"}};
    blocker_.clear();
    for (auto& pr : procs) { auto t = tools.find(pr.exe); if (t != tools.end()) blocker_ = t->second; }
    const Profile* best = nullptr;
    DWORD pid = 0;
    std::string exe;
    // Profiled games: prefer the one in the foreground.
    for (auto& pr : procs)
        for (auto& p : profiles_)
            for (auto& name : p.processes)
                if (pr.exe == name && (!best || pr.foreground)) { best = &p; pid = pr.pid; exe = pr.exe; }
    bool enhance;
    {
        std::lock_guard<std::mutex> l(mu_);
        enhance = user_.enhanceUnknown;
    }
    if (!best && enhance) {
        win::ProcessInfo fg = win::foregroundProcess();
        if (fg.fullscreen && !fg.exe.empty() && !ignore.count(fg.exe) && fg.pid != GetCurrentProcessId()) {
            generic_.name = "Unsupported game (audio recognition)";
            best = &generic_;
            pid = fg.pid;
            exe = fg.exe;
        } else if (activeId_ == "generic") {
            // Keep enhancing the last unknown game while it is still running (alt-tab).
            for (auto& pr : procs) if (pr.pid == activePid_) { best = &generic_; pid = pr.pid; exe = pr.exe; }
        }
    }
    activate(best, pid, exe);
}

void Runtime::loop() {
    LARGE_INTEGER freq, t0, a, b;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    double prev = 0;
    std::vector<float> feed(4800), feedR(4800), L(1200), R(1200);
    while (!stop_) {
        QueryPerformanceCounter(&a);
        now_ = double(a.QuadPart - t0.QuadPart) / double(freq.QuadPart);
        float dt = float(std::min(0.05, now_ - prev));
        prev = now_;

        if (now_ - lastGameScan_ > (activeId_ == "idle" ? 2.0 : 4.0)) { lastGameScan_ = now_; scanGame(); }
        if (now_ - lastDeviceScan_ > 3.0) { lastDeviceScan_ = now_; scanDevice(); }

        UserSettings us;
        std::string req;
        bool tstop;
        {
            std::lock_guard<std::mutex> l(mu_);
            us = user_;
            req.swap(testRequest_);
            tstop = testStop_;
            testStop_ = false;
        }
        engine_.setUserGains(us.effective());
        if (!req.empty() && test_.start(req)) {
            log("Test scenario '" + req + "' started");
            Profile tp = activeId_ == "idle" ? generic_ : engine_.profile();
            tp.mode = IntegrationMode::Replace;
            tp.gains.passthrough = 0;
            engine_.setProfile(tp, hid_.transport() == Transport::Usb);
            ctx_ = GameContext{};
        }
        if (test_.active() && !fineTimer_) lastAudioTry_ = -10;   // a demo just began: open the haptics stream now
        if (tstop && test_.active()) test_.stop();
        bool spk = false;
        {
            std::lock_guard<std::mutex> l(mu_);
            spk = speakerTestRequest_;
            speakerTestRequest_ = false;
        }
        if (spk) {
            if (hid_.transport() != Transport::Usb) log("Speaker test needs a USB connection");
            else { speakerTestUntil_ = now_ + 1.6; lastAudioTry_ = -10; updateAudioOut(true); engine_.testSpeaker(); log("Speaker test"); }
        }

        if (test_.active()) {
            if (!test_.step(ctx_, dt)) {
                log("Test scenario finished");
                std::string keep = activeId_;
                activeId_ = "";   // force re-activation of the real profile
                const Profile* p = nullptr;
                for (auto& pr : profiles_) if (pr.id == keep) p = &pr;
                if (keep == "generic") p = &generic_;
                activate(p, activePid_, activeExe_);
            }
        } else {
            if (adapter_) adapter_->poll(ctx_, now_, dt);
            if (analyzer_) {
                analyzer_->setDialogueHaptics(us.effective().dialogueHaptics);
                // Audio-to-haptics tone: user choice, else profile, else by genre.
                std::string tone = us.tone != "auto" ? us.tone : !engine_.profile().tonePreset.empty() ? engine_.profile().tonePreset
                                 : engine_.profile().genre == "driving" ? "rumble" : engine_.profile().genre == "shooter" ? "punchy"
                                 : engine_.profile().genre == "horror" ? "cinematic" : "balanced";
                char key[160];
                std::snprintf(key, sizeof key, "%s|%.2f|%.2f|%d|%d", tone.c_str(), us.voiceGuard, us.gate, us.stereoHaptics, us.audioMode);
                if (lastToneKey_ != key) {
                    lastToneKey_ = key;
                    AudioHapticsSettings hs = findTonePreset(tone) ? findTonePreset(tone)->s : tonePresets().front().s;
                    if (us.voiceGuard >= 0) hs.voiceGuard = us.voiceGuard;
                    if (us.gate >= 0) hs.gate = us.gate;
                    hs.stereo = us.stereoHaptics;
                    hs.mode = AudioHapticsSettings::Mode(us.audioMode);
                    analyzer_->setHapticSettings(hs);
                }
                if (ctx_.telemetryLive) {
                    // Hybrid: telemetry drives gameplay state; audio only adds what the
                    // game does not report (explosions nearby).
                    GameContext tmp;
                    analyzer_->drain(tmp, now_);
                    for (auto& e : tmp.events) if (e.type == EventType::Explosion) ctx_.push(e);
                    analyzer_->takeHaptic(feed.data(), feedR.data(), feed.size());   // discard passthrough
                } else {
                    size_t before = ctx_.events.size();
                    analyzer_->drain(ctx_, now_);
                    // Audio only: recognised moments still steer triggers/context but add no extra haptics.
                    if (us.audioMode == 1) ctx_.events.resize(before);
                    size_t n = analyzer_->takeHaptic(feed.data(), feedR.data(), feed.size());
                    if (n && us.audioMode != 2) synth_.pushPassthrough(feed.data(), feedR.data(), int(n));
                }
            }
        }

        InputState in = hid_.input();
        // Failsafe stop / auto-pause while the game is in the background.
        bool background = false;
        if (us.autoPause && activePid_ && !test_.active()) {
            if (now_ - lastFocusCheck_ > 0.5) {
                lastFocusCheck_ = now_;
                DWORD fgPid = 0;
                if (HWND w = GetForegroundWindow()) GetWindowThreadProcessId(w, &fgPid);
                focusBackground_ = fgPid != 0 && fgPid != activePid_ && fgPid != overlayPid_;
            }
            background = focusBackground_;
        }
        if (background != softPaused_) {
            softPaused_ = background;
            log(background ? "Game in the background - feedback paused" : "Game focused - feedback resumed");
        }
        if (paused_ || softPaused_) {
            ctx_.events.clear();
            synth_.stopAll();
            if (hid_.isOpen() && hidOwned_) {
                OutputState release;
                release.ownLightbar = release.ownPlayerLeds = false;
                hid_.write(release);
            }
            hidOwned_ = false;
            updateAudioOut(false);
            publishStatus(nullptr, in);
            pace(false, us);
            continue;
        }
        EngineFrame f = engine_.update(ctx_, in, now_, dt);
        f.hid.vibrationV2 = !hid_.firmware().valid || hid_.firmware().supportsVibrationV2();
        // Lightbar when no game is running (optional).
        if (activeId_ == "idle" && us.idleLight != 0 && us.lightbar) {
            f.hid.ownLightbar = f.hid.ownPlayerLeds = true;
            float t = float(now_);
            auto rgb = [&](float r, float g, float b) { f.hid.r = uint8_t(r * 255); f.hid.g = uint8_t(g * 255); f.hid.b = uint8_t(b * 255); };
            switch (us.idleLight) {
                case 1: rgb(0.3f, 0.35f, 0.9f); break;
                case 2: { float k = 0.15f + 0.85f * (0.5f + 0.5f * std::sin(t * 1.6f)); rgb(0.3f * k, 0.35f * k, 0.9f * k); break; }
                case 3: { float h = std::fmod(t * 0.1f, 1.0f) * 6; int i = int(h); float x = h - i;
                          float c[6][3] = {{1, x, 0}, {1 - x, 1, 0}, {0, 1, x}, {0, 1 - x, 1}, {x, 0, 1}, {1, 0, 1 - x}};
                          rgb(c[i][0], c[i][1], c[i][2]); break; }
                case 4: { float b = in.battery / 100.0f; rgb(1 - b, b, 0.05f); break; }
            }
            int n = (in.battery + 19) / 20;
            f.hid.playerLeds = us.idleLight == 4 ? uint8_t((1u << std::min(5, n)) - 1u) : 0;
        }
        // Low battery warning (logged once per charge).
        if (in.valid && in.batteryState == InputState::Discharging && in.battery <= 15 && !lowBatteryWarned_) {
            lowBatteryWarned_ = true;
            log("Controller battery low (" + std::to_string(in.battery) + "%)");
        }
        if (in.valid && in.batteryState != InputState::Discharging) lowBatteryWarned_ = false;
        if (!us.lightbar) f.hid.ownLightbar = false;
        if (now_ < speakerTestUntil_) f.hid.ownSpeakerRouting = true;   // route the test cue even when idle
        else if (speakerTestUntil_ > 0) { speakerTestUntil_ = 0; }
        updateAudioOut(f.own.speaker || speakerTestUntil_ > 0);
        // Bluetooth: no HD haptic channel - render the synth here and drive the rumble motors.
        if (hid_.isOpen() && hid_.transport() == Transport::Bluetooth && f.own.haptics) {
            int n = std::min<int>(int(L.size()), std::max(1, int(dt * 48000)));
            synth_.render(L.data(), R.data(), n);
            rumble_.process(L.data(), R.data(), n, 48000);
            f.hid.ownRumble = true;
            f.hid.rumbleLeft = uint8_t(std::min(255.0f, rumble_.heavy() * us.btRumble));
            f.hid.rumbleRight = uint8_t(std::min(255.0f, rumble_.light() * us.btRumble));
        }
        // Only talk to the controller while SenseForge owns at least one HID feature;
        // otherwise stay silent so the game (or Steam) has the controller to itself.
        bool ownsHid = f.hid.ownTriggers || f.hid.ownLightbar || f.hid.ownPlayerLeds || f.hid.ownRumble || f.hid.ownSpeakerRouting;
        if (hid_.isOpen() && (ownsHid || hidOwned_)) {
            if (!ownsHid) {   // just released: clear our trigger effects once, then go quiet
                OutputState release;
                release.ownLightbar = release.ownPlayerLeds = false;
                release.ownTriggers = hidOwnedTriggers_;
                hid_.write(release);
            } else {
                hid_.write(f.hid);
            }
        }
        hidOwned_ = ownsHid;
        hidOwnedTriggers_ = f.hid.ownTriggers;
        {
            std::lock_guard<std::mutex> l(mu_);
            lastFrame_ = f;
        }
        // No haptic output device: keep the synth clock moving so effects do not
        // pile up and burst out when the controller is plugged in.
        if (!audio_.running() && !(hid_.isOpen() && hid_.transport() == Transport::Bluetooth && f.own.haptics)) {
            int n = std::min<int>(int(L.size()), std::max(1, int(dt * 48000)));
            synth_.render(L.data(), R.data(), n);
            synth_.renderSpeaker(L.data(), n);
        }
        publishStatus(&f, in);
        QueryPerformanceCounter(&b);
        cpuMs_ = cpuMs_ * 0.98f + 0.02f * float(double(b.QuadPart - a.QuadPart) * 1000.0 / double(freq.QuadPart));
        pace(f.own.haptics || f.own.triggers || f.own.lightbar || f.own.speaker || test_.active() || speakerTestUntil_ > 0, us);
    }
    if (fineTimer_) timeEndPeriod(1);
}

// ~120 Hz while feedback is live, otherwise just often enough to notice a game.
// The fine system timer is requested only while it is needed.
void Runtime::pace(bool live, const UserSettings& us) {
    if (live != fineTimer_) {
        if (live) timeBeginPeriod(1); else timeEndPeriod(1);
        fineTimer_ = live;
    }
    bool animatedLight = activeId_ == "idle" && us.lightbar && (us.idleLight == 2 || us.idleLight == 3) && hid_.isOpen();
    bool watched = uiVisible_;
    hid_.setSlow(!live && !watched);
    Sleep(live ? 8 : watched || animatedLight ? 33 : 120);
}

UiStatus Runtime::uiStatus() const {
    std::lock_guard<std::mutex> l(mu_);
    return ui_;
}

void Runtime::publishStatus(const EngineFrame* f, const InputState& in) {
    if (now_ - lastStatus_ < 0.015) return;   // ~60 Hz is plenty for the interface
    lastStatus_ = now_;
    UiStatus s;
    s.connected = hid_.isOpen();
    if (!s.connected) s.connectNote = connectNote_;
    s.edge = hid_.isEdge();
    s.usb = hid_.transport() == Transport::Usb;
    s.input = in;
    if (!s.connected) s.input = InputState{};
    FirmwareInfo fw = hid_.firmware();
    if (s.connected && fw.valid) {
        char b[48];
        std::snprintf(b, sizeof b, "%u.%02u (%.11s)", unsigned(fw.updateVersion >> 8), unsigned(fw.updateVersion & 0xFF), fw.buildDate);
        s.firmware = b;
    }
    s.hdHaptics = audio_.running();
    s.hapticsNote = audioNote_;
    synth_.takePeaks(s.levelL, s.levelR, s.levelSpeaker);
    if (f) {
        s.left = f->hid.left;
        s.right = f->hid.right;
        s.ownLight = f->hid.ownLightbar;
        s.r = f->hid.r; s.g = f->hid.g; s.b = f->hid.b;
        s.playerLeds = f->hid.playerLeds;
        s.own = f->own;
        s.own.triggers = f->hid.ownTriggers;
        s.own.lightbar = f->hid.ownLightbar;
        s.context = f->context;
    }
    s.gameActive = activeId_ != "idle" && !activeId_.empty();
    const Profile& p = engine_.profile();
    s.gameId = activeId_;
    s.gameName = p.name;
    s.gameExe = activeExe_;
    s.mode = p.mode;
    s.ps5Features = p.ps5Features;
    s.pcNative = p.pcNative;
    s.source = ctx_.source;
    s.telemetryLive = ctx_.telemetryLive;
    if (adapter_) s.telemetry = adapter_->status();
    if (analyzer_) s.audio = analyzer_->status();
    s.antiCheat = anticheat_;
    s.paused = paused_;
    s.background = softPaused_;
    if (test_.active()) { s.test = test_.current(); s.testProgress = float(test_.progress()); }
    s.cpuMs = cpuMs_;
    std::lock_guard<std::mutex> l(mu_);
    // Meters fall smoothly between ticks.
    s.levelL = std::max(s.levelL, ui_.levelL * 0.88f);
    s.levelR = std::max(s.levelR, ui_.levelR * 0.88f);
    s.levelSpeaker = std::max(s.levelSpeaker, ui_.levelSpeaker * 0.85f);
    ui_ = std::move(s);
}

} // namespace sf
