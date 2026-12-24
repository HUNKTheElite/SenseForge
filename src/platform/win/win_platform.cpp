#include "win_platform.h"
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <propidl.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <tlhelp32.h>
#include <avrt.h>
extern "C" {
#include <hidsdi.h>
#include <hidpi.h>
}
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwchar>
#include <vector>

namespace sf::win {

std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), w.data(), n);
    return w;
}

// ============================================================ HID
namespace {
struct HidPath { std::wstring path; PathKind kind; };

// DualSense gamepad interfaces, USB first. Lists paths only; opens nothing.
std::vector<HidPath> dualSensePaths() {
    std::vector<HidPath> v;
    GUID hidGuid;
    HidD_GetHidGuid(&hidGuid);
    HDEVINFO set = SetupDiGetClassDevsW(&hidGuid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return v;
    SP_DEVICE_INTERFACE_DATA ifd{};
    ifd.cbSize = sizeof ifd;
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &hidGuid, i, &ifd); ++i) {
        DWORD need = 0;
        SetupDiGetDeviceInterfaceDetailW(set, &ifd, nullptr, 0, &need, nullptr);
        if (need < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) continue;
        std::vector<uint8_t> buf(need);
        auto* det = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf.data());
        det->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &ifd, det, need, nullptr, nullptr)) continue;
        std::wstring dp = det->DevicePath, low = dp;
        std::transform(low.begin(), low.end(), low.begin(), ::towlower);
        PathKind k = dualSensePath(low);
        if (k != PathKind::Other) v.push_back({dp, k});
    }
    SetupDiDestroyDeviceInfoList(set);
    std::stable_sort(v.begin(), v.end(), [](const HidPath& a, const HidPath& b) { return a.kind == PathKind::Usb && b.kind != PathKind::Usb; });
    return v;
}
} // namespace

bool DualSenseHid::usbAvailable() {
    auto v = dualSensePaths();
    return !v.empty() && v.front().kind == PathKind::Usb;
}

bool DualSenseHid::open() {
    close();
    lost_ = false;
    probe_ = ControllerProbe{};
    for (auto& c : dualSensePaths()) {
        bool first = !probe_.hidFound;
        probe_.hidFound = true;
        HANDLE h = CreateFileW(c.path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            if (first) probe_.openError = GetLastError();
            continue;
        }
        HIDD_ATTRIBUTES a{};
        a.Size = sizeof a;
        PHIDP_PREPARSED_DATA pp = nullptr;
        HIDP_CAPS caps{};
        if (HidD_GetAttributes(h, &a) && a.VendorID == SONY_VID && (a.ProductID == DUALSENSE_PID || a.ProductID == DUALSENSE_EDGE_PID) &&
            HidD_GetPreparsedData(h, &pp)) {
            HidP_GetCaps(pp, &caps);
            HidD_FreePreparsedData(pp);
            // The gamepad part is the one with full-size reports in both directions.
            if (caps.InputReportByteLength >= 64 && caps.OutputReportByteLength >= 48) {
                h_ = h;
                path_ = c.path;
                edge_ = a.ProductID == DUALSENSE_EDGE_PID;
                inLen_ = caps.InputReportByteLength;
                outLen_ = caps.OutputReportByteLength;
                transport_ = c.kind == PathKind::Usb ? Transport::Usb : Transport::Bluetooth;
                break;
            }
        }
        CloseHandle(h);
    }
    if (h_ == INVALID_HANDLE_VALUE) return false;
    {
        uint8_t info[64] = {0x20};
        fw_ = FirmwareInfo{};
        if (HidD_GetFeature(h_, info, sizeof info)) parseFirmwareInfo(info, sizeof info, fw_);
    }
    if (transport_ == Transport::Bluetooth) {
        // Reading the calibration feature report switches the pad into full-report mode.
        uint8_t feat[64] = {0x05};
        HidD_GetFeature(h_, feat, 41);
    }
    writeEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    stop_ = false;
    haveLast_ = false;
    reader_ = std::thread(&DualSenseHid::readLoop, this);
    return true;
}

void DualSenseHid::close() {
    stop_ = true;
    if (h_ != INVALID_HANDLE_VALUE) CancelIoEx(h_, nullptr);
    if (reader_.joinable()) reader_.join();
    if (h_ != INVALID_HANDLE_VALUE) {
        // Leave the controller clean: triggers off, default light.
        OutputState off;
        off.left = TriggerEffect::Off();
        off.right = TriggerEffect::Off();
        off.ownRumble = true;
        auto r = buildOutputReport(off, transport_, outLen_, btSeq_);
        DWORD w = 0;
        OVERLAPPED ov{};
        ov.hEvent = writeEvent_;
        if (!WriteFile(h_, r.data(), DWORD(r.size()), &w, &ov) && GetLastError() == ERROR_IO_PENDING)
            WaitForSingleObject(writeEvent_, 100);
        CloseHandle(h_);
    }
    h_ = INVALID_HANDLE_VALUE;
    if (writeEvent_) CloseHandle(writeEvent_);
    writeEvent_ = nullptr;
    transport_ = Transport::None;
}

