// All user-visible texts, English and Bahasa Indonesia. Add a string to BOTH tables.
// "&" marks the keyboard shortcut (Alt + letter).
#pragma once

namespace tumon {

struct Strings {
    const wchar_t* cameraLabel;
    const wchar_t* refresh;
    const wchar_t* start;
    const wchar_t* stop;
    const wchar_t* statusLabel;
    const wchar_t* autoStart;
    const wchar_t* runAtLogin;
    const wchar_t* helpLabel;
    const wchar_t* help;
    const wchar_t* languageLabel;
    const wchar_t* languageAuto;
    const wchar_t* exitButton;
    const wchar_t* trayOpen;
    const wchar_t* trayExit;
    const wchar_t* stillRunningTitle;
    const wchar_t* stillRunningText;

    const wchar_t* statusStopped;
    const wchar_t* statusWaiting;
    const wchar_t* statusStreaming;     // %s camera, %u width, %u height
    const wchar_t* statusRate;          // %.0f pictures per second
    const wchar_t* statusProblem;       // %08X error
    const wchar_t* statusMissing;
    const wchar_t* statusAlreadyRunning;
    const wchar_t* statusNotInstalled;
    const wchar_t* statusNoCamera;

    const wchar_t* previewLabel;
    const wchar_t* showPreview;
    const wchar_t* previewStopped;
    const wchar_t* previewOff;
    const wchar_t* previewWaiting;
    const wchar_t* previewShowing;     // %s camera
    const wchar_t* statusPreviewOnly;  // %s source, %u width, %u height

    const wchar_t* sourceMainScreen;  // %d number, %d width, %d height
    const wchar_t* sourceScreen;      // %d number, %d width, %d height
    const wchar_t* sourceWindow;      // %s window title
    const wchar_t* statusWaitingScreen;
    const wchar_t* statusCaptureProblem;  // %08X error
    const wchar_t* statusWindowGone;
    const wchar_t* statusMinimized;
    const wchar_t* statusSourceChanged;

    const wchar_t* sourceNetwork;
    const wchar_t* networkButton;
    const wchar_t* networkTitle;
    const wchar_t* networkAddress;
    const wchar_t* networkUser;
    const wchar_t* networkPassword;
    const wchar_t* networkNote;
    const wchar_t* cancel;
    const wchar_t* networkBadAddress;
    const wchar_t* statusConnecting;
    const wchar_t* statusNetworkProblem;

