// SenseForge - Windows platform layer: DualSense HID, WASAPI haptic/speaker
// output, game audio capture and game process detection.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "../../core/controller_probe.h"
#include "../../core/dualsense.h"
#include "../../core/haptic_synth.h"
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace sf::win {

// ---------------- DualSense over HID ----------------
class DualSenseHid {
public:
    ~DualSenseHid() { close(); }
    bool open();                      // first DualSense / DualSense Edge found
    void close();
    bool isOpen() const { return h_ != INVALID_HANDLE_VALUE; }
    Transport transport() const { return transport_; }
    bool isEdge() const { return edge_; }
    bool write(const OutputState& s);           // builds + sends report (skips if unchanged and recent)
    InputState input() const { std::lock_guard<std::mutex> l(inMu_); return in_; }
    std::wstring path() const { return path_; }
    FirmwareInfo firmware() const { return fw_; }
    void setSlow(bool s) { slow_ = s; }
    bool lost() const { return lost_; }          // the controller went away; reopen it
    const ControllerProbe& probe() const { return probe_; }   // what the last open() met
    static bool usbAvailable();                  // a DualSense is on a USB cable right now
    int writeErrors = 0;
private:
    void readLoop();
    HANDLE h_ = INVALID_HANDLE_VALUE;
    Transport transport_ = Transport::None;
    bool edge_ = false;
    std::wstring path_;
    size_t outLen_ = 48, inLen_ = 64;
    uint8_t btSeq_ = 0;
    OutputState last_{};
    ULONGLONG lastWrite_ = 0;
    bool haveLast_ = false;
    std::thread reader_;
    std::atomic<bool> stop_{false};
    mutable std::mutex inMu_;
    InputState in_;
    HANDLE writeEvent_ = nullptr;
    FirmwareInfo fw_;
    std::atomic<bool> slow_{false}, lost_{false};
    ControllerProbe probe_;
};

void probeDevices(ControllerProbe& p);   // adds why no controller could be opened

// ---------------- DualSense USB audio endpoint (haptics + speaker) ----------------
class HapticAudioOut {
public:
    ~HapticAudioOut() { stop(); }
    // Finds the controller's 4-channel render endpoint and starts streaming synth output.
    bool start(HapticSynth& synth, bool speakerEnabled);
    void stop();
    bool running() const { return running_; }
    void setSpeaker(bool on) { speaker_ = on; }
    std::wstring deviceName() const { return name_; }
    std::string error() const { return err_; }
    int sampleRate() const { return rate_; }
private:
    void loop();
    HapticSynth* synth_ = nullptr;
    std::thread th_;
    std::atomic<bool> stop_{false}, running_{false}, speaker_{false}, finished_{false};
    std::wstring name_;
    std::string err_;
    int rate_ = 48000;
};

// ---------------- Game audio capture for the recognition fallback ----------------
class GameAudioCapture {
public:
    using Sink = std::function<void(const float* interleaved, int frames, int channels, int rate)>;
    ~GameAudioCapture() { stop(); }
    // pid != 0 -> capture only that process tree (Windows 10 2004+), else system loopback.
    bool start(DWORD pid, Sink sink);
    void stop();
    bool running() const { return running_; }
    std::string mode() const { return mode_; }
private:
    void loop(DWORD pid);
    std::thread th_;
    std::atomic<bool> stop_{false}, running_{false};
    Sink sink_;
    std::string mode_;
};

// ---------------- Game process detection ----------------
struct ProcessInfo { DWORD pid; std::string exe; bool foreground; bool fullscreen; };
std::vector<ProcessInfo> listProcesses();
ProcessInfo foregroundProcess();

std::string narrow(const std::wstring& w);
std::wstring widen(const std::string& s);

} // namespace sf::win