bool DualSenseHid::write(const OutputState& s) {
    if (h_ == INVALID_HANDLE_VALUE) return false;
    ULONGLONG now = GetTickCount64();
    // Send on change, plus a 250 ms keep-alive so effects survive other writers.
    if (haveLast_ && s == last_ && now - lastWrite_ < 250) return true;
    auto r = buildOutputReport(s, transport_, outLen_, btSeq_);
    OVERLAPPED ov{};
    ov.hEvent = writeEvent_;
    ResetEvent(writeEvent_);
    DWORD written = 0;
    BOOL ok = WriteFile(h_, r.data(), DWORD(r.size()), &written, &ov);
    if (!ok && GetLastError() == ERROR_IO_PENDING) {
        if (WaitForSingleObject(writeEvent_, 50) == WAIT_OBJECT_0) ok = GetOverlappedResult(h_, &ov, &written, FALSE);
        else { CancelIoEx(h_, &ov); ok = FALSE; }
    }
    if (!ok) {
        if (++writeErrors > 20) close();   // unplugged: reopen on next device scan
        return false;
    }
    writeErrors = 0;
    last_ = s;
    haveLast_ = true;
    lastWrite_ = now;
    return true;
}

void DualSenseHid::readLoop() {
    std::vector<uint8_t> buf(std::max<size_t>(inLen_, 78));
    HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    int readErrors = 0;
    while (!stop_) {
        OVERLAPPED ov{};
        ov.hEvent = ev;
        ResetEvent(ev);
        DWORD got = 0;
        BOOL ok = ReadFile(h_, buf.data(), DWORD(inLen_), &got, &ov);
        if (!ok && GetLastError() == ERROR_IO_PENDING) {
            DWORD w = WaitForSingleObject(ev, 200);
            if (w != WAIT_OBJECT_0) { CancelIoEx(h_, &ov); GetOverlappedResult(h_, &ov, &got, TRUE); continue; }
            ok = GetOverlappedResult(h_, &ov, &got, FALSE);
        }
        if (!ok) {   // unplugged or switched off: let the next device scan reopen it
            if (++readErrors >= 10) { lost_ = true; break; }
            Sleep(50);
            continue;
        }
        readErrors = 0;
        InputState in;
        if (parseInputReport(buf.data(), got, transport_, in)) {
            std::lock_guard<std::mutex> l(inMu_);
            in_ = in;
        }
        if (slow_) Sleep(60);   // nothing needs fast input right now
    }
    CloseHandle(ev);
}

// Looks through the public device list for the reason a DualSense did not open.
// Reads names and status only.
void probeDevices(ControllerProbe& p) {
    HDEVINFO set = SetupDiGetClassDevsW(nullptr, nullptr, nullptr, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (set == INVALID_HANDLE_VALUE) return;
    SP_DEVINFO_DATA d{};
    d.cbSize = sizeof d;
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &d); ++i) {
        wchar_t id[400] = {};
        if (!SetupDiGetDeviceInstanceIdW(set, &d, id, 399, nullptr)) continue;
        std::wstring s = id;
        std::transform(s.begin(), s.end(), s.begin(), ::towlower);
        if (s.rfind(L"usb\\vid_0000&pid_0002", 0) == 0) { p.usbFailed = true; continue; }
        size_t sony = s.find(L"vid_054c&pid_");
        if (sony == std::wstring::npos) continue;
        if (dualSensePath(s) == PathKind::Other) { p.otherSonyPid = uint16_t(std::wcstoul(s.c_str() + sony + 13, nullptr, 16)); continue; }
        p.deviceFound = true;
        ULONG status = 0, problem = 0;
        if (CM_Get_DevNode_Status(&status, &problem, d.DevInst, 0) == CR_SUCCESS && (status & DN_HAS_PROBLEM) && (!p.problem || problem == 22)) p.problem = problem;
    }
    SetupDiDestroyDeviceInfoList(set);
}

