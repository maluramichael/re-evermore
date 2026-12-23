# re-evermore-setup.exe: Setup für Tester ohne Build (HANDBUCH.md Abschnitt 12). Bringt evermore.exe als
# re-evermore.exe und den Launcher mit (RCDATA 2000, 2001), die Lizenztexte (2002 bis 2005), keine Spieldaten; fragt nach der eigenen ROM statt nach einem Spielordner.
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/payload-$<CONFIG>.rc"
     CONTENT "2000 RCDATA \"$<TARGET_FILE:evermore>\"\n2001 RCDATA \"$<TARGET_FILE:re_evermore_launcher>\"\n2002 RCDATA \"${PROJECT_SOURCE_DIR}/LICENSE\"\n2003 RCDATA \"${PROJECT_SOURCE_DIR}/NOTICE\"\n2004 RCDATA \"${PROJECT_SOURCE_DIR}/third_party/snes_dsp/LICENSE\"\n2005 RCDATA \"${anvil_SOURCE_DIR}/third_party/archivo/OFL.txt\"\n")
add_executable(re_evermore_setup WIN32 setup.cpp setup.rc resource.h setup.manifest
               "${CMAKE_CURRENT_BINARY_DIR}/payload-$<CONFIG>.rc")
add_dependencies(re_evermore_setup evermore re_evermore_launcher)
set_target_properties(re_evermore_setup PROPERTIES OUTPUT_NAME re-evermore-setup LINK_FLAGS "/SUBSYSTEM:WINDOWS,5.01 /MANIFEST:NO /ENTRY:wWinMainCRTStartup")
# Steht schon in der .rc: Ninja (tools/check.ps1) bettete das Manifest sonst doppelt ein (CVT1100).
set_source_files_properties(setup.manifest PROPERTIES HEADER_FILE_ONLY ON)
target_link_libraries(re_evermore_setup PRIVATE evermore_engine shell32 ole32 comdlg32)
