cmake_minimum_required(VERSION 3.20)
include("${CMAKE_CURRENT_SOURCE_DIR}/../client_version.cmake")
project(svxreflector_client_linux VERSION ${SVX_CLIENT_VERSION_MARKETING} LANGUAGES C CXX)

# No Linux target distribution, libc baseline or CPU baseline has been approved.
# This port is source-only until those are defined and a Linux build is verified.
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  message(FATAL_ERROR
    "svxreflector_client_linux must be configured with a Linux toolchain and target")
endif()

include(CTest)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Emit compile_commands.json so the editor's clangd uses the real include
# paths and C++17 mode instead of its default fallback flags.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(SVX_WORKSPACE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(SVX_MACOS_CLIENT_DIR "${SVX_WORKSPACE_ROOT}/svxreflector_client_macos")
set(SVX_CORE_DIR "${SVX_WORKSPACE_ROOT}/svxreflector_client_core")
set(SVX_UI_DIR "${SVX_WORKSPACE_ROOT}/svxreflector_client_ui")

add_subdirectory("${SVX_CORE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/shared-core")
add_subdirectory("${SVX_CORE_DIR}/history_tempo" "${CMAKE_CURRENT_BINARY_DIR}/history-tempo")
add_subdirectory("${SVX_UI_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/shared-ui")

find_package(OpenSSL 3.0 REQUIRED COMPONENTS SSL Crypto)
find_package(SQLite3 REQUIRED)
find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
# Versions are intentionally not promised here: no Linux distribution or ABI
# baseline has been selected for this port yet. SDL2 2.0.18 matches the macOS
# reference minimum; GTK 3.22 is required for gtk_menu_popup_at_rect.
pkg_check_modules(OPUS REQUIRED IMPORTED_TARGET opus)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET "sdl2>=2.0.18")
pkg_check_modules(GTK3 REQUIRED IMPORTED_TARGET "gtk+-3.0>=3.22")

add_library(svxreflector_audio_core STATIC
  "${SVX_CORE_DIR}/src/audio_rx.cpp"
  "${SVX_CORE_DIR}/src/audio_tx.cpp"
)
target_include_directories(svxreflector_audio_core PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  "${SVX_MACOS_CLIENT_DIR}/src"
  "${SVX_CORE_DIR}/src"
)
target_link_libraries(svxreflector_audio_core PUBLIC PkgConfig::OPUS)
target_compile_options(svxreflector_audio_core PRIVATE -Wall -Wextra -Wpedantic)

