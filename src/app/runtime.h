// SenseForge - application runtime: device management, automatic game
// detection & profile switching, adapter + audio-recognition orchestration and
// the 120 Hz feedback loop.
#pragma once
#include "../platform/win/win_platform.h"
#include "../core/feedback_engine.h"
#include "../core/scenarios.h"
#include "../core/settings_menus.h"
#include "../core/user_settings.h"
#include "../ui/ui_model.h"
#include "../adapters/adapters.h"
#include <deque>
#include <map>
#include <memory>

namespace sf {

class Runtime {
public:
    bool start(const std::string& exeDir);
    void stop();

    void setSettings(const UserSettings& s, bool save = true);
    UiStatus uiStatus() const;
    void setUiVisible(bool v) { uiVisible_ = v; }   // the engine idles slower with nobody watching
    void keepFocus(DWORD pid) { overlayPid_ = pid; }   // our own quick panel does not count as "game in background"
    UserSettings settings() const;
    void runTest(const std::string& scenario);
    void stopTest();
    void testSpeaker();
    void togglePause();
    bool paused() const { return paused_; }

    std::vector<std::string> takeLog();
    const std::vector<Profile>& profiles() const { return profiles_; }

private:
    void loop();
    void log(const std::string& s);
    void scanDevice();
    void scanGame();
    void activate(const Profile* p, DWORD pid, const std::string& exe);
    void pace(bool live, const UserSettings& us);
    void updateAudioOut(bool speaker);
    double lastAudioTry_ = -10, audioNeeded_ = -10;
    std::atomic<bool> uiVisible_{true};
    bool fineTimer_ = false;
    void publishStatus(const EngineFrame* f, const InputState& in);
    UiStatus ui_;
    double lastStatus_ = 0;
    std::atomic<DWORD> overlayPid_{0};
    std::string audioNote_;

    std::string dir_;
    std::vector<Profile> profiles_;
    Profile generic_, idle_;
    mutable std::mutex mu_;
    UserSettings user_;
    std::deque<std::string> log_;

    HapticSynth synth_{48000};
    FeedbackEngine engine_{synth_};
    win::DualSenseHid hid_;
    win::HapticAudioOut audio_;
    win::GameAudioCapture capture_;
    std::unique_ptr<AudioAnalyzer> analyzer_;
    std::unique_ptr<GameAdapter> adapter_;
    RumbleFallback rumble_;
    ScenarioPlayer test_;
    GameContext ctx_;

    std::string activeId_ = "idle", activeExe_;
    DWORD activePid_ = 0;
    bool audioRecognition_ = false;
    std::thread th_;
    std::atomic<bool> stop_{false};
    double now_ = 0;
    std::string connectNote_, connectLogged_, blocker_;
    double lastDeviceScan_ = -10, lastGameScan_ = -10;
    std::string testRequest_;
    bool testStop_ = false;
    bool speakerTestRequest_ = false;
    double speakerTestUntil_ = 0;
    bool anticheat_ = false;
    bool hidOwned_ = false, hidOwnedTriggers_ = false;
    std::atomic<bool> paused_{false};
    bool softPaused_ = false, lowBatteryWarned_ = false;
    std::string lastToneKey_;
    double lastFocusCheck_ = 0;
    bool focusBackground_ = false;
    EngineFrame lastFrame_;
    float cpuMs_ = 0;
};

} // namespace sf
