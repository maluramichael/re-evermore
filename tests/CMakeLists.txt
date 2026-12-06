# evermore_test.exe <rom-ordner> [filter]: alle Testfälle. Fälle mit ROM-Daten (EVERMORE_TEST_DATA) laufen nur,
# wenn im Ordner "Secret of Evermore (Europe).sfc" liegt, sonst gelten sie als übersprungen (HANDBUCH.md Abschnitt 13).
add_executable(evermore_test main.cpp check.h test_core.cpp test_rom.cpp test_window.cpp test_app.cpp test_room.cpp
               test_gfx.cpp test_gfx_dump.cpp
               test_title.cpp test_text.cpp
               ${CMAKE_SOURCE_DIR}/app/options.cpp)
target_include_directories(evermore_test PRIVATE ${CMAKE_SOURCE_DIR}/app)
target_link_libraries(evermore_test PRIVATE evermore_engine)
