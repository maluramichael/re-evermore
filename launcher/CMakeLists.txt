# re-evermore-launcher.exe: Startfenster (HANDBUCH.md Abschnitt 11), erste Fassung: ROM wählen, Karte wählen, Play.
add_executable(re_evermore_launcher WIN32 launcher.cpp settings.cpp settings.h launcher_resource.h launcher.rc launcher.manifest)
set_target_properties(re_evermore_launcher PROPERTIES OUTPUT_NAME re-evermore-launcher LINK_FLAGS "/SUBSYSTEM:WINDOWS,5.01 /MANIFEST:NO /ENTRY:wWinMainCRTStartup")
# Steht schon in der .rc: Ninja (tools/check.ps1) bettete das Manifest sonst doppelt ein (CVT1100).
set_source_files_properties(launcher.manifest PROPERTIES HEADER_FILE_ONLY ON)
target_link_libraries(re_evermore_launcher PRIVATE evermore_engine comctl32 comdlg32 shell32)