// ============================================================ WASAPI helpers
namespace {
template <class T> void release(T*& p) { if (p) { p->Release(); p = nullptr; } }

// KSDATAFORMAT_SUBTYPE_IEEE_FLOAT {00000003-0000-0010-8000-00aa00389b71}
const GUID kSubtypeFloat = {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};

bool isFloatFormat(const WAVEFORMATEX* f) {
    if (f->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return true;
    if (f->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
        auto* x = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(f);
        return IsEqualGUID(x->SubFormat, kSubtypeFloat);
    }
    return false;
}

std::wstring friendlyName(IMMDevice* d) {
    IPropertyStore* ps = nullptr;
    std::wstring name;
    if (SUCCEEDED(d->OpenPropertyStore(STGM_READ, &ps))) {
        PROPVARIANT v;
        PropVariantInit(&v);
        if (SUCCEEDED(ps->GetValue(PKEY_Device_FriendlyName, &v)) && v.vt == VT_LPWSTR) name = v.pwszVal;
        PropVariantClear(&v);
        ps->Release();
    }
    return name;
}

bool looksLikeDualSense(const std::wstring& n) {
    std::wstring l = n;
    std::transform(l.begin(), l.end(), l.begin(), ::towlower);
    return l.find(L"dualsense") != std::wstring::npos || l.find(L"wireless controller") != std::wstring::npos;
}
} // namespace

// ============================================================ Haptic audio
bool HapticAudioOut::start(HapticSynth& synth, bool speaker) {
    stop();
    synth_ = &synth;
    speaker_ = speaker;
    stop_ = false;
    err_.clear();
    finished_ = false;
    th_ = std::thread([this] { loop(); finished_ = true; });
    for (int i = 0; i < 100 && !running_ && !finished_; ++i) Sleep(20);
    return running_;
}

void HapticAudioOut::stop() {
    stop_ = true;
    if (th_.joinable()) th_.join();
    running_ = false;
}

void HapticAudioOut::loop() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator* en = nullptr;
    IMMDeviceCollection* col = nullptr;
    IMMDevice* dev = nullptr;
    IAudioClient* ac = nullptr;
    IAudioRenderClient* rc = nullptr;
    WAVEFORMATEX* fmt = nullptr;
    HANDLE ev = nullptr;
    HANDLE mmcss = nullptr;
    DWORD taskIdx = 0;
    UINT32 bufFrames = 0;
    std::vector<float> L, R, S;

    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en))) {
        err_ = "MMDevice enumerator unavailable"; goto done;
    }
    if (FAILED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &col))) { err_ = "no audio endpoints"; goto done; }
    {
        UINT n = 0;
        col->GetCount(&n);
        for (UINT i = 0; i < n && !ac; ++i) {
            IMMDevice* d = nullptr;
            if (FAILED(col->Item(i, &d))) continue;
            std::wstring nm = friendlyName(d);
            if (looksLikeDualSense(nm)) {
                IAudioClient* c = nullptr;
                WAVEFORMATEX* f = nullptr;
                if (SUCCEEDED(d->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&c)) &&
                    SUCCEEDED(c->GetMixFormat(&f)) && f->nChannels >= 4) {
                    dev = d; ac = c; fmt = f; name_ = nm; d = nullptr; c = nullptr; f = nullptr;
                }
                if (f) CoTaskMemFree(f);
                release(c);
            }
            release(d);
        }
    }
    if (!ac) { err_ = "DualSense audio endpoint not found (haptics need a USB cable)"; goto done; }
    rate_ = int(fmt->nSamplesPerSec);
    if (FAILED(ac->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 200000, 0, fmt, nullptr))) {
        err_ = "audio endpoint initialise failed"; goto done;
    }
    ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    ac->SetEventHandle(ev);
    ac->GetBufferSize(&bufFrames);
    if (FAILED(ac->GetService(__uuidof(IAudioRenderClient), (void**)&rc))) { err_ = "render client unavailable"; goto done; }
    L.resize(bufFrames); R.resize(bufFrames); S.resize(bufFrames);
    mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIdx);
    ac->Start();
    running_ = true;
    {
        const bool flt = isFloatFormat(fmt);
        const int ch = fmt->nChannels;
        while (!stop_) {
            if (WaitForSingleObject(ev, 100) != WAIT_OBJECT_0) continue;
            UINT32 pad = 0;
            if (FAILED(ac->GetCurrentPadding(&pad))) break;   // device removed
            UINT32 frames = bufFrames - pad;
            if (!frames) continue;
            BYTE* data = nullptr;
            if (FAILED(rc->GetBuffer(frames, &data))) break;
            synth_->render(L.data(), R.data(), int(frames));
            if (speaker_) synth_->renderSpeaker(S.data(), int(frames));
            else std::fill(S.begin(), S.begin() + frames, 0.0f);
            // Channel map of the DualSense USB audio device: 1-2 speaker/headset,
            // 3-4 left/right haptic actuators. The speaker is fed from channel 2
            // (output path "R channel to speaker").
            for (UINT32 i = 0; i < frames; ++i) {
                float v[8] = {0, S[i], L[i], R[i], 0, 0, 0, 0};
                for (int c = 0; c < ch; ++c) {
                    float x = c < 8 ? v[c] : 0.0f;
                    if (flt) reinterpret_cast<float*>(data)[i * ch + c] = x;
                    else reinterpret_cast<int16_t*>(data)[i * ch + c] = int16_t(std::max(-1.0f, std::min(1.0f, x)) * 32767);
                }
            }
            rc->ReleaseBuffer(frames, 0);
        }
        ac->Stop();
    }
