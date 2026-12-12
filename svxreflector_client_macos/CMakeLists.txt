cmake_minimum_required(VERSION 3.20)
include("${CMAKE_CURRENT_SOURCE_DIR}/../client_version.cmake")
project(svxreflector_client_macos VERSION ${SVX_CLIENT_VERSION_MARKETING} LANGUAGES CXX)

include(CTest)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(SVXREFLECTOR_CLIENT_CORE_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/../svxreflector_client_core")
add_subdirectory("${SVXREFLECTOR_CLIENT_CORE_DIR}" shared-core)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../svxreflector_client_ui" shared-ui)

find_package(PkgConfig REQUIRED)
find_package(SQLite3 REQUIRED)
pkg_check_modules(OPUS REQUIRED IMPORTED_TARGET opus)

add_library(svxreflector_audio_core
  "${SVXREFLECTOR_CLIENT_CORE_DIR}/src/audio_rx.cpp"
  "${SVXREFLECTOR_CLIENT_CORE_DIR}/src/audio_tx.cpp"
)
target_include_directories(svxreflector_audio_core PUBLIC
  src
  "${SVXREFLECTOR_CLIENT_CORE_DIR}/src"
)
target_link_libraries(svxreflector_audio_core PUBLIC PkgConfig::OPUS)
target_compile_options(svxreflector_audio_core PRIVATE -Wall -Wextra -Wpedantic)

if(APPLE)
  enable_language(OBJCXX)
  set(CMAKE_OBJCXX_STANDARD 17)
  set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
  find_package(OpenSSL 3.0 REQUIRED COMPONENTS SSL Crypto)
  pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET "sdl2>=2.0.18")
  find_library(AUDIOTOOLBOX_FRAMEWORK AudioToolbox REQUIRED)
  find_library(COCOA_FRAMEWORK Cocoa REQUIRED)
  find_library(APPLICATIONSERVICES_FRAMEWORK ApplicationServices REQUIRED)
  set_source_files_properties(src/native_language_menu.mm PROPERTIES
    COMPILE_OPTIONS "-fobjc-arc"
  )
  set_source_files_properties(src/macos_app_icon.mm PROPERTIES
    COMPILE_OPTIONS "-fobjc-arc"
  )

  add_library(svxreflector_voice_history
    src/voice_history.cpp
    src/voice_history_reader.cpp
    src/voice_history_player_macos.cpp
  )
  target_include_directories(svxreflector_voice_history PUBLIC src)
  target_link_libraries(svxreflector_voice_history PRIVATE SQLite::SQLite3 PkgConfig::OPUS ${AUDIOTOOLBOX_FRAMEWORK})
  target_compile_options(svxreflector_voice_history PRIVATE -Wall -Wextra -Wpedantic)

  add_library(svxreflector_audio_backend_macos src/audio_backend_macos.cpp)
  target_include_directories(svxreflector_audio_backend_macos PUBLIC src)
  target_link_libraries(svxreflector_audio_backend_macos
    PUBLIC svxreflector_audio_core
    PRIVATE ${AUDIOTOOLBOX_FRAMEWORK}
  )
  target_compile_options(svxreflector_audio_backend_macos
    PRIVATE -Wall -Wextra -Wpedantic
  )

  set(SVX_MACOS_APP_ICON
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/appicon/AppIcon.icns")
  set_source_files_properties("${SVX_MACOS_APP_ICON}" PROPERTIES
    MACOSX_PACKAGE_LOCATION "Resources"
  )

  add_executable(svxreflector-client MACOSX_BUNDLE
    src/main.cpp
    src/simple_gui.cpp
    src/native_language_menu.mm
    src/ptt_tone_macos.mm
    src/macos_app_icon.mm
    "${SVX_MACOS_APP_ICON}"
  )
  configure_file("${CMAKE_CURRENT_SOURCE_DIR}/Info.plist"
    "${CMAKE_CURRENT_BINARY_DIR}/Info.plist" @ONLY)
  set_target_properties(svxreflector-client PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
    MACOSX_BUNDLE_ICON_FILE "AppIcon.icns"
  )
  target_compile_definitions(svxreflector-client PRIVATE
    SVX_CLIENT_VERSION=\"${SVX_CLIENT_VERSION}\"
    SVX_CLIENT_BUILD_NUMBER=\"${SVX_CLIENT_BUILD_NUMBER}\")
  target_link_libraries(svxreflector-client PRIVATE
    OpenSSL::SSL
    OpenSSL::Crypto
    PkgConfig::SDL2
    svxreflector_audio_backend_macos
    svxreflector_protocol_core
    svxreflector_client_ui
    ${COCOA_FRAMEWORK}
  )
  target_compile_definitions(svxreflector-client PRIVATE SVX_ENABLE_VOICE_HISTORY=1)
  target_link_libraries(svxreflector-client PRIVATE svxreflector_voice_history)
  target_compile_options(svxreflector-client PRIVATE
    -Wall -Wextra -Wpedantic
  )
  if(CMAKE_OSX_DEPLOYMENT_TARGET AND
     CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS "10.15")
    find_program(SVX_NM_EXECUTABLE NAMES nm REQUIRED)
    set(SVX_FILESYSTEM_GUARD_SCRIPT
      "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_no_std_filesystem_symbols.cmake")
    add_custom_command(TARGET svxreflector-client POST_BUILD
      COMMAND "${CMAKE_COMMAND}"
        "-DCHECK_BINARY=$<TARGET_FILE:svxreflector-client>"
        "-DMACOSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}"
        "-DNM_EXECUTABLE=${SVX_NM_EXECUTABLE}"
        -P "${SVX_FILESYSTEM_GUARD_SCRIPT}"
      COMMENT "Checking app for unavailable std::filesystem symbols"
      VERBATIM)
  endif()
else()
  message(STATUS "Building portable audio and protocol cores only; the application backend is currently macOS-only")
endif()

if(BUILD_TESTING)
  add_executable(gui_render_scheduler_test tests/gui_render_scheduler_test.cpp)
  target_include_directories(gui_render_scheduler_test PRIVATE src)
  target_compile_options(gui_render_scheduler_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME gui_render_scheduler_test COMMAND gui_render_scheduler_test)

  add_executable(talker_turn_timer_test tests/talker_turn_timer_test.cpp)
  target_include_directories(talker_turn_timer_test PRIVATE src)
  target_compile_options(talker_turn_timer_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME talker_turn_timer_test COMMAND talker_turn_timer_test)

  add_executable(voice_history_test
    tests/voice_history_test.cpp
    tests/voice_history_player_stub.cpp
    src/voice_history.cpp
  )
  target_include_directories(voice_history_test PRIVATE src)
  target_link_libraries(voice_history_test PRIVATE SQLite::SQLite3 PkgConfig::OPUS)
  target_compile_options(voice_history_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME voice_history_test COMMAND voice_history_test)

  add_executable(voice_history_progress_test
    tests/voice_history_progress_test.cpp)
  target_include_directories(voice_history_progress_test PRIVATE src)
  target_compile_options(voice_history_progress_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME voice_history_progress_test COMMAND voice_history_progress_test)

  add_executable(filesystem_compat_test tests/filesystem_compat_test.cpp)
  target_include_directories(filesystem_compat_test PRIVATE src)
  target_compile_options(filesystem_compat_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME filesystem_compat_test COMMAND filesystem_compat_test)

  add_executable(voice_history_reader_test
    tests/voice_history_reader_test.cpp
    src/voice_history_reader.cpp
  )
  target_include_directories(voice_history_reader_test PRIVATE src)
  target_link_libraries(voice_history_reader_test PRIVATE PkgConfig::OPUS)
  target_compile_options(voice_history_reader_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME voice_history_reader_test COMMAND voice_history_reader_test)

  add_executable(protocol_core_test
    "${SVXREFLECTOR_CLIENT_CORE_DIR}/tests/protocol_core_test.cpp")
  target_link_libraries(protocol_core_test PRIVATE svxreflector_protocol_core)
  target_compile_options(protocol_core_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME protocol_core_test COMMAND protocol_core_test)

  add_executable(audio_tx_codec_test tests/audio_tx_codec_test.cpp)
  target_link_libraries(audio_tx_codec_test PRIVATE svxreflector_audio_core)
  target_compile_options(audio_tx_codec_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME audio_tx_codec_test COMMAND audio_tx_codec_test)

  add_executable(tx_tone_control_test tests/tx_tone_control_test.cpp)
  target_link_libraries(tx_tone_control_test PRIVATE svxreflector_audio_core)
  target_compile_options(tx_tone_control_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME tx_tone_control_test COMMAND tx_tone_control_test)

  add_executable(audio_rx_engine_test tests/audio_rx_engine_test.cpp)
  target_link_libraries(audio_rx_engine_test PRIVATE svxreflector_audio_core)
  target_compile_options(audio_rx_engine_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME audio_rx_engine_test COMMAND audio_rx_engine_test)

  add_executable(simple_gui_meter_test tests/simple_gui_meter_test.cpp)
  target_include_directories(simple_gui_meter_test PRIVATE src)
  target_compile_options(simple_gui_meter_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME simple_gui_meter_test COMMAND simple_gui_meter_test)

  add_executable(legacy_udp_packet_test tests/legacy_udp_packet_test.cpp)
  target_include_directories(legacy_udp_packet_test PRIVATE src)
  target_compile_options(legacy_udp_packet_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME legacy_udp_packet_test COMMAND legacy_udp_packet_test)

  add_executable(pcm_scaler_test tests/pcm_scaler_test.cpp)
  target_include_directories(pcm_scaler_test PRIVATE
    src
    "${SVXREFLECTOR_CLIENT_CORE_DIR}/src"
  )
  target_compile_options(pcm_scaler_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME pcm_scaler_test COMMAND pcm_scaler_test)

  add_executable(window_geometry_test tests/window_geometry_test.cpp)
  target_include_directories(window_geometry_test PRIVATE src)
  target_compile_options(window_geometry_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME window_geometry_test COMMAND window_geometry_test)

  add_executable(desktop_settings_test tests/desktop_settings_test.cpp)
  target_include_directories(desktop_settings_test PRIVATE src)
  target_compile_options(desktop_settings_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME desktop_settings_test COMMAND desktop_settings_test)

  add_executable(desktop_output_policy_test tests/desktop_output_policy_test.cpp)
  target_include_directories(desktop_output_policy_test PRIVATE src)
  target_compile_options(desktop_output_policy_test PRIVATE
    -Wall -Wextra -Wpedantic -UNDEBUG
  )
  add_test(NAME desktop_output_policy_test COMMAND desktop_output_policy_test)

  add_executable(ptt_tone_test tests/ptt_tone_test.cpp)
  target_include_directories(ptt_tone_test PRIVATE src)
  target_compile_options(ptt_tone_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME ptt_tone_test COMMAND ptt_tone_test)

  add_executable(tx_safety_timer_test tests/tx_safety_timer_test.cpp)
  target_include_directories(tx_safety_timer_test PRIVATE src)
  target_compile_options(tx_safety_timer_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME tx_safety_timer_test COMMAND tx_safety_timer_test)

  add_executable(tx_timer_warning_test tests/tx_timer_warning_test.cpp)
  target_include_directories(tx_timer_warning_test PRIVATE src)
  target_compile_options(tx_timer_warning_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME tx_timer_warning_test COMMAND tx_timer_warning_test)

  add_executable(auto_reconnect_test tests/auto_reconnect_test.cpp)
  target_include_directories(auto_reconnect_test PRIVATE src)
  target_compile_options(auto_reconnect_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME auto_reconnect_test COMMAND auto_reconnect_test)

  add_executable(history_scrollbar_test tests/history_scrollbar_test.cpp)
  target_include_directories(history_scrollbar_test PRIVATE src)
  target_compile_options(history_scrollbar_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME history_scrollbar_test COMMAND history_scrollbar_test)

  add_executable(connection_intent_test tests/connection_intent_test.cpp)
  target_include_directories(connection_intent_test PRIVATE src)
  target_compile_options(connection_intent_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME connection_intent_test COMMAND connection_intent_test)

  add_executable(connection_error_test tests/connection_error_test.cpp)
  target_include_directories(connection_error_test PRIVATE src)
  target_link_libraries(connection_error_test PRIVATE svxreflector_client_ui)
  target_compile_options(connection_error_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME connection_error_test COMMAND connection_error_test)

  if(APPLE)
    add_executable(simple_gui_history_scrollbar_test
      tests/simple_gui_history_scrollbar_test.cpp
      tests/native_language_menu_stub.cpp
      src/simple_gui.cpp
    )
    target_include_directories(simple_gui_history_scrollbar_test PRIVATE src)
    target_link_libraries(simple_gui_history_scrollbar_test PRIVATE
      PkgConfig::SDL2
      svxreflector_client_ui
    )
    target_compile_options(simple_gui_history_scrollbar_test PRIVATE
      -Wall -Wextra -Wpedantic -UNDEBUG
    )
    add_test(NAME simple_gui_history_scrollbar_test
      COMMAND simple_gui_history_scrollbar_test)
    set_tests_properties(simple_gui_history_scrollbar_test PROPERTIES
      ENVIRONMENT "SDL_VIDEODRIVER=dummy"
    )

    add_executable(simple_gui_renderer_recovery_test
      tests/simple_gui_renderer_recovery_test.cpp
      tests/native_language_menu_stub.cpp
      src/simple_gui.cpp
    )
    target_include_directories(simple_gui_renderer_recovery_test PRIVATE src)
    target_compile_definitions(simple_gui_renderer_recovery_test PRIVATE
      SVX_GUI_RECOVERY_TESTING
    )
    target_link_libraries(simple_gui_renderer_recovery_test PRIVATE
      PkgConfig::SDL2
      svxreflector_client_ui
    )
    target_compile_options(simple_gui_renderer_recovery_test PRIVATE
      -Wall -Wextra -Wpedantic -UNDEBUG
    )
    add_test(NAME simple_gui_renderer_recovery_test
      COMMAND simple_gui_renderer_recovery_test)
    set_tests_properties(simple_gui_renderer_recovery_test PROPERTIES
      ENVIRONMENT "SDL_VIDEODRIVER=dummy"
    )

    add_executable(simple_gui_audio_slider_test
      tests/simple_gui_audio_slider_test.cpp
      tests/native_language_menu_stub.cpp
      src/simple_gui.cpp
    )
    target_include_directories(simple_gui_audio_slider_test PRIVATE src)
    target_link_libraries(simple_gui_audio_slider_test PRIVATE
      PkgConfig::SDL2
      svxreflector_client_ui
    )
    target_compile_options(simple_gui_audio_slider_test PRIVATE
      -Wall -Wextra -Wpedantic
    )
    add_test(NAME simple_gui_audio_slider_test COMMAND simple_gui_audio_slider_test)
    set_tests_properties(simple_gui_audio_slider_test PROPERTIES
      ENVIRONMENT "SDL_VIDEODRIVER=dummy"
    )


    add_executable(simple_gui_native_mouse_test
      tests/simple_gui_native_mouse_test.mm
      src/native_language_menu.mm
      src/simple_gui.cpp
    )
    target_include_directories(simple_gui_native_mouse_test PRIVATE src)
    target_link_libraries(simple_gui_native_mouse_test PRIVATE
      PkgConfig::SDL2
      svxreflector_client_ui
      ${COCOA_FRAMEWORK}
      ${APPLICATIONSERVICES_FRAMEWORK}
    )
    target_compile_options(simple_gui_native_mouse_test PRIVATE
      -Wall -Wextra -Wpedantic
    )

    add_executable(voice_history_audioqueue_eos_test
      tests/voice_history_audioqueue_eos_test.cpp)
    target_include_directories(voice_history_audioqueue_eos_test PRIVATE src)
    target_link_libraries(voice_history_audioqueue_eos_test PRIVATE ${AUDIOTOOLBOX_FRAMEWORK})
    target_compile_options(voice_history_audioqueue_eos_test PRIVATE
      -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME voice_history_audioqueue_eos_test
      COMMAND voice_history_audioqueue_eos_test)

    add_executable(simple_gui_localization_test
      tests/simple_gui_localization_test.cpp
      tests/native_language_menu_stub.cpp
      src/simple_gui.cpp
    )
    target_include_directories(simple_gui_localization_test PRIVATE src)
    target_link_libraries(simple_gui_localization_test PRIVATE
      PkgConfig::SDL2
      svxreflector_client_ui
    )
    target_compile_options(simple_gui_localization_test PRIVATE
      -Wall -Wextra -Wpedantic
    )
    add_test(NAME simple_gui_localization_test
      COMMAND simple_gui_localization_test)
    set_tests_properties(simple_gui_localization_test PROPERTIES
      ENVIRONMENT "SDL_VIDEODRIVER=dummy"
    )
  endif()
endif()
