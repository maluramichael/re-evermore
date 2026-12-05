# re-evermore-setup.exe: Setup für Tester ohne Build (HANDBUCH.md Abschnitt 12). Bringt evermore.exe als
# re-evermore.exe mit (RCDATA), keine Spieldaten; fragt nach der eigenen ROM statt nach einem Spielordner.
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/payload-$<CONFIG>.rc"
     CONTENT "2000 RCDATA \"$<TARGET_FILE:evermore>\"\n")
add_executable(re_evermore_setup WIN32 setup.cpp setup.rc resource.h setup.manifest
               "${CMAKE_CURRENT_BINARY_DIR}/payload-$<CONFIG>.rc")
add_dependencies(re_evermore_setup evermore)
set_target_properties(re_evermore_setup PROPERTIES OUTPUT_NAME re-evermore-setup LINK_FLAGS "/MANIFEST:NO")
target_link_libraries(re_evermore_setup PRIVATE evermore_engine shell32 ole32 comdlg32)
