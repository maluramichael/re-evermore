# Engine-Bibliothek. Abhängigkeiten nur von oben nach unten: autopilot -> game -> platform, debug -> scene -> sprite, save -> gfx, text, audio -> world, combat -> codec, rom -> core.
# core und rom brauchen keine Fensterfunktionen und laufen ohne Fenster im Test.
# menu (Ringmenü, reiner Zustand) liegt über text und braucht nur text und core.
add_library(evermore_engine STATIC
  audio/apu.cpp audio/apu.h
  audio/driver.cpp audio/driver_voice.cpp audio/driver_seq.cpp audio/driver_slide.cpp audio/driver.h audio/driver_ram.h
  audio/song_data.cpp audio/song_data.h
  audio/sound.cpp audio/sound.h audio/title_sound.cpp audio/title_sound.h audio/wav.cpp audio/wav.h
  audio/sample_buffer.cpp audio/sample_buffer.h
  core/background.h core/bytes.h core/color.h core/item_tables.h core/win_handle.h
  combat/data.cpp combat/data.h combat/rules.cpp combat/rules.h combat/party_values.cpp combat/party_values.h
  core/log_line.h
  core/utf8.cpp core/utf8.h
  core/sha1.cpp core/sha1.h
  codec/codecs.cpp codec/codecs.h
  scene/boot.cpp scene/boot.h
  scene/field.cpp scene/field.h scene/field_snes.cpp scene/field_snes.h scene/wide_view.cpp scene/wide_view.h scene/hud.cpp scene/hud.h
  scene/player.cpp scene/player_combat.cpp scene/player_view.cpp scene/player.h scene/player_snes.cpp scene/player_snes.h
  scene/ppu_writer.cpp scene/ppu_writer.h
  sprite/sprite_rom.cpp sprite/sprite_rom.h sprite/sprite_snes.cpp sprite/sprite_snes.h
  sprite/obj_palette_snes.cpp sprite/obj_palette_snes.h sprite/actor.cpp sprite/actor.h sprite/actor_fields.h sprite/actor_snes.cpp sprite/actor_snes.h
  sprite/anim.cpp sprite/anim.h sprite/actor_word.h
  scene/name_entry.cpp scene/name_entry.h
  scene/name_entry_snes.cpp scene/name_entry_snes.h
  scene/snes_frame.cpp scene/snes_frame.h
  scene/pad.cpp scene/pad.h
  scene/load_menu.cpp scene/load_menu.h
  scene/title_script.cpp scene/title_script.h scene/title_script_actors.cpp scene/title_script_actors.h
  scene/effects.cpp scene/effects.h scene/fight.cpp scene/fight.h scene/numbers.cpp scene/numbers.h
  scene/built_message.cpp scene/built_message.h
  scene/game_over.h scene/game_over_snes.cpp scene/game_over_snes.h scene/script_map_death.cpp
  scene/charge_glow.cpp scene/charge_glow.h
  scene/intro.cpp scene/intro.h scene/text_screen.h scene/text_screen_snes.cpp scene/text_screen_snes.h
  scene/script_map.cpp scene/script_map_load.cpp scene/script_map_host.cpp scene/script_map.h
  scene/map_snes.cpp scene/map_snes.h scene/map_handover.h
  scene/field_ring.cpp scene/field_ring.h scene/ring_snes.cpp scene/ring_snes.h scene/script_map_ring.cpp scene/script_map_flight.cpp scene/script_map_naming.cpp scene/script_map_text.cpp scene/script_map_purse.cpp
  scene/flight.cpp scene/flight_data.cpp scene/flight.h scene/flight_snes.cpp scene/flight_snes.h
  scene/field_target.cpp scene/field_target.h scene/field_page.cpp scene/field_page.h
  scene/page.cpp scene/page.h scene/page_snes.cpp scene/page_snes.h scene/page_status.cpp
  scene/page_weapon_skill.cpp scene/page_window_prefs.cpp scene/page_control_prefs.cpp scene/page_action.cpp scene/page_save.cpp scene/page_alchemy.cpp
  script/vm.cpp script/expr.cpp script/vm.h script/memory.h
  script/main_loop.cpp script/main_loop.h
  script/host.h script/ops.cpp script/ops.h script/text_box.cpp script/text_box.h
  scene/actors.cpp scene/actors_reset.cpp scene/actors.h scene/party.cpp scene/party.h
  scene/steering.cpp scene/steering.h scene/actors_walk.cpp scene/actors_hold.cpp scene/actors_random.cpp
  scene/trail.cpp scene/trail_search.cpp scene/partner.cpp scene/monster.cpp scene/figure_ram.h
  scene/load_menu_snes.cpp scene/load_menu_snes.h
  scene/load_confirm.cpp scene/load_confirm.h
  scene/load_confirm_snes.cpp scene/load_confirm_snes.h
  save/sram.cpp save/sram.h
  gfx/image.cpp gfx/image.h
  gfx/ppu.h
  gfx/ppu_render.cpp gfx/ppu_render.h gfx/ppu_render_internal.h
  gfx/ppu_render_bg.cpp gfx/ppu_render_obj.cpp gfx/ppu_render_math.cpp
  gfx/room_ppu.cpp gfx/room_ppu.h
  rom/rom_check.cpp rom/rom_check.h
  text/dialogue.cpp text/dialogue.h
  text/language.cpp text/language.h
  text/font.cpp text/font.h
  text/window.cpp text/window.h
  text/window_snes.cpp text/window_snes.h text/rom_read.h
  world/room.cpp world/room.h
  world/movement.cpp world/movement.h
  world/path.cpp world/path.h
  menu/ring_rom.cpp menu/ring_rom.h menu/ring_lists.cpp menu/ring_lists.h menu/ring_title.cpp menu/ring_title.h
  menu/ring_geometry.cpp menu/ring_geometry.h menu/ring.cpp menu/ring_input.cpp menu/ring.h text/number.h
  platform/audio_out.h platform/display.cpp platform/display.h platform/os.h platform/settings_file.h
  platform/presenter.h
  platform/window.h platform/window_common.cpp
  platform/win32_util.h platform/util.cpp
  debug/debug_text.cpp debug/debug_text.h
  debug/debug_keys.cpp debug/debug_keys.h
  debug/overlay.cpp debug/overlay.h
  debug/slot_menu.cpp debug/slot_menu.h
debug/menu_entries.cpp debug/menu_entries.h
game/menu_ui.cpp game/menu_ui.h ui/text_painter.h ui/internal_menu.cpp ui/internal_menu.h
  game/scene.h
  game/game_data.cpp game/game_data.h
  game/menu_stages.cpp game/menu_stages.h
  game/field_stage.cpp game/field_stage.h
  game/intro_stage.cpp game/intro_stage.h game/scene_carry.cpp game/scene_carry.h
  game/flow.cpp game/flow.h
  game/input.cpp game/input.h
  game/clock.cpp game/clock.h
  game/devstate.cpp game/devstate.h
  game/replay.cpp game/replay.h
  game/teleport.cpp game/teleport.h game/dev_slots.cpp game/dev_slots.h
  game/checkpoint.cpp game/checkpoint.h
  game/startup.cpp game/startup.h
  game/headless.cpp game/headless.h
  game/game_audio.cpp game/game_audio.h game/sound_sink.h
  game/game.cpp game/game.h
  game/session.cpp game/session.h
  autopilot/autopilot.cpp autopilot/autopilot.h autopilot/pilot.cpp autopilot/pilot.h
  autopilot/map_picture.cpp autopilot/map_picture.h autopilot/pathfind.cpp autopilot/pathfind.h autopilot/route.cpp autopilot/route.h autopilot/report.cpp autopilot/report.h
  autopilot/showcase.cpp autopilot/showcase.h autopilot/record.cpp autopilot/record.h
  gfx/ppu_dump.cpp gfx/ppu_dump.h  # Orakel-Abzüge: Tests und -start (game/checkpoint, nur Entwicklung)
  ${CMAKE_SOURCE_DIR}/third_party/snes_dsp/snes_dsp.cpp ${CMAKE_SOURCE_DIR}/third_party/snes_dsp/snes_dsp.h
)
target_include_directories(evermore_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/third_party/snes_dsp)
target_link_libraries(evermore_engine PUBLIC anvil::core)  # re/menu.h
if(WIN32)
  target_sources(evermore_engine PRIVATE
    platform/audio_out.cpp platform/win32_util.cpp platform/window.cpp
    platform/presenter_d3d9.cpp platform/presenter_d3d9.h platform/presenter_gdi.cpp platform/presenter_gdi.h
    ui/text_painter.cpp)
