# LighthouseSync: its dashboard, and the folder SteamVR loads. Its part of the driver is lhs/driver, which hosts/steamvr
# builds in with LHSYNC_LOCAL_DIR (the "lighthousesync" preset sets it).
if(NOT WIN32 OR NOT LHSYNC_BUILD_STEAMVR_HOST)
  return()
endif()

# The driver starts the dashboard in place of LHSync's app
target_compile_definitions(lhsync_steamvr_host PRIVATE
  LHSYNC_APP_FILE="QuestLHSync.exe" LHSYNC_APP_MUTEX="QuestLHSyncOverlay")

set(_imgui "${CMAKE_SOURCE_DIR}/third_party/imgui")
add_library(lighthousesync_imgui STATIC
  "${_imgui}/imgui.cpp" "${_imgui}/imgui_draw.cpp" "${_imgui}/imgui_tables.cpp" "${_imgui}/imgui_widgets.cpp")
target_include_directories(lighthousesync_imgui PUBLIC "${_imgui}")
target_compile_definitions(lighthousesync_imgui PUBLIC IMGUI_DISABLE_DEMO_WINDOWS IMGUI_DISABLE_DEBUG_TOOLS)
target_compile_options(lighthousesync_imgui PRIVATE /W0)

file(GLOB _dashboard CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/dashboard/*.cpp")
add_executable(lighthousesync_dashboard WIN32 ${_dashboard} "${CMAKE_CURRENT_SOURCE_DIR}/dashboard/dashboard.rc")
# C++20 for C++/WinRT (ble_win.cpp): under C++17 it uses the experimental coroutines, which VS 2026 rejects
set_target_properties(lighthousesync_dashboard PROPERTIES OUTPUT_NAME "QuestLHSync" CXX_STANDARD 20)
target_compile_definitions(lighthousesync_dashboard PRIVATE UNICODE _UNICODE)
target_compile_options(lighthousesync_dashboard PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/permissive- /W3>)
# Without the root, which every target gets: on Windows the VERSION file there is found for C++20's <version>
set_target_properties(lighthousesync_dashboard PROPERTIES INCLUDE_DIRECTORIES
  "${CMAKE_CURRENT_SOURCE_DIR}/common;${CMAKE_SOURCE_DIR}/third_party/openvr/headers")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/common/lhs_build.h")
  set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/dashboard/dashboard.rc" PROPERTIES COMPILE_DEFINITIONS LHS_STAMPED)
endif()
target_link_libraries(lighthousesync_dashboard PRIVATE lighthousesync_imgui
  "${CMAKE_SOURCE_DIR}/third_party/openvr/lib/win64/openvr_api.lib"
  gdi32 user32 shell32 dwmapi winhttp bcrypt windowsapp ws2_32)

# out/questlhsync: what SteamVR loads. The names are QuestLHSync's, so that versions from before LHSync update in place
# and SteamVR never has two of them
set(_out "${CMAKE_SOURCE_DIR}/out/questlhsync")
add_custom_target(lighthousesync ALL
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${_out}/bin/win64"
  COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/driver/questlhsync" "${_out}"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:driver_lhsync>" "${_out}/bin/win64/driver_questlhsync.dll"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:lighthousesync_dashboard>" "${_out}/bin/win64/QuestLHSync.exe"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/openvr/bin/win64/openvr_api.dll" "${_out}/bin/win64/openvr_api.dll"
  VERBATIM)
add_dependencies(lighthousesync driver_lhsync lighthousesync_dashboard)

# lhs_tests: LighthouseSync's tests (lhs/tests/run.py runs them)
if(LHSYNC_BUILD_TESTS AND LHSYNC_BUILD_TOOLS)
  file(GLOB _tests CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/tests/support/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/support/*.c")
  add_executable(lhs_tests ${_tests}
    "${CMAKE_CURRENT_SOURCE_DIR}/driver/src/lhs_extension.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/dashboard/openhouse_link_win.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/dashboard/usb_dongles_win.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/dashboard/gpu_win.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/dashboard/room3d.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/dashboard/shapes.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/dashboard/steamvr_models.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/dashboard/swr.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/dashboard/theme.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/dashboard/ui.cpp")
  target_include_directories(lhs_tests PRIVATE "${CMAKE_SOURCE_DIR}/third_party/openvr/headers" "${CMAKE_SOURCE_DIR}/headsets/common")
  target_compile_options(lhs_tests PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W3> $<$<COMPILE_LANGUAGE:C>:/W0>
    "/FI${CMAKE_CURRENT_SOURCE_DIR}/tests/support/isolate.h")
  target_link_libraries(lhs_tests PRIVATE lhsync_steamvr_host lhsync_service lhsync_fake_headset_lib lighthousesync_imgui winmm setupapi cfgmgr32)
  add_dependencies(lhs_tests lhsync_replay)
endif()
