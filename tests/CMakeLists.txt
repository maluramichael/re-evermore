# evermore_test.exe <rom-ordner> [filter]: alle Testfälle. Fälle mit ROM-Daten (EVERMORE_TEST_DATA) laufen nur,
# wenn im Ordner "Secret of Evermore (Europe).sfc" liegt, sonst gelten sie als übersprungen (HANDBUCH.md Abschnitt 13).
add_executable(evermore_test main.cpp check.h support.cpp support.h test_core.cpp test_cpp17.cpp test_rom.cpp test_room.cpp
               test_gfx.cpp test_gfx_dump.cpp test_field.cpp
               test_title.cpp test_script.cpp test_script_figures.cpp mini_rom.h test_color_cycles.cpp test_intro.cpp test_demo.cpp test_text.cpp test_name_entry.cpp test_save.cpp test_game.cpp test_dev_slots.cpp game_support.cpp game_support.h test_e2e.cpp test_e2e_load.cpp test_e2e_dog.cpp e2e_run.cpp e2e_run.h test_playthrough.cpp test_escape.cpp test_flight.cpp e2e_compare.cpp e2e_compare.h e2e_trace.cpp e2e_trace.h test_e2e_units.cpp test_field_play.cpp
               test_sprite.cpp test_movement.cpp test_player.cpp test_hud_charge.cpp test_tinker.cpp
               test_combat.cpp test_fight.cpp test_sterling.cpp test_death.cpp test_attacks.cpp test_script_spell.cpp test_spawners.cpp test_finds.cpp test_village.cpp test_built_message.cpp probe_run.h fight_frames.h e2e_fight.cpp e2e_fight.h
               e2e_jungle.cpp e2e_jungle.h
               test_audio.cpp test_audio_slice.cpp test_audio_game.cpp test_victory_audio.cpp audio_compare.cpp audio_compare.h audio_oracle.cpp audio_oracle.h
               test_speed.cpp test_menu.cpp test_internal_menu.cpp test_menu_ui.cpp test_teleport.cpp
               test_teleport_act.cpp test_teleport_palette.cpp test_ivory_doors.cpp test_wide.cpp test_autopilot.cpp
               test_launcher.cpp test_gamepad.cpp test_performance.cpp test_reports.cpp program_run.cpp program_run.h
               test_broken_files.cpp test_ring.cpp test_ring_oracle.cpp test_ring_field.cpp test_ring_pages.cpp ring_run.cpp ring_run.h
               ${CMAKE_SOURCE_DIR}/app/options.cpp)
# Fenster- und Prozesstests von test_window.cpp, test_app.cpp und test_setup.cpp brauchen Win32 (Fensternachrichten, Dialoge,
# CreateProcess). Elsewhere the built programs are tried by test_launcher_program.cpp.
if(WIN32)
  target_sources(evermore_test PRIVATE test_window.cpp test_window_shown.cpp test_window_device.cpp test_app.cpp test_setup.cpp)
  # Its list of files (anvil_setup.h, generated) and the places it installs to.
  target_include_directories(evermore_test PRIVATE $<TARGET_PROPERTY:re_evermore_setup,INCLUDE_DIRECTORIES>)
  target_link_libraries(evermore_test PRIVATE anvil::setup)
  add_dependencies(evermore_test re_evermore_setup)
  # Its seams for tests: a lost Direct3D 9 device, the display mode of the exclusive full screen.
  target_include_directories(evermore_test PRIVATE ${anvil_SOURCE_DIR}/win32)
else()
  target_sources(evermore_test PRIVATE test_window_sdl.cpp test_launcher_program.cpp)
  # It starts both, looked for beside the test: CMAKE_RUNTIME_OUTPUT_DIRECTORY (tools/build-mac.sh).
  add_dependencies(evermore_test re_evermore_launcher evermore)
endif()
target_link_libraries(evermore_test PRIVATE evermore_launcher_model)
target_include_directories(evermore_test PRIVATE ${CMAKE_SOURCE_DIR}/app)
target_link_libraries(evermore_test PRIVATE evermore_testsupport anvil::core anvil::audio)  # re/leak_check.h, re/wave.h
if(MSVC)
  set_target_properties(evermore_test PROPERTIES LINK_FLAGS "/SUBSYSTEM:CONSOLE,5.01 /LARGEADDRESSAWARE")
endif()

# Referenz-SPC700 aus LakeSnes (MIT, third_party/lakesnes) nur für den Ton-Test (tests/audio_oracle.cpp): führt den
# echten Soundtreiber aus Mesen2-Abzügen aus. Nie in evermore.exe gelinkt.
enable_language(C)
add_library(lakesnes_spc STATIC ${CMAKE_SOURCE_DIR}/third_party/lakesnes/spc.c ${CMAKE_SOURCE_DIR}/third_party/lakesnes/spc.h)
target_include_directories(lakesnes_spc PUBLIC ${CMAKE_SOURCE_DIR}/third_party/lakesnes)
# Fremdcode unverändert lassen: nur die Warnung zu impliziten int->uint8_t-Umwandlungen ausblenden, /W4 /WX bleibt.
if(MSVC)
  target_compile_options(lakesnes_spc PRIVATE /wd4244)
else()
  target_compile_options(lakesnes_spc PRIVATE -w)
endif()
target_link_libraries(evermore_test PRIVATE lakesnes_spc)
re_reserve_windows_names(evermore_test)
