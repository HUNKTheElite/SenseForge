// SenseForge - updates from this project's GitHub releases.
// Looks for a newer release, and installs it only when the person asks.
#pragma once
#include "../core/update_info.h"
#include "../ui/ui_model.h"
#include <windows.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace sf {

class Updater {
public:
    ~Updater() { join(); }
    void start(const std::wstring& dir, HWND notify, UINT msg);   // msg is posted on every state change
    void check(bool byPerson);
    void install();
    UiUpdate status() const { std::lock_guard<std::mutex> l(mu_); return st_; }
    bool wantsRestart() const { return restart_; }
    void join() { cancel_ = true; if (th_.joinable()) th_.join(); }
private:
    void set(UiUpdate::State s, const std::string& note = {}, float progress = 0);
    bool fetch(const std::wstring& url, std::vector<uint8_t>& out, size_t cap, uint64_t expect, std::string& err);
    void doCheck(bool byPerson);
    void doInstall();
    std::string apply(const FileMap& files);    // empty = success
    std::wstring dir_;
    HWND wnd_ = nullptr;
    UINT msg_ = 0;
    mutable std::mutex mu_;
    UiUpdate st_;
    ReleaseInfo rel_;
    std::thread th_;
    std::atomic<bool> busy_{false}, cancel_{false}, restart_{false};
};

} // namespace sf