done:
    running_ = false;
    if (mmcss) AvRevertMmThreadCharacteristics(mmcss);
    if (fmt) CoTaskMemFree(fmt);
    release(rc); release(ac); release(dev); release(col); release(en);
    if (ev) CloseHandle(ev);
    CoUninitialize();
}

// ============================================================ Game audio capture
namespace {
enum AC_ACT_TYPE { ACT_DEFAULT = 0, ACT_PROCESS_LOOPBACK = 1 };
enum PL_MODE { PL_INCLUDE_TREE = 0, PL_EXCLUDE_TREE = 1 };
struct ProcLoopbackParams { DWORD TargetProcessId; PL_MODE Mode; };
struct ActivationParams { AC_ACT_TYPE ActivationType; ProcLoopbackParams Loopback; };

// {94ea2b94-e9cc-49e0-c0ff-ee64ca8f5b90}
const GUID kIID_IAgileObject = {0x94ea2b94, 0xe9cc, 0x49e0, {0xc0, 0xff, 0xee, 0x64, 0xca, 0x8f, 0x5b, 0x90}};

class ActivationHandler : public IActivateAudioInterfaceCompletionHandler {
public:
    HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HRESULT hr = E_FAIL;
    IAudioClient* client = nullptr;
    virtual ~ActivationHandler() { CloseHandle(done); }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --ref_; if (!r) delete this; return r; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (IsEqualIID(id, IID_IUnknown) || IsEqualIID(id, __uuidof(IActivateAudioInterfaceCompletionHandler)) ||
            IsEqualIID(id, kIID_IAgileObject)) { *out = this; AddRef(); return S_OK; }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation* op) override {
        IUnknown* unk = nullptr;
        HRESULT activateHr = E_FAIL;
        op->GetActivateResult(&activateHr, &unk);
        hr = activateHr;
        if (SUCCEEDED(activateHr) && unk) unk->QueryInterface(__uuidof(IAudioClient), (void**)&client);
        if (unk) unk->Release();
        SetEvent(done);
        return S_OK;
    }
private:
    std::atomic<ULONG> ref_{1};
};

using FnActivateAsync = HRESULT(WINAPI*)(LPCWSTR, REFIID, PROPVARIANT*, IActivateAudioInterfaceCompletionHandler*,
                                         IActivateAudioInterfaceAsyncOperation**);

IAudioClient* activateProcessLoopback(DWORD pid) {
    HMODULE mm = LoadLibraryW(L"Mmdevapi.dll");
    if (!mm) return nullptr;
    auto fn = reinterpret_cast<FnActivateAsync>(reinterpret_cast<void*>(GetProcAddress(mm, "ActivateAudioInterfaceAsync")));
    if (!fn) return nullptr;
    ActivationParams params{ACT_PROCESS_LOOPBACK, {pid, PL_INCLUDE_TREE}};
    PROPVARIANT pv;
    PropVariantInit(&pv);
    pv.vt = VT_BLOB;
    pv.blob.cbSize = sizeof params;
    pv.blob.pBlobData = reinterpret_cast<BYTE*>(&params);
    auto* h = new ActivationHandler();
    IActivateAudioInterfaceAsyncOperation* op = nullptr;
    IAudioClient* result = nullptr;
    if (SUCCEEDED(fn(L"VAD\\Process_Loopback", __uuidof(IAudioClient), &pv, h, &op))) {
        if (WaitForSingleObject(h->done, 3000) == WAIT_OBJECT_0 && SUCCEEDED(h->hr)) result = h->client;
        if (op) op->Release();
    }
    h->Release();
    return result;
}
} // namespace

bool GameAudioCapture::start(DWORD pid, Sink sink) {
    stop();
    sink_ = std::move(sink);
    stop_ = false;
    th_ = std::thread(&GameAudioCapture::loop, this, pid);
    for (int i = 0; i < 40 && !running_; ++i) Sleep(25);
    return running_;
}

