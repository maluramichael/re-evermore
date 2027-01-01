# evermore.exe: the engine. M0 opens an empty window and checks a ROM on request (-rom).
if(WIN32)
  add_executable(evermore WIN32 main.cpp options.cpp options.h evermore.rc evermore.manifest)
  set_target_properties(evermore PROPERTIES LINK_FLAGS "/SUBSYSTEM:WINDOWS,5.01 /LARGEADDRESSAWARE /MANIFEST:NO /ENTRY:wWinMainCRTStartup")
  # Already in the .rc: Ninja (tools/check.py) would otherwise embed the manifest twice (CVT1100).
  set_source_files_properties(evermore.manifest PROPERTIES HEADER_FILE_ONLY ON)
else()
  add_executable(evermore main.cpp options.cpp options.h)
endif()
target_link_libraries(evermore PRIVATE evermore_engine anvil::core)
re_reserve_windows_names(evermore)
