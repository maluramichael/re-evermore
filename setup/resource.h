#pragma once
// Ressourcen-IDs von re-evermore-setup.exe.
#define IDD_SETUP 100
#define IDC_ROM 1001
#define IDC_BROWSE 1002
#define IDC_STATUS 1003
#define IDC_TARGET 1004
#define IDC_DESKTOP 1005
#define IDC_UNINSTALL 1006
#define IDR_PAYLOAD 2000
#define IDR_LAUNCHER 2001
#define IDR_LICENSE 2002
#define IDR_NOTICE 2003
#define IDR_THIRD_PARTY 2004
// C++ only, setup/CMakeLists.txt writes the number into the resource script (tools/sauber.py counts macros).
#ifndef RC_INVOKED
constexpr int kFontLicenseResource = 2005;
#endif
