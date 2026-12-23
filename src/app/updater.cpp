#include "updater.h"
#include "../core/version.h"
#include "../platform/win/win_platform.h"
#include <winhttp.h>
#include <algorithm>

namespace sf {

namespace {
#ifdef SF_TEST_UPDATE_BASE   // local mock server, used only by the updater test build
const std::string kApi = SF_TEST_UPDATE_BASE "/latest", kPrefix = SF_TEST_UPDATE_BASE "/";
#else
const std::string kApi = "https://api.github.com/repos/" SF_REPO_OWNER "/" SF_REPO_NAME "/releases/latest";
const std::string kPrefix = SF_REPO_URL "/releases/download/";
#endif

bool readFile(const std::wstring& p, std::vector<uint8_t>& out) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER n{};
    GetFileSizeEx(h, &n);
    out.resize(size_t(n.QuadPart));
    DWORD got = 0;
    bool ok = n.QuadPart < (1 << 28) && (out.empty() || (ReadFile(h, out.data(), DWORD(out.size()), &got, nullptr) && got == out.size()));
    CloseHandle(h);
    return ok;
}
bool writeFile(const std::wstring& p, const std::vector<uint8_t>& d) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    bool ok = (d.empty() || WriteFile(h, d.data(), DWORD(d.size()), &put, nullptr)) && put == d.size();
    ok = FlushFileBuffers(h) && ok;
    CloseHandle(h);
    if (!ok) DeleteFileW(p.c_str());
    return ok;
}
} // namespace

void Updater::start(const std::wstring& dir, HWND w, UINT m) { dir_ = dir; wnd_ = w; msg_ = m; }

void Updater::set(UiUpdate::State s, const std::string& note, float progress) {
    {
        std::lock_guard<std::mutex> l(mu_);
        st_.state = s;
        st_.note = note;
        st_.progress = progress;
        st_.version = rel_.version;
        st_.page = rel_.page;
    }
    PostMessageW(wnd_, msg_, 0, 0);
}

bool Updater::fetch(const std::wstring& url, std::vector<uint8_t>& out, size_t cap, uint64_t expect, std::string& err) {
    err = "Couldn't reach GitHub. Check your internet connection.";
    URL_COMPONENTS u{};
    u.dwStructSize = sizeof u;
    u.dwSchemeLength = u.dwHostNameLength = u.dwUrlPathLength = u.dwExtraInfoLength = DWORD(-1);
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u)) return false;
    std::wstring host(u.lpszHostName, u.dwHostNameLength), path(u.lpszUrlPath, u.dwUrlPathLength + u.dwExtraInfoLength);
    bool tls = u.nScheme == INTERNET_SCHEME_HTTPS;
#ifndef SF_TEST_UPDATE_BASE
    if (!tls) return false;
#endif
    HINTERNET s = WinHttpOpen(L"SenseForge/" SF_VERSION, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0), c = nullptr, r = nullptr;
    bool ok = false;
    if (s) {
        WinHttpSetTimeouts(s, 8000, 8000, 10000, 15000);
        c = WinHttpConnect(s, host.c_str(), u.nPort, 0);
    }
    if (c) r = WinHttpOpenRequest(c, L"GET", path.c_str(), nullptr, nullptr, nullptr, tls ? WINHTTP_FLAG_SECURE : 0);
    if (r) {   // GitHub redirects downloads to its file host; https must stay https
        DWORD pol = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
        WinHttpSetOption(r, WINHTTP_OPTION_REDIRECT_POLICY, &pol, sizeof pol);
    }
    if (r && WinHttpSendRequest(r, L"Accept: application/vnd.github+json, application/octet-stream\r\n", DWORD(-1), nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) {
        DWORD code = 0, n = sizeof code;
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &n, nullptr);
        if (code == 200) {
            ok = true;
            int shown = -1;
            while (!cancel_) {
                DWORD avail = 0, got = 0;
                if (!WinHttpQueryDataAvailable(r, &avail)) { ok = false; break; }
                if (!avail) break;
                size_t at = out.size();
                if (at + avail > cap) { ok = false; err = "The download is larger than expected."; break; }
                out.resize(at + avail);
                if (!WinHttpReadData(r, &out[at], avail, &got)) { ok = false; break; }
                out.resize(at + got);
                int pc = expect ? int(out.size() * 100 / expect) : 0;
                if (expect && pc != shown) { shown = pc; set(UiUpdate::Downloading, "", float(std::min(pc, 100)) / 100); }
            }
            ok = ok && !cancel_;
        } else if (code == 404) err = "No release has been published yet.";
        else if (code == 403 || code == 429) err = "GitHub is busy. Try again in an hour.";
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    return ok;
}

