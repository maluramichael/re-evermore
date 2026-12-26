# What the launcher adds to the one of anvil, as a library so that the tests have it.
add_library(evermore_launcher_model STATIC evermore_launcher.cpp evermore_launcher.h)
target_include_directories(evermore_launcher_model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(evermore_launcher_model PUBLIC anvil::launcher_ui evermore_engine)
anvil_embed(evermore_launcher_model evermore_title art/title.png)
anvil_embed(evermore_launcher_model evermore_lettering art/lettering.png)
anvil_embed(evermore_launcher_model evermore_spine art/spine.png)
anvil_embed(evermore_launcher_model evermore_icon ${PROJECT_SOURCE_DIR}/docs/images/icon.png)

# re-evermore-launcher.exe: the start window (handbook chapter 11).
add_executable(re_evermore_launcher WIN32 main.cpp launcher.rc launcher.manifest)
set_target_properties(re_evermore_launcher PROPERTIES OUTPUT_NAME re-evermore-launcher)
if(WIN32)
  set_target_properties(re_evermore_launcher PROPERTIES LINK_FLAGS "/SUBSYSTEM:WINDOWS,5.01 /MANIFEST:NO")
endif()
# Already named in the .rc: Ninja (tools/check.ps1) would embed the manifest twice (CVT1100).
set_source_files_properties(launcher.manifest PROPERTIES HEADER_FILE_ONLY ON)
target_link_libraries(re_evermore_launcher PRIVATE evermore_launcher_model)
