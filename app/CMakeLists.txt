# evermore.exe: die Engine. M0 öffnet ein leeres Fenster und prüft auf Wunsch eine ROM (-rom).
if(WIN32)
  add_executable(evermore WIN32 main.cpp options.cpp options.h evermore.rc evermore.manifest)
  set_target_properties(evermore PROPERTIES LINK_FLAGS "/SUBSYSTEM:WINDOWS,5.01 /LARGEADDRESSAWARE /MANIFEST:NO /ENTRY:wWinMainCRTStartup")
  # Steht schon in der .rc: Ninja (tools/check.ps1) bettete das Manifest sonst doppelt ein (CVT1100).
  set_source_files_properties(evermore.manifest PROPERTIES HEADER_FILE_ONLY ON)
else()
  add_executable(evermore main.cpp options.cpp options.h)
endif()
target_link_libraries(evermore PRIVATE evermore_engine anvil::core)
re_reserve_windows_names(evermore)