void Updater::check(bool byPerson) {
    if (busy_.exchange(true)) return;
    if (th_.joinable()) th_.join();
    th_ = std::thread([this, byPerson] { doCheck(byPerson); busy_ = false; });
}

void Updater::doCheck(bool byPerson) {
    UiUpdate before = status();
    if (byPerson) set(UiUpdate::Checking);
    std::vector<uint8_t> body;
    std::string err;
    ReleaseInfo r;
    if (!fetch(win::widen(kApi), body, 1 << 20, 0, err)) {
        if (byPerson) set(UiUpdate::Failed, err);   // a quiet background check stays quiet
        return;
    }
    if (!parseRelease(std::string(body.begin(), body.end()), kPrefix, r)) {
        if (byPerson) set(UiUpdate::Failed, "The latest release has no Windows download.");
        return;
    }
    bool newer = compareVersions(r.version, SF_VERSION) > 0;
    if (newer) rel_ = r;
    if (newer) set(UiUpdate::Available);
    else if (byPerson || before.state != UiUpdate::Idle) set(UiUpdate::Current);
}

void Updater::install() {
    if (status().state != UiUpdate::Available && status().state != UiUpdate::Failed) return;
    if (rel_.assetUrl.empty() || busy_.exchange(true)) return;
    if (th_.joinable()) th_.join();
    th_ = std::thread([this] { doInstall(); busy_ = false; });
}

void Updater::doInstall() {
    set(UiUpdate::Downloading);
    std::vector<uint8_t> zip;
    std::string err;
    if (!fetch(win::widen(rel_.assetUrl), zip, 100u << 20, std::max<uint64_t>(1, rel_.size), err)) { set(UiUpdate::Failed, err); return; }
    if (sha256Hex(zip.data(), zip.size()) != rel_.sha256) { set(UiUpdate::Failed, "The download was damaged. Nothing was changed."); return; }
    FileMap files;
    if (!unzip(zip, files, &err) || !files.count("SenseForge.exe")) { set(UiUpdate::Failed, "The download was damaged. Nothing was changed."); return; }
    set(UiUpdate::Installing);
    err = apply(files);
    if (!err.empty()) { set(UiUpdate::Failed, err); return; }
    restart_ = true;
    set(UiUpdate::Installing);
}

std::string Updater::apply(const FileMap& files) {
    const std::string cant = "Couldn't write to the SenseForge folder. Move it somewhere like Documents, or update from GitHub.";
    std::wstring exe = dir_ + L"\\SenseForge.exe", fresh = dir_ + L"\\SenseForge.new.exe", old = dir_ + L"\\SenseForge.old.exe";
    if (!writeFile(fresh, files.at("SenseForge.exe"))) return cant;   // proves the folder is writable first
    std::vector<uint8_t> t;
    std::map<std::string, std::string> shipped;
    if (readFile(dir_ + L"\\profiles\\shipped.txt", t)) shipped = parseShipped(std::string(t.begin(), t.end()));
    for (auto& [name, data] : files) {
        if (name == "SenseForge.exe" || name == "settings.ini") continue;
        std::wstring rel = win::widen(name);
        std::replace(rel.begin(), rel.end(), L'/', L'\\');
        std::wstring path = dir_ + L"\\" + rel;
        if (name.compare(0, 9, "profiles/") == 0 && name != "profiles/shipped.txt") {
            std::vector<uint8_t> cur;
            std::string sha = readFile(path, cur) ? sha256Hex(cur.data(), cur.size()) : "";
            if (!mayReplaceProfile(name.substr(9), sha, shipped)) continue;   // the person's own edits win
        }
        for (size_t k = rel.find(L'\\'); k != std::wstring::npos; k = rel.find(L'\\', k + 1)) CreateDirectoryW((dir_ + L"\\" + rel.substr(0, k)).c_str(), nullptr);
        if (!writeFile(path + L".new", data) || !MoveFileExW((path + L".new").c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            DeleteFileW((path + L".new").c_str());
            DeleteFileW(fresh.c_str());
            return cant;
        }
    }
    // A running program can be renamed but not overwritten, so step aside last.
    DeleteFileW(old.c_str());
    if (!MoveFileExW(exe.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(fresh.c_str()); return cant; }
    if (!MoveFileExW(fresh.c_str(), exe.c_str(), 0)) { MoveFileExW(old.c_str(), exe.c_str(), 0); DeleteFileW(fresh.c_str()); return cant; }
    return {};
}

} // namespace sf
