# re-evermore-setup.exe on anvil::setup (docs/setup.md of anvil): our two programs and the licence texts, no game data.
# NAME is also the Apps entry that the launcher reads. tools/build_setup.py lists the same files for the portable zip.
anvil_add_setup(re_evermore_setup NAME re-evermore VERSION ${EVERMORE_VERSION}
  ENGINE evermore ENGINE_NAME re-evermore.exe
  LAUNCHER re_evermore_launcher LAUNCHER_NAME re-evermore-launcher.exe
  FILES "${PROJECT_SOURCE_DIR}/LICENSE=LICENSE.txt" "${PROJECT_SOURCE_DIR}/NOTICE=NOTICE.txt"
    "${PROJECT_SOURCE_DIR}/third_party/snes_dsp/LICENSE=LICENSE-third-party.txt"
    "${anvil_SOURCE_DIR}/third_party/archivo/OFL.txt=LICENSE-font.txt"
  ICON "${PROJECT_SOURCE_DIR}/app/evermore.ico" SOURCES setup.cpp)
target_link_libraries(re_evermore_setup PRIVATE evermore_engine)
