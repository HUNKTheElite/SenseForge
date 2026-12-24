// Runs the real DualSenseHid code against a stand-in controller: the Windows
// device calls are redirected to fakes, and the "device" is a named pipe that
// sends input reports and receives output reports like the hardware does.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <setupapi.h>
#include <cfgmgr32.h>
extern "C" {
#include <hidsdi.h>
#include <hidpi.h>
}
#include <atomic>
#include <cstdio>
#include <map>
#include <string>
#include <thread>
#include <vector>

struct Dev { std::wstring path; USHORT pid, in, out; DWORD err; };
struct Node { std::wstring id; ULONG problem; };
static std::vector<Dev> g_devs;
static std::vector<Node> g_nodes;
static std::map<HANDLE, Dev> g_open;
static bool g_nodeList = false;

static HDEVINFO WINAPI fClass(const GUID* g, PCWSTR, HWND, DWORD) { g_nodeList = !g; return HDEVINFO(1); }
static BOOL WINAPI fDestroy(HDEVINFO) { return TRUE; }
static BOOL WINAPI fEnumIf(HDEVINFO, PSP_DEVINFO_DATA, const GUID*, DWORD i, PSP_DEVICE_INTERFACE_DATA d) { d->Reserved = i; return i < g_devs.size(); }
static BOOL WINAPI fDetail(HDEVINFO, PSP_DEVICE_INTERFACE_DATA d, PSP_DEVICE_INTERFACE_DETAIL_DATA_W o, DWORD n, PDWORD need, PSP_DEVINFO_DATA) {
    const std::wstring& p = g_devs[d->Reserved].path;
    DWORD want = DWORD(sizeof(DWORD) + (p.size() + 1) * 2);
    if (need) *need = want;
    if (!o || n < want) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return FALSE; }
    if (o->cbSize != sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) return FALSE;
    memcpy(o->DevicePath, p.c_str(), (p.size() + 1) * 2);
    return TRUE;
}
static BOOL WINAPI fEnumInfo(HDEVINFO, DWORD i, PSP_DEVINFO_DATA d) { d->DevInst = i; return i < g_nodes.size(); }
static BOOL WINAPI fId(HDEVINFO, PSP_DEVINFO_DATA d, PWSTR o, DWORD n, PDWORD) { lstrcpynW(o, g_nodes[d->DevInst].id.c_str(), int(n)); return TRUE; }
static CONFIGRET WINAPI fStatus(PULONG s, PULONG p, DWORD i, ULONG) { *p = g_nodes[i].problem; *s = *p ? DN_HAS_PROBLEM : 0; return CR_SUCCESS; }
static const wchar_t* PIPE = L"\\\\.\\pipe\\senseforge_fake_pad";
static HANDLE WINAPI fCreate(LPCWSTR path, DWORD acc, DWORD share, LPSECURITY_ATTRIBUTES, DWORD disp, DWORD fl, HANDLE) {
    for (auto& d : g_devs) if (d.path == path) {
        if (d.err) { SetLastError(d.err); return INVALID_HANDLE_VALUE; }
        HANDLE h = CreateFileW(PIPE, acc, 0, nullptr, disp, fl, nullptr);
        (void)share;
        if (h != INVALID_HANDLE_VALUE) { DWORD m = PIPE_READMODE_MESSAGE; SetNamedPipeHandleState(h, &m, nullptr, nullptr); g_open[h] = d; }
        return h;
    }
    SetLastError(ERROR_FILE_NOT_FOUND);
    return INVALID_HANDLE_VALUE;
}
static BOOLEAN NTAPI fAttr(HANDLE h, PHIDD_ATTRIBUTES a) { a->VendorID = 0x054C; a->ProductID = g_open[h].pid; return TRUE; }
static BOOLEAN NTAPI fPre(HANDLE h, PHIDP_PREPARSED_DATA* p) { *p = PHIDP_PREPARSED_DATA(h); return TRUE; }
static BOOLEAN NTAPI fFree(PHIDP_PREPARSED_DATA) { return TRUE; }
static NTSTATUS NTAPI fCaps(PHIDP_PREPARSED_DATA p, PHIDP_CAPS c) { Dev& d = g_open[HANDLE(p)]; c->UsagePage = 1; c->Usage = 5; c->InputReportByteLength = d.in; c->OutputReportByteLength = d.out; return 0; }
static BOOLEAN NTAPI fFeat(HANDLE, PVOID b, ULONG n) { auto* u = static_cast<uint8_t*>(b); if (u[0] == 0x20 && n >= 46) { u[44] = 0x15; u[45] = 2; } return TRUE; }

#define SetupDiGetClassDevsW fClass
#define SetupDiDestroyDeviceInfoList fDestroy
#define SetupDiEnumDeviceInterfaces fEnumIf
#define SetupDiGetDeviceInterfaceDetailW fDetail
#define SetupDiEnumDeviceInfo fEnumInfo
#define SetupDiGetDeviceInstanceIdW fId
#define CM_Get_DevNode_Status fStatus
#define CreateFileW fCreate
#define HidD_GetAttributes fAttr
#define HidD_GetPreparsedData fPre
#define HidD_FreePreparsedData fFree
#define HidP_GetCaps fCaps
#define HidD_GetFeature fFeat
#include "../src/platform/win/win_platform.cpp"
#undef CreateFileW