add_library(svxreflector_voice_history STATIC
  "${SVX_MACOS_CLIENT_DIR}/src/voice_history.cpp"
  "${SVX_MACOS_CLIENT_DIR}/src/voice_history_reader.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/voice_history_player_linux.cpp"
)
target_include_directories(svxreflector_voice_history PUBLIC
  "${SVX_MACOS_CLIENT_DIR}/src"
  "${SVX_CORE_DIR}/src"
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_link_libraries(svxreflector_voice_history PRIVATE
  SQLite::SQLite3
  PkgConfig::OPUS
  PkgConfig::SDL2
  svxreflector_history_tempo
)
target_compile_options(svxreflector_voice_history PRIVATE -Wall -Wextra -Wpedantic)

add_executable(svxreflector-client-linux
  "${SVX_MACOS_CLIENT_DIR}/src/main.cpp"
  "${SVX_MACOS_CLIENT_DIR}/src/simple_gui.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/audio_backend_linux.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/native_language_menu_linux.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/ptt_tone_linux.cpp"
)
target_include_directories(svxreflector-client-linux PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  "${SVX_MACOS_CLIENT_DIR}/src"
  "${SVX_CORE_DIR}/src"
)
target_compile_definitions(svxreflector-client-linux PRIVATE
  SDL_MAIN_HANDLED
  SVX_ENABLE_VOICE_HISTORY=1
  SVX_CLIENT_VERSION="${SVX_CLIENT_VERSION}"
  SVX_CLIENT_BUILD_NUMBER="${SVX_CLIENT_BUILD_NUMBER}"
)
target_link_libraries(svxreflector-client-linux PRIVATE
  OpenSSL::SSL
  OpenSSL::Crypto
  PkgConfig::OPUS
  PkgConfig::SDL2
  PkgConfig::GTK3
  SQLite::SQLite3
  Threads::Threads
  ${CMAKE_DL_LIBS}
  svxreflector_protocol_core
  svxreflector_audio_core
  svxreflector_client_ui
  svxreflector_voice_history
  svxreflector_history_tempo
)
target_compile_options(svxreflector-client-linux PRIVATE -Wall -Wextra -Wpedantic)

if(BUILD_TESTING)
  add_executable(linux_port_policy_test tests/linux_port_policy_test.cpp)
  target_include_directories(linux_port_policy_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  target_compile_options(linux_port_policy_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME linux_port_policy_test COMMAND linux_port_policy_test)

  add_executable(protocol_core_test "${SVX_CORE_DIR}/tests/protocol_core_test.cpp")
  target_link_libraries(protocol_core_test PRIVATE svxreflector_protocol_core)
  target_compile_options(protocol_core_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME protocol_core_test COMMAND protocol_core_test)

  add_executable(audio_tx_codec_test "${SVX_MACOS_CLIENT_DIR}/tests/audio_tx_codec_test.cpp")
  target_link_libraries(audio_tx_codec_test PRIVATE svxreflector_audio_core)
  target_compile_options(audio_tx_codec_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME audio_tx_codec_test COMMAND audio_tx_codec_test)

  add_executable(audio_rx_engine_test "${SVX_MACOS_CLIENT_DIR}/tests/audio_rx_engine_test.cpp")
  target_link_libraries(audio_rx_engine_test PRIVATE svxreflector_audio_core)
  target_compile_options(audio_rx_engine_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME audio_rx_engine_test COMMAND audio_rx_engine_test)

  add_executable(tx_tone_control_test "${SVX_MACOS_CLIENT_DIR}/tests/tx_tone_control_test.cpp")
  target_link_libraries(tx_tone_control_test PRIVATE svxreflector_audio_core)
  target_compile_options(tx_tone_control_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME tx_tone_control_test COMMAND tx_tone_control_test)

  add_executable(desktop_output_policy_test
    "${SVX_MACOS_CLIENT_DIR}/tests/desktop_output_policy_test.cpp")
  target_include_directories(desktop_output_policy_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src")
  target_compile_options(desktop_output_policy_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME desktop_output_policy_test COMMAND desktop_output_policy_test)

  add_executable(auto_reconnect_test "${SVX_MACOS_CLIENT_DIR}/tests/auto_reconnect_test.cpp")
  target_include_directories(auto_reconnect_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src")
  target_compile_options(auto_reconnect_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME auto_reconnect_test COMMAND auto_reconnect_test)

  add_executable(connection_intent_test
    "${SVX_MACOS_CLIENT_DIR}/tests/connection_intent_test.cpp")
  target_include_directories(connection_intent_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src")
  target_compile_options(connection_intent_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME connection_intent_test COMMAND connection_intent_test)

  add_executable(connection_error_test
    "${SVX_MACOS_CLIENT_DIR}/tests/connection_error_test.cpp")
  target_include_directories(connection_error_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src")
  target_link_libraries(connection_error_test PRIVATE svxreflector_client_ui)
  target_compile_options(connection_error_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME connection_error_test COMMAND connection_error_test)

  add_executable(tx_safety_timer_test "${SVX_MACOS_CLIENT_DIR}/tests/tx_safety_timer_test.cpp")
  target_include_directories(tx_safety_timer_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src")
  target_compile_options(tx_safety_timer_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME tx_safety_timer_test COMMAND tx_safety_timer_test)

  add_executable(tx_timer_warning_test
    "${SVX_MACOS_CLIENT_DIR}/tests/tx_timer_warning_test.cpp")
  target_include_directories(tx_timer_warning_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src")
  target_compile_options(tx_timer_warning_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME tx_timer_warning_test COMMAND tx_timer_warning_test)

  add_executable(voice_history_test
    "${SVX_MACOS_CLIENT_DIR}/tests/voice_history_test.cpp"
    "${SVX_MACOS_CLIENT_DIR}/tests/voice_history_player_stub.cpp"
    "${SVX_MACOS_CLIENT_DIR}/src/voice_history.cpp"
  )
  target_include_directories(voice_history_test PRIVATE
    "${SVX_MACOS_CLIENT_DIR}/src"
    "${SVX_CORE_DIR}/src"
  )
  target_link_libraries(voice_history_test PRIVATE SQLite::SQLite3 PkgConfig::OPUS)
  target_compile_options(voice_history_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME voice_history_test COMMAND voice_history_test)

  add_executable(voice_history_reader_test
    "${SVX_MACOS_CLIENT_DIR}/tests/voice_history_reader_test.cpp"
    "${SVX_MACOS_CLIENT_DIR}/src/voice_history_reader.cpp"
  )
  target_include_directories(voice_history_reader_test PRIVATE
    "${SVX_MACOS_CLIENT_DIR}/src"
    "${SVX_CORE_DIR}/src"
  )
  target_link_libraries(voice_history_reader_test PRIVATE PkgConfig::OPUS)
  target_compile_options(voice_history_reader_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME voice_history_reader_test COMMAND voice_history_reader_test)

  # Platform-independent header tests shared with the macOS reference. These do
  # not need SDL2, SQLite3 or GTK3, so they can run before the GUI and audio
  # backends are buildable on a target machine.
  add_executable(gui_render_scheduler_test
    "${SVX_MACOS_CLIENT_DIR}/tests/gui_render_scheduler_test.cpp")
  target_include_directories(gui_render_scheduler_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src")
  target_compile_options(gui_render_scheduler_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME gui_render_scheduler_test COMMAND gui_render_scheduler_test)

  add_executable(talker_turn_timer_test
    "${SVX_MACOS_CLIENT_DIR}/tests/talker_turn_timer_test.cpp")
  target_include_directories(talker_turn_timer_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src")
  target_compile_options(talker_turn_timer_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME talker_turn_timer_test COMMAND talker_turn_timer_test)

  add_executable(voice_history_progress_test
    "${SVX_MACOS_CLIENT_DIR}/tests/voice_history_progress_test.cpp")
  target_include_directories(voice_history_progress_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src")
  target_compile_options(voice_history_progress_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME voice_history_progress_test COMMAND voice_history_progress_test)

  add_executable(filesystem_compat_test
    "${SVX_MACOS_CLIENT_DIR}/tests/filesystem_compat_test.cpp")
  target_include_directories(filesystem_compat_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src")
  target_compile_options(filesystem_compat_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME filesystem_compat_test COMMAND filesystem_compat_test)

  add_executable(simple_gui_meter_test
    "${SVX_MACOS_CLIENT_DIR}/tests/simple_gui_meter_test.cpp")
  target_include_directories(simple_gui_meter_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src")
  target_compile_options(simple_gui_meter_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME simple_gui_meter_test COMMAND simple_gui_meter_test)

  add_executable(legacy_udp_packet_test
    "${SVX_MACOS_CLIENT_DIR}/tests/legacy_udp_packet_test.cpp")
  target_include_directories(legacy_udp_packet_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src")
  target_compile_options(legacy_udp_packet_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME legacy_udp_packet_test COMMAND legacy_udp_packet_test)

  add_executable(pcm_scaler_test
    "${SVX_MACOS_CLIENT_DIR}/tests/pcm_scaler_test.cpp")
  target_include_directories(pcm_scaler_test PRIVATE
    "${SVX_MACOS_CLIENT_DIR}/src"
    "${SVX_CORE_DIR}/src"
  )
  target_compile_options(pcm_scaler_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME pcm_scaler_test COMMAND pcm_scaler_test)

  add_executable(window_geometry_test
    "${SVX_MACOS_CLIENT_DIR}/tests/window_geometry_test.cpp")
  target_include_directories(window_geometry_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src")
  target_compile_options(window_geometry_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME window_geometry_test COMMAND window_geometry_test)

  add_executable(desktop_settings_test
    "${SVX_MACOS_CLIENT_DIR}/tests/desktop_settings_test.cpp")
  target_include_directories(desktop_settings_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src")
  target_compile_options(desktop_settings_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME desktop_settings_test COMMAND desktop_settings_test)

  add_executable(ptt_tone_test
    "${SVX_MACOS_CLIENT_DIR}/tests/ptt_tone_test.cpp")
  target_include_directories(ptt_tone_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src")
  target_compile_options(ptt_tone_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME ptt_tone_test COMMAND ptt_tone_test)

  add_executable(history_scrollbar_test
    "${SVX_MACOS_CLIENT_DIR}/tests/history_scrollbar_test.cpp")
  target_include_directories(history_scrollbar_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src")
  target_compile_options(history_scrollbar_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME history_scrollbar_test COMMAND history_scrollbar_test)
endif()
