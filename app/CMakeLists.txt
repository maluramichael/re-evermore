# evermore.exe: die Engine. M0 öffnet ein leeres Fenster und prüft auf Wunsch eine ROM (-rom).
add_executable(evermore WIN32 main.cpp options.cpp options.h evermore.rc evermore.manifest)
target_link_libraries(evermore PRIVATE evermore_engine)
set_target_properties(evermore PROPERTIES LINK_FLAGS "/MANIFEST:NO")