    const wchar_t* subtitle;
    const wchar_t* tabVideo;
    const wchar_t* tabSettings;
    const wchar_t* tabAbout;
    const wchar_t* groupGeneral;
    const wchar_t* groupBackground;
    const wchar_t* groupNetwork;
    const wchar_t* closeNote;
    const wchar_t* traySource;
    const wchar_t* traySettings;
    const wchar_t* stateStopped;  // one or two words shown after "Status:"
    const wchar_t* stateReady;
    const wchar_t* stateSending;
    const wchar_t* statePreview;
    const wchar_t* stateProblem;
    const wchar_t* aboutLabel;
    const wchar_t* aboutText;    // %hs version
    const wchar_t* aboutFfmpeg;
    const wchar_t* aboutKeys;
    const wchar_t* releasesButton;
    const wchar_t* privacyButton;
    const wchar_t* noticesButton;
};

inline const Strings kEnglish = {
    L"Video sour&ce:",
    L"&Refresh list",
    L"&Start",
    L"S&top",
    L"S&tatus:",
    L"Start sending when &Tumon opens",
    L"Open Tumon when I sign in to &Windows",
    L"TeamTalk &setup:",
    L"In TeamTalk open Preferences, Video Capture.\r\nVideo Capture Device: Tumon Camera.\r\n"
    L"Video Resolution: 640x480, FPS 30. Image Format: YUY2.\r\nThen turn on video transmission.",
    L"&Language:",
    L"Same as Windows",
    L"E&xit",
    L"&Open Tumon",
    L"E&xit",
    L"Tumon is still running",
    L"Tumon is in the notification area. Open it there, or choose Exit to stop it.",

    L"Stopped. Press Start to send your video to TeamTalk.",
    L"Ready. Your camera turns on when an app (such as TeamTalk) uses Tumon Camera.",
    L"Sending %s at %ux%u.",
    L" About %.0f pictures per second.",
    L"The camera could not be used (error 0x%08X). Tumon will try again. Check Windows Settings, Privacy, Camera, "
    L"and close other apps that use this camera.",
    L"The chosen camera is not connected. Tumon is looking for it.",
    L"Another Tumon program is already sending a camera. Close it first.",
    L"Tumon Camera is not installed on this PC. Run the Tumon installer again.",
    L"No video source found. Connect a camera, then choose Refresh list.",

    L"Preview:",
    L"Show pre&view",
    L"Press Start to see the picture.",
    L"Preview is turned off.",
    L"Waiting for the picture...",
    L"Preview of %s",
    L"%s is on at %ux%u for the preview. No app is using Tumon Camera yet.",

    L"Screen %d, main (%dx%d)",
    L"Screen %d (%dx%d)",
    L"Window: %s",
    L"Ready. Sharing starts when an app (such as TeamTalk) uses Tumon Camera.",
    L"The screen or window could not be captured (error 0x%08X). Tumon will try again.",
    L"The chosen window is closed. Choose another source and press Start.",
    L"The shared window is minimized, so the picture does not change. Restore the window.",
    L"Source changed and sending stopped. Press Start to share the new source.",

    L"Network camera (RTSP)",
    L"Network camera setti&ngs...",
    L"Network camera",
    L"&Address (for example rtsp://192.168.1.20:554/stream1):",
    L"Camera &user name:",
    L"Camera &password:",
    L"Use the camera's own account. The password is stored encrypted for your Windows user. "
    L"Network video is read with FFmpeg (LGPL 2.1 or later).",
    L"Cancel",
    L"The address must start with rtsp:// and must not contain the user name or password. Type those in their boxes.",
    L"Connecting to the network camera...",
    L"The network camera cannot be reached, or refused the user name or password. Tumon will try again. Check the "
    L"address, the camera account, and that the camera is on the same network.",

    L"Virtual camera for TeamTalk",
    L"Video",
    L"Settings",
    L"About",
    L"General",
    L"Background and startup",
    L"Network camera (RTSP)",
    L"Closing the window hides Tumon in the notification area.",
    L"Video so&urce",
    L"Settin&gs...",
    L"Stopped",
    L"Ready",
    L"Sending",
    L"Preview only",
    L"Problem",
    L"A&bout Tumon:",
    L"Tumon %hs\r\nA virtual camera for Windows 11 that TeamTalk can use.\r\nBy SkillsHUB Electronics. "
    L"Source code under the MIT License.",
    L"FFmpeg (LGPL 2.1 or later) is included for network cameras.",
    L"Keyboard:\r\nAlt with an underlined letter chooses a control.\r\nCtrl+Tab and Ctrl+Shift+Tab change the tab."
    L"\r\nF5 reloads the list of sources.\r\nEsc hides the window.",
    L"&Releases page",
    L"&Privacy policy",
    L"Third-party &notices",
};

inline const Strings kIndonesian = {
    L"Sumber &video:",
    L"Muat &ulang daftar",
    L"&Mulai",
    L"&Hentikan",
    L"S&tatus:",
    L"Langsung &kirim saat Tumon dibuka",
    L"Buka Tumon saat saya masuk ke &Windows",
    L"Pengaturan Team&Talk:",
    L"Di TeamTalk buka Preferences, Video Capture.\r\nVideo Capture Device: Tumon Camera.\r\n"
    L"Video Resolution: 640x480, FPS 30. Image Format: YUY2.\r\nLalu aktifkan transmisi video.",
    L"&Bahasa:",
    L"Sama dengan Windows",
    L"K&eluar",
    L"&Buka Tumon",
    L"K&eluar",
    L"Tumon masih berjalan",
    L"Tumon ada di area notifikasi. Buka dari sana, atau pilih Keluar untuk menghentikannya.",

    L"Berhenti. Tekan Mulai untuk mengirim video Anda ke TeamTalk.",
    L"Siap. Kamera Anda menyala saat ada aplikasi (misalnya TeamTalk) memakai Tumon Camera.",
    L"Mengirim %s pada %ux%u.",
    L" Sekitar %.0f gambar per detik.",
    L"Kamera tidak dapat dipakai (kesalahan 0x%08X). Tumon akan mencoba lagi. Periksa Pengaturan Windows, Privasi, "
    L"Kamera, dan tutup aplikasi lain yang memakai kamera ini.",
    L"Kamera yang dipilih tidak tersambung. Tumon sedang mencarinya.",
    L"Program Tumon lain sudah mengirim kamera. Tutup dulu program itu.",
    L"Tumon Camera belum terpasang di PC ini. Jalankan lagi pemasang Tumon.",
    L"Sumber video tidak ditemukan. Sambungkan kamera, lalu pilih Muat ulang daftar.",

    L"Pratinjau:",
    L"Tampilkan prat&injau",
    L"Tekan Mulai untuk melihat gambarnya.",
    L"Pratinjau dimatikan.",
    L"Menunggu gambar...",
    L"Pratinjau %s",
    L"%s menyala pada %ux%u untuk pratinjau. Belum ada aplikasi yang memakai Tumon Camera.",

    L"Layar %d, utama (%dx%d)",
    L"Layar %d (%dx%d)",
    L"Jendela: %s",
    L"Siap. Berbagi dimulai saat ada aplikasi (misalnya TeamTalk) memakai Tumon Camera.",
    L"Layar atau jendela tidak dapat ditangkap (kesalahan 0x%08X). Tumon akan mencoba lagi.",
    L"Jendela yang dipilih sudah ditutup. Pilih sumber lain lalu tekan Mulai.",
    L"Jendela yang dibagikan sedang diminimalkan, jadi gambarnya tidak berubah. Tampilkan lagi jendelanya.",
    L"Sumber diganti dan pengiriman dihentikan. Tekan Mulai untuk membagikan sumber baru.",

    L"Kamera jaringan (RTSP)",
    L"Pe&ngaturan kamera jaringan...",
    L"Kamera jaringan",
    L"&Alamat (misalnya rtsp://192.168.1.20:554/stream1):",
    L"Nama peng&guna kamera:",
    L"Kata &sandi kamera:",
    L"Pakai akun milik kamera. Kata sandi disimpan terenkripsi untuk pengguna Windows Anda. "
    L"Video jaringan dibaca dengan FFmpeg (LGPL 2.1 atau lebih baru).",
    L"Batal",
    L"Alamat harus diawali rtsp:// dan tidak boleh berisi nama pengguna atau kata sandi. Isikan di kotaknya masing-masing.",
    L"Menghubungi kamera jaringan...",
    L"Kamera jaringan tidak dapat dihubungi, atau menolak nama pengguna atau kata sandi. Tumon akan mencoba lagi. "
    L"Periksa alamat, akun kamera, dan pastikan kamera ada di jaringan yang sama.",

    L"Kamera virtual untuk TeamTalk",
    L"Video",
    L"Pengaturan",
    L"Tentang",
    L"Umum",
    L"Latar belakang dan mulai otomatis",
    L"Kamera jaringan (RTSP)",
    L"Menutup jendela menyembunyikan Tumon di area notifikasi.",
    L"Sumber &video",
    L"Penga&turan...",
    L"Berhenti",
    L"Siap",
    L"Mengirim",
    L"Hanya pratinjau",
    L"Bermasalah",
    L"T&entang Tumon:",
    L"Tumon %hs\r\nKamera virtual untuk Windows 11 yang bisa dipakai TeamTalk.\r\nOleh SkillsHUB Electronics. "
    L"Kode sumber berlisensi MIT.",
    L"FFmpeg (LGPL 2.1 atau lebih baru) disertakan untuk kamera jaringan.",
    L"Keyboard:\r\nAlt dan huruf bergaris bawah memilih kontrol.\r\nCtrl+Tab dan Ctrl+Shift+Tab pindah tab."
    L"\r\nF5 memuat ulang daftar sumber.\r\nEsc menyembunyikan jendela.",
    L"&Halaman rilis",
    L"Kebijakan &privasi",
    L"&Lisensi pihak ketiga",
};

}  // namespace tumon
