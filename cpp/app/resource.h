// Control and resource identifiers of the Tumon app.
#pragma once

#define IDD_MAIN 100
#define IDI_TUMON 101  // the app icon (tumon.ico, made by tools/make_icon.py)

#define IDC_CAMERA_LABEL 1001
#define IDC_CAMERA 1002
#define IDC_REFRESH 1003
#define IDC_STARTSTOP 1004
#define IDC_STATUS_LABEL 1005
#define IDC_STATUS 1006
#define IDC_AUTOSTART 1007
#define IDC_RUNATLOGIN 1008
#define IDC_LANG_LABEL 1011
#define IDC_LANG 1012
#define IDC_EXIT 1013
#define IDC_PREVIEW_LABEL 1014
#define IDC_PREVIEW 1015
#define IDC_SHOWPREVIEW 1016
#define IDC_HEADER_ICON 1018
#define IDC_TITLE 1019
#define IDC_SUBTITLE 1020
#define IDC_TABS 1021
#define IDC_VIDEO_NETWORK 1022  // under the source list, when the network camera is chosen
#define IDC_GROUP_GENERAL 1023
#define IDC_GROUP_BACKGROUND 1024
#define IDC_CLOSE_NOTE 1025
#define IDC_ABOUT_LABEL 1027
#define IDC_ABOUT 1028
#define IDC_RELEASES 1029
#define IDC_PRIVACY 1030
#define IDC_NOTICES 1031
#define IDC_STEP_LABEL1 1041  // four steps, consecutive
#define IDC_STEP1 1051        // four steps, consecutive
#define IDC_TIPS_LABEL 1060
#define IDC_TIPS 1061
#define IDC_TROUBLE 1062
#define IDC_THEME_LABEL 1070
#define IDC_THEME_LIGHT 1071  // three radio buttons, consecutive
#define IDC_THEME_DARK 1072
#define IDC_THEME_SYSTEM 1073

// The pages under the tabs of the main window.
#define IDD_PAGE_VIDEO 103
#define IDD_PAGE_SETTINGS 104
#define IDD_PAGE_ABOUT 105
#define IDD_PAGE_GUIDE 106

#define IDD_NETWORK 102
#define IDC_NET_ADDRESS_LABEL 1101
#define IDC_NET_ADDRESS 1102
#define IDC_NET_USER_LABEL 1103
#define IDC_NET_USER 1104
#define IDC_NET_PASSWORD_LABEL 1105
#define IDC_NET_PASSWORD 1106
#define IDC_NET_NOTE 1107

#define IDM_TRAY_OPEN 2001
#define IDM_TRAY_STARTSTOP 2002
#define IDM_TRAY_EXIT 2003
#define IDM_TRAY_SETTINGS 2004
#define IDM_TRAY_SOURCE_FIRST 2100  // one per source, in list order
#define IDM_TRAY_SOURCE_LAST 2299

#define TUMON_VERSION_STRING "0.3.0"
#define TUMON_VERSION_RC 0,3,0,0