using namespace sf;
static int fails = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++fails; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

// The other end of the cable.
struct Pad {
    HANDLE p; std::thread rd, wr; std::atomic<bool> stop{false}; std::atomic<int> reports{0}, lastId{0}, lastLen{0};
    Pad(int len) {
        p = CreateNamedPipeW(PIPE, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE, 1, 65536, 65536, 0, nullptr);
        wr = std::thread([=] {
            std::vector<uint8_t> r(size_t(len), 0);
            int o = len == 64 ? 1 : 2;
            r[0] = len == 64 ? 0x01 : 0x31;
            r[size_t(o)] = 200; r[size_t(o + 4)] = 77; r[size_t(o + 52)] = 0x08;
            while (!stop) { io(r.data(), DWORD(r.size()), true); Sleep(5); }
        });
        rd = std::thread([=] { uint8_t b[1024]; while (!stop) { DWORD n = io(b, sizeof b, false); if (n) { lastId = b[0]; lastLen = int(n); ++reports; } else Sleep(5); } });
    }
    DWORD io(uint8_t* b, DWORD n, bool w) {
        OVERLAPPED ov{}; ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        DWORD got = 0;
        BOOL ok = w ? WriteFile(p, b, n, &got, &ov) : ReadFile(p, b, n, &got, &ov);
        if (!ok && GetLastError() == ERROR_IO_PENDING) { if (WaitForSingleObject(ov.hEvent, 100)) CancelIoEx(p, &ov); ok = GetOverlappedResult(p, &ov, &got, TRUE); }
        CloseHandle(ov.hEvent);
        return ok ? got : 0;
    }
    void unplug() { if (stop.exchange(true)) return; rd.join(); wr.join(); DisconnectNamedPipe(p); CloseHandle(p); }
    ~Pad() { unplug(); }
};

int main() {
    const std::wstring USB = L"\\\\?\\HID#VID_054C&PID_0CE6&MI_03#8&1&0&0000#{4d1e55b2-f16f-11cf-88cb-001111000030}";
    const std::wstring BT = L"\\\\?\\hid#{00001124-0000-1000-8000-00805f9b34fb}_vid&0002054c_pid&0ce6#9&1#{4d1e55b2}";
    const std::wstring MOUSE = L"\\\\?\\hid#vid_046d&pid_c332#1";
    win::DualSenseHid hid;
    auto why = [&] { ControllerProbe p = hid.probe(); win::probeDevices(p); return connectIssue(p); };

    CHECK(!hid.open() && why() == ConnectIssue::NothingFound);
    g_nodes = {{L"USB\\VID_0000&PID_0002\\5", 43}};
    CHECK(!hid.open() && why() == ConnectIssue::UsbFailed);
    g_nodes = {{L"HID\\VID_054C&PID_05C4\\1", 0}};
    CHECK(!hid.open() && why() == ConnectIssue::OtherController);
    g_nodes = {{L"USB\\VID_054C&PID_0CE6&MI_00\\1", 0}};
    CHECK(!hid.open() && why() == ConnectIssue::NotReady);
    g_nodes.push_back({L"HID\\VID_054C&PID_0CE6&MI_03\\1", 22});
    CHECK(!hid.open() && why() == ConnectIssue::Disabled);
    g_nodes.pop_back();
    g_devs = {{MOUSE, 1, 8, 0, 0}, {USB, 0x0CE6, 64, 48, ERROR_ACCESS_DENIED}};
    CHECK(!hid.open() && why() == ConnectIssue::Hidden);
    g_devs[1].err = ERROR_SHARING_VIOLATION;
    CHECK(!hid.open() && why() == ConnectIssue::Locked);

    g_devs[1].err = 0;
    for (int out : {48, 64}) {   // DualSense and Edge report sizes
        g_devs[1].out = USHORT(out);
        Pad pad(64);
        CHECK(hid.open() && hid.transport() == Transport::Usb && hid.firmware().valid);
        Sleep(300);
        InputState in = hid.input();
        CHECK(in.valid && in.lx == 200 && in.l2 == 77 && in.battery == 85);
        OutputState o; o.r = 255;
        CHECK(hid.write(o));
        Sleep(200);
        CHECK(pad.reports > 0 && pad.lastId == 0x02 && pad.lastLen == out);
        CHECK(!hid.lost());
        pad.unplug();
        Sleep(1200);
        CHECK(hid.lost());        // noticed without any writes
        hid.close();
    }
    {   // plugged back in
        Pad pad(64);
        CHECK(hid.open() && !hid.lost());
        hid.close();
    }
    {   // paired by Bluetooth, then the cable goes in: both are listed, USB wins
        g_devs = {{BT, 0x0CE6, 78, 547, 0}};
        Pad pad(78);
        CHECK(hid.open() && hid.transport() == Transport::Bluetooth && !win::DualSenseHid::usbAvailable());
        Sleep(300);
        CHECK(hid.input().valid && hid.input().lx == 200);
        hid.close();
    }
    g_devs = {{BT, 0x0CE6, 78, 547, 0}, {USB, 0x0CE6, 64, 48, 0}};
    {
        Pad pad(64);
        CHECK(win::DualSenseHid::usbAvailable() && hid.open() && hid.transport() == Transport::Usb);
        hid.close();
    }
    std::printf("%d/%d controller checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