void GameAudioCapture::stop() {
    stop_ = true;
    if (th_.joinable()) th_.join();
    running_ = false;
}

void GameAudioCapture::loop(DWORD pid) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IAudioClient* ac = nullptr;
    IAudioCaptureClient* cc = nullptr;
    IMMDeviceEnumerator* en = nullptr;
    IMMDevice* dev = nullptr;
    WAVEFORMATEX* mix = nullptr;
    WAVEFORMATEX own{};
    WAVEFORMATEX* fmt = nullptr;
    std::vector<float> conv;

    if (pid) {
        ac = activateProcessLoopback(pid);
        if (ac) {
            own.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
            own.nChannels = 2;
            own.nSamplesPerSec = 48000;
            own.wBitsPerSample = 32;
            own.nBlockAlign = 8;
            own.nAvgBytesPerSec = 48000 * 8;
            if (FAILED(ac->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | 0x80000000 /*AUTOCONVERTPCM*/,
                                      200000, 0, &own, nullptr))) release(ac);
            else { fmt = &own; mode_ = "game process audio"; }
        }
    }
    if (!ac) {
        // Fall back to system loopback of the default output device, unless that
        // device is the controller itself (would feed haptics back into analysis).
        if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en)) &&
            SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) && !looksLikeDualSense(friendlyName(dev)) &&
            SUCCEEDED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&ac)) &&
            SUCCEEDED(ac->GetMixFormat(&mix)) &&
            SUCCEEDED(ac->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 200000, 0, mix, nullptr))) {
            fmt = mix;
            mode_ = "system output (loopback)";
        } else {
            release(ac);
        }
    }
    if (ac && SUCCEEDED(ac->GetService(__uuidof(IAudioCaptureClient), (void**)&cc))) {
        ac->Start();
        running_ = true;
        const bool flt = isFloatFormat(fmt);
        const int ch = fmt->nChannels;
        while (!stop_) {
            Sleep(10);
            UINT32 packet = 0;
            while (SUCCEEDED(cc->GetNextPacketSize(&packet)) && packet > 0) {
                BYTE* data = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;
                if (FAILED(cc->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) break;
                conv.resize(size_t(frames) * ch);
                if (flags & AUDCLNT_BUFFERFLAGS_SILENT) std::fill(conv.begin(), conv.end(), 0.0f);
                else if (flt) std::memcpy(conv.data(), data, conv.size() * sizeof(float));
                else for (size_t i = 0; i < conv.size(); ++i) conv[i] = reinterpret_cast<int16_t*>(data)[i] / 32768.0f;
                cc->ReleaseBuffer(frames);
                if (sink_) sink_(conv.data(), int(frames), ch, int(fmt->nSamplesPerSec));
            }
        }
        ac->Stop();
    } else {
        mode_ = "unavailable";
    }
    running_ = false;
    if (mix) CoTaskMemFree(mix);
    release(cc); release(ac); release(dev); release(en);
    CoUninitialize();
}

// ============================================================ Processes
std::vector<ProcessInfo> listProcesses() {
    std::vector<ProcessInfo> out;
    ProcessInfo fg = foregroundProcess();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return out;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof pe;
    if (Process32FirstW(snap, &pe)) {
        do {
            std::string exe = narrow(pe.szExeFile);
            std::transform(exe.begin(), exe.end(), exe.begin(), ::tolower);
            out.push_back({pe.th32ProcessID, exe, pe.th32ProcessID == fg.pid, pe.th32ProcessID == fg.pid && fg.fullscreen});
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return out;
}

ProcessInfo foregroundProcess() {
    ProcessInfo p{0, "", true, false};
    HWND w = GetForegroundWindow();
    if (!w) return p;
    GetWindowThreadProcessId(w, &p.pid);
    RECT r{};
    GetWindowRect(w, &r);
    HMONITOR mon = MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    if (GetMonitorInfoW(mon, &mi))
        p.fullscreen = r.left <= mi.rcMonitor.left && r.top <= mi.rcMonitor.top && r.right >= mi.rcMonitor.right &&
                       r.bottom >= mi.rcMonitor.bottom;
    // Exe name from a process snapshot: SenseForge never opens a handle to a game
    // process (anti-cheat friendly - it only reads the public process list).
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof pe;
        if (Process32FirstW(snap, &pe)) {
            do {
                if (pe.th32ProcessID == p.pid) {
                    p.exe = narrow(pe.szExeFile);
                    std::transform(p.exe.begin(), p.exe.end(), p.exe.begin(), ::tolower);
                    break;
                }
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }
    return p;
}

} // namespace sf::win
