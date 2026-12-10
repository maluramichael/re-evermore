#pragma once
// Ressourcen-IDs von re-evermore-launcher.exe.
#define IDD_LAUNCHER 100
#define IDC_ROM 1001
#define IDC_BROWSE 1002
#define IDC_STATUS 1003
#define IDC_ROOM 1004
#define IDC_SKIP 1005
#define IDC_TABS 1006
#define IDC_HZ 1007
#define IDC_MODE 1008
#define IDC_BORDERS 1009
#define IDC_INTEGER 1010
#define IDC_RENDERER 1011
#define IDC_KEYS 1012
#define IDC_START 1013
#define IDC_GOTO 1014
#define IDC_KEYFILE 1015
#define IDC_SPEED 1016
#define IDC_LOAD 1017
#define IDC_SRAM 1018
#define IDC_BACKGROUND 1019
#define IDC_QUIT 1030
#define IDC_SHOT 1031
#define IDC_SHOT_AT 1032
#define IDC_SHOTS 1033
#define IDC_L_HZ 1020
#define IDC_L_MODE 1021
#define IDC_L_BORDERS 1022
#define IDC_L_RENDERER 1023
#define IDC_L_ROOM 1024
#define IDC_L_START 1025
#define IDC_L_GOTO 1026
#define IDC_L_KEYFILE 1027
#define IDC_L_SPEED 1028
#define IDC_L_LOAD 1029
#define IDC_L_SRAM 1034
#define IDC_L_QUIT 1035
#define IDC_L_SHOT 1036
#define IDC_L_SHOT_AT 1037
#define IDC_L_SHOTS 1038
#define IDC_AUTOPILOT 1039
#define IDC_L_AUTOPILOT 1040
#define IDC_GODMODE 1041
#define IDC_SHOWCASE 1042
#define IDC_SHOWCASE_SOUND 1043
#define IDC_SHOWCASE_WINDOW 1044
#define IDC_L_SHOWCASE_WINDOW 1045
#define IDC_SHOWCASE_SPEED 1046
#define IDC_L_SHOWCASE_SPEED 1047
#define IDC_SHOWCASE_HOLD 1048
// Nur C++ braucht diese als Konstante (die Basis von tools/sauber.py zählt Makros); die .rc nennt 1049 bis 1059 als
// Zahl.
#ifndef RC_INVOKED
constexpr int kMenuKeyControl = 1049;
constexpr int kMenuKeyLabel = 1050;
constexpr int kWideControl = 1051;  // 1051 bis 1057 stehen in der .rc als Zahl, tests/test_launcher.cpp prüft es
constexpr int kRecordControl = 1058;
constexpr int kRecordLabel = 1059;
constexpr int kHudControl = 1052;
constexpr int kHudLabel = 1053;
constexpr int kUiScaleControl = 1054;
constexpr int kUiScaleLabel = 1055;
constexpr int kLanguageControl = 1056;
constexpr int kLanguageLabel = 1057;
#endif
