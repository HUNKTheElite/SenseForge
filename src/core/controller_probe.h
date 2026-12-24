// SenseForge - explains why no controller is connected. The Windows layer fills
// ControllerProbe from public device lists; this part is portable and tested.
#pragma once
#include <cstdint>
#include <string>

namespace sf {

struct ControllerProbe {
    bool hidFound = false;       // Windows lists a DualSense gamepad
    uint32_t openError = 0;      // why it could not be opened (0 = it opened but is not usable)
    bool deviceFound = false;    // any DualSense device node, e.g. only its audio part
    uint32_t problem = 0;        // Device Manager problem code on a DualSense node
    uint16_t otherSonyPid = 0;   // some other Sony device is attached
    bool usbFailed = false;      // a USB device failed to identify itself
    std::string blocker;         // running controller tool, if any
};

enum class ConnectIssue { None, NothingFound, Locked, Hidden, Disabled, NotReady, OtherController, UsbFailed };

ConnectIssue connectIssue(const ControllerProbe& p);
std::string connectAdvice(const ControllerProbe& p);    // for the person, on the Home page
std::string connectDetails(const ControllerProbe& p);   // for the Activity list

// Interface paths look like \\?\hid#vid_054c&pid_0ce6... (USB) or
// \\?\hid#{00001124-...}_vid&0002054c_pid&0ce6... (Bluetooth). Lower case.
enum class PathKind { Other, Usb, Bluetooth };
PathKind dualSensePath(const std::wstring& lowerPath);

} // namespace sf
