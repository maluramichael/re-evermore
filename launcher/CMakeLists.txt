# re-evermore-launcher.exe: Startfenster (HANDBUCH.md Abschnitt 11), erste Fassung: ROM wählen, Karte wählen, Play.
add_executable(re_evermore_launcher WIN32 launcher.cpp settings.cpp settings.h launcher_resource.h launcher.rc launcher.manifest)
set_target_properties(re_evermore_launcher PROPERTIES OUTPUT_NAME re-evermore-launcher LINK_FLAGS "/MANIFEST:NO")
target_link_libraries(re_evermore_launcher PRIVATE evermore_engine comctl32 comdlg32 shell32)
