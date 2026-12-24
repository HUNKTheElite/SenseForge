// SenseForge - what the interface sees and can do. Keeps the UI portable: the
// Windows app fills it from the Runtime, the preview tool from mock data.
#pragma once
#include "../core/dualsense.h"
#include "../core/game_state.h"
#include "../core/profile.h"
#include "../core/user_settings.h"
#include <functional>
#include <string>
#include <vector>

namespace sf {

struct UiUpdate {
    enum State { Idle, Checking, Current, Available, Downloading, Installing, Failed } state = Idle;
    std::string version, page, note;
    float progress = 0;
};

struct UiStatus {
    UiUpdate update;
    bool connected = false, edge = false, usb = false;
    std::string connectNote;           // why no controller is connected, and what to do
    InputState input;
    std::string firmware;
    bool hdHaptics = false;            // streaming to the USB actuators
    std::string hapticsNote;           // why HD haptics are not running
    float levelL = 0, levelR = 0, levelSpeaker = 0;
    TriggerEffect left = TriggerEffect::Off(), right = TriggerEffect::Off();
    bool ownLight = false;
    uint8_t r = 0, g = 0, b = 0, playerLeds = 0;
    Ownership own;
    bool gameActive = false;
    std::string gameId, gameName, gameExe;
    IntegrationMode mode = IntegrationMode::Replace;
    uint8_t ps5Features = 0, pcNative = 0;
    PlayContext context = PlayContext::Unknown;
    std::string source, telemetry, audio;
    bool telemetryLive = false;
    bool antiCheat = false, paused = false, background = false;
    std::string test;                  // running demo id
    float testProgress = 0;
    float cpuMs = 0;
};

struct UiActions {
    std::function<void(const UserSettings&, bool save)> setSettings;
    std::function<void(const std::string&)> runTest;
    std::function<void()> stopTest, testSpeaker, togglePause, openProfilesFolder, openTipPage, checkUpdate, installUpdate, openGitHub;
    std::function<void()> minimize, toggleMaximize, close, toggleCompact;
};

} // namespace sf
