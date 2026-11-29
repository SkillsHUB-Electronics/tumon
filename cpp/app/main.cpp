// Tumon: the app. Choose a source, press Start, and Tumon Camera shows it to TeamTalk and other apps.
//
// A Qt Widgets window (main_window.cpp) on top of the engine in cpp/src/feeder. Options: --tray starts hidden in the
// notification area.
#include <windows.h>

#include <mfapi.h>
#include <shellapi.h>

#include <QApplication>
#include <QIcon>
#include <QMessageBox>

#include "main_window.h"
#include "settings.h"

namespace {

constexpr wchar_t kInstanceMutex[] = L"Local\\TumonApp";  // the installer waits for it too (AppMutex)

}  // namespace

int APIENTRY wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ LPWSTR commandLine, _In_ int) {
    const bool startHidden = wcsstr(commandLine, L"--tray") != nullptr;

    // Only one Tumon: a second start asks the first to show its window.
    HANDLE instance = CreateMutexW(nullptr, FALSE, kInstanceMutex);
    if (instance && GetLastError() == ERROR_ALREADY_EXISTS) {
        AllowSetForegroundWindow(ASFW_ANY);
        PostMessageW(HWND_BROADCAST, tumon::ui::ShowMessageId(), 0, 0);
        return 0;
    }

    int argc = __argc;
    QApplication app(argc, __argv);
    QApplication::setApplicationName("Tumon");
    QApplication::setWindowIcon(QIcon(":/art/logo.png"));
    QApplication::setQuitOnLastWindowClosed(false);

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);  // Qt has usually started COM already
    if (FAILED(MFStartup(MF_VERSION))) {
        QMessageBox::critical(nullptr, "Tumon", "Tumon could not start Windows Media Foundation.");
        return 1;
    }

    int result = 0;
    {
        tumon::ui::MainWindow window(tumon::LoadSettings());
        if (!startHidden) window.show();
        window.AutoStart();
        window.AutoCheckUpdates();
        result = QApplication::exec();
    }
    MFShutdown();
    CoUninitialize();
    if (instance) CloseHandle(instance);
    return result;
}