else()
  # macOS and Linux: anvil::sdl (Fenster, Ton, Tasten) statt Win32, DirectSound und Direct3D 9.
  target_sources(evermore_engine PRIVATE platform/audio_out_sdl.cpp platform/util_posix.cpp
    platform/window_sdl.cpp)
  target_link_libraries(evermore_engine PUBLIC anvil::sdl)
  if(APPLE)
    target_sources(evermore_engine PRIVATE ui/text_painter_coretext.cpp)
    target_link_libraries(evermore_engine PUBLIC "-framework CoreText" "-framework CoreGraphics" "-framework CoreFoundation")
  else()
    # Linux: the font of the system through fontconfig and FreeType.
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(EVERMORE_FONT REQUIRED IMPORTED_TARGET freetype2 fontconfig)
    target_sources(evermore_engine PRIVATE ui/text_painter_freetype.cpp)
    target_link_libraries(evermore_engine PRIVATE PkgConfig::EVERMORE_FONT)
  endif()
endif()
target_compile_definitions(evermore_engine PUBLIC EVERMORE_VERSION="${EVERMORE_VERSION}")
if(WIN32)
  target_link_libraries(evermore_engine PUBLIC user32 gdi32 ole32 dsound shell32 comdlg32)
endif()

# Nur für Tests: PNG über WIC, das alte Software-Zeichnen der Karten (Vergleich mit dem PPU-Weg)
# und die Wahl des Monitormodus, die die Engine noch nicht nutzt. Nur evermore_test linkt das, nie die Exe der Engine.
add_library(evermore_testsupport STATIC
  gfx/png.h
  gfx/room_draw.cpp gfx/room_draw.h
  platform/screen_mode.cpp platform/screen_mode.h
)
target_link_libraries(evermore_testsupport PUBLIC evermore_engine)
if(WIN32)
  target_sources(evermore_testsupport PRIVATE gfx/png.cpp)
  target_link_libraries(evermore_testsupport PUBLIC windowscodecs)
elseif(APPLE)
  # macOS: ImageIO statt WIC.
  target_sources(evermore_testsupport PRIVATE gfx/png_imageio.cpp)
  target_link_libraries(evermore_testsupport PUBLIC "-framework ImageIO" "-framework CoreFoundation" "-framework CoreGraphics")
else()
  # Linux: libpng.
  find_package(PNG REQUIRED)
  target_sources(evermore_testsupport PRIVATE gfx/png_libpng.cpp)
  target_link_libraries(evermore_testsupport PRIVATE PNG::PNG)
endif()
