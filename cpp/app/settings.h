// The app's settings, stored for the current Windows user (HKEY_CURRENT_USER).
#pragma once

#include <string>

namespace tumon {

struct Settings {
    std::wstring camera;                 // chosen source camera (its name)
    // The chosen screen (its device name), empty when a camera is chosen. A chosen window is never remembered:
    // window titles can hold private things.
    std::wstring screen;
    bool useNetwork = false;         // the network camera is the chosen source
    std::wstring networkAddress;     // rtsp://host:port/path, without credentials
    std::wstring networkUser;
    std::wstring networkPassword;    // stored encrypted (DPAPI, this Windows user only)
    bool startSendingOnOpen = false;     // press Start automatically
    std::wstring language = L"auto";     // "auto", "en" or "id"
    std::wstring theme = L"light";       // "light", "dark" or "system"
    bool trayHintShown = false;          // the "still running" balloon was shown once
    bool showPreview = true;             // show the camera picture in the window while sending
};

Settings LoadSettings();
void SaveSettings(const Settings& settings);

bool IsRunAtLogin();
bool SetRunAtLogin(bool enabled);  // HKCU\...\CurrentVersion\Run; returns false if it could not be changed

}  // namespace tumon
