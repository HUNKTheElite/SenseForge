#include "controller_probe.h"
#include <cstdio>

namespace sf {

ConnectIssue connectIssue(const ControllerProbe& p) {
    if (p.problem == 22) return ConnectIssue::Disabled;
    if (p.hidFound && p.openError == 32) return ConnectIssue::Locked;      // ERROR_SHARING_VIOLATION
    if (p.hidFound && p.openError == 5) return ConnectIssue::Hidden;       // ERROR_ACCESS_DENIED
    if (p.hidFound || p.deviceFound || p.problem) return ConnectIssue::NotReady;
    if (p.otherSonyPid) return ConnectIssue::OtherController;
    if (p.usbFailed) return ConnectIssue::UsbFailed;
    return ConnectIssue::NothingFound;
}

std::string connectAdvice(const ControllerProbe& p) {
    const std::string who = p.blocker.empty() ? "another controller app" : p.blocker;
    switch (connectIssue(p)) {
        case ConnectIssue::Locked:
            return "Your controller is plugged in, but " + who + " has locked it. Close that app, including its tray icon, then plug the controller in again.";
        case ConnectIssue::Hidden:
            return "Your controller is plugged in, but " + who + " is hiding it. If you use HidHide, add SenseForge to its list of allowed apps.";
        case ConnectIssue::Disabled:
            return "Your controller is turned off in Windows. Open Device Manager, find it under Human Interface Devices and choose Enable device.";
        case ConnectIssue::NotReady:
            return "Windows sees your controller but hasn't set it up as a gamepad. Unplug it, restart the PC, then plug it into a different USB port.";
        case ConnectIssue::OtherController:
            return p.blocker.empty() ? "A different Sony controller is connected. SenseForge works with the PS5 DualSense and DualSense Edge."
                                     : "Windows shows a different Sony controller. " + p.blocker + " may be replacing yours. Close it, then plug the controller in again.";
        case ConnectIssue::UsbFailed:
            return "A USB device was plugged in, but Windows couldn't read it. Try a different cable or USB port.";
        default:
            return "Plug in a DualSense by USB for full haptics. If nothing happens, try another cable, as some only charge. Bluetooth gives standard rumble.";
    }
}

std::string connectDetails(const ControllerProbe& p) {
    static const char* names[] = {"none", "nothing found", "locked", "hidden", "disabled", "not ready", "other Sony device", "USB failed"};
    char b[200];
    std::snprintf(b, sizeof b, "No controller: %s (gamepad %d, open error %u, device %d, problem %u, other %04X, USB failed %d)", names[int(connectIssue(p))],
                  p.hidFound, unsigned(p.openError), p.deviceFound, unsigned(p.problem), p.otherSonyPid, p.usbFailed);
    return b + (p.blocker.empty() ? std::string() : ", running: " + p.blocker);
}

PathKind dualSensePath(const std::wstring& s) {
    auto has = [&](const wchar_t* t) { return s.find(t) != std::wstring::npos; };
    if (has(L"vid_054c&pid_0ce6") || has(L"vid_054c&pid_0df2")) return PathKind::Usb;
    if (has(L"054c_pid&0ce6") || has(L"054c_pid&0df2")) return PathKind::Bluetooth;
    return PathKind::Other;
}

} // namespace sf
