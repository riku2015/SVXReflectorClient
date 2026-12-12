cmake_minimum_required(VERSION 3.20)
include("${CMAKE_CURRENT_SOURCE_DIR}/../client_version.cmake")
project(svxreflector_client_windows VERSION ${SVX_CLIENT_VERSION_MARKETING} LANGUAGES C CXX RC)

include(CTest)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT WIN32)
  message(FATAL_ERROR
    "This project builds a Windows executable. Configure it with a Windows toolchain.")
endif()

set(SVX_WORKSPACE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(SVX_MACOS_CLIENT_DIR "${SVX_WORKSPACE_ROOT}/svxreflector_client_macos")
set(SVX_CORE_DIR "${SVX_WORKSPACE_ROOT}/svxreflector_client_core")
set(SVX_UI_DIR "${SVX_WORKSPACE_ROOT}/svxreflector_client_ui")
set(SVX_SQLITE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite-amalgamation-3540100")

add_subdirectory("${SVX_CORE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/shared-core")
add_subdirectory("${SVX_CORE_DIR}/history_tempo" "${CMAKE_CURRENT_BINARY_DIR}/history-tempo")
add_subdirectory("${SVX_UI_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/shared-ui")

find_package(OpenSSL 3.0 REQUIRED COMPONENTS SSL Crypto)
find_package(SDL2 CONFIG REQUIRED)
find_path(OPUS_INCLUDE_DIR NAMES opus.h PATH_SUFFIXES opus REQUIRED)
find_library(OPUS_LIBRARY NAMES opus REQUIRED)

set(SVX_SQLITE_ARCHIVE "${SVX_SQLITE_DIR}/sqlite-amalgamation-3540100.zip")
set(SVX_SQLITE_SHA3 "92281c86e2957f9b9305890f9ac04204caa7b677cc868dc326d942689df28e30")
set(SVX_SQLITE_C_SHA3 "e2b869d3003b33c942b7dd7063604fbc53553e1b66609570df39b9b7b558ee81")
set(SVX_SQLITE_H_SHA3 "15ef3f5dbc4a7a980f828fa0d1e473cee5a124e7bb77e9bc70fc0bfa3f9a2af8")
if(NOT EXISTS "${SVX_SQLITE_ARCHIVE}" OR
   NOT EXISTS "${SVX_SQLITE_DIR}/sqlite3.c" OR
   NOT EXISTS "${SVX_SQLITE_DIR}/sqlite3.h")
  message(FATAL_ERROR "Verified SQLite 3.54.1 amalgamation is missing")
endif()
file(SHA3_256 "${SVX_SQLITE_ARCHIVE}" SVX_SQLITE_ARCHIVE_SHA3)
if(NOT SVX_SQLITE_ARCHIVE_SHA3 STREQUAL SVX_SQLITE_SHA3)
  message(FATAL_ERROR "SQLite amalgamation archive SHA3-256 mismatch")
endif()
file(STRINGS "${SVX_SQLITE_DIR}/sqlite3.h" SVX_SQLITE_VERSION_LINE
  REGEX "#define SQLITE_VERSION.*3\\.54\\.1")
if(NOT SVX_SQLITE_VERSION_LINE)
  message(FATAL_ERROR "SQLite amalgamation version is not 3.54.1")
endif()
file(SHA3_256 "${SVX_SQLITE_DIR}/sqlite3.c" SVX_SQLITE_C_SHA3_ACTUAL)
file(SHA3_256 "${SVX_SQLITE_DIR}/sqlite3.h" SVX_SQLITE_H_SHA3_ACTUAL)
if(NOT SVX_SQLITE_C_SHA3_ACTUAL STREQUAL SVX_SQLITE_C_SHA3 OR
   NOT SVX_SQLITE_H_SHA3_ACTUAL STREQUAL SVX_SQLITE_H_SHA3)
  message(FATAL_ERROR "Extracted SQLite amalgamation does not match the pinned release files")
endif()
add_library(svxreflector_sqlite STATIC "${SVX_SQLITE_DIR}/sqlite3.c")
target_include_directories(svxreflector_sqlite PUBLIC "${SVX_SQLITE_DIR}")
target_compile_definitions(svxreflector_sqlite PRIVATE
  SQLITE_THREADSAFE=1
  SQLITE_OMIT_LOAD_EXTENSION=1
  WINVER=0x0601
  _WIN32_WINNT=0x0601
)

if(TARGET SDL2::SDL2)
  set(SVX_SDL2_TARGET SDL2::SDL2)
elseif(TARGET SDL2::SDL2-static)
  set(SVX_SDL2_TARGET SDL2::SDL2-static)
else()
  message(FATAL_ERROR "SDL2 package did not export SDL2::SDL2 or SDL2::SDL2-static")
endif()

add_library(svxreflector_audio_core STATIC
  "${SVX_CORE_DIR}/src/audio_rx.cpp"
  "${SVX_CORE_DIR}/src/audio_tx.cpp"
)
target_include_directories(svxreflector_audio_core PUBLIC
  "${SVX_CORE_DIR}/src"
  "${SVX_MACOS_CLIENT_DIR}/src"
  "${OPUS_INCLUDE_DIR}"
)
target_link_libraries(svxreflector_audio_core PUBLIC "${OPUS_LIBRARY}")

add_library(svxreflector_voice_history STATIC
  "${SVX_MACOS_CLIENT_DIR}/src/voice_history.cpp"
  "${SVX_MACOS_CLIENT_DIR}/src/voice_history_reader.cpp"
)
target_include_directories(svxreflector_voice_history PUBLIC
  "${SVX_MACOS_CLIENT_DIR}/src"
  "${OPUS_INCLUDE_DIR}"
)
target_link_libraries(svxreflector_voice_history PRIVATE svxreflector_sqlite "${OPUS_LIBRARY}" "${SVX_SDL2_TARGET}")
target_compile_definitions(svxreflector_voice_history PRIVATE WINVER=0x0601 _WIN32_WINNT=0x0601)
target_compile_definitions(svxreflector_audio_core PRIVATE WINVER=0x0601 _WIN32_WINNT=0x0601)
target_compile_definitions(svxreflector_protocol_core PRIVATE WINVER=0x0601 _WIN32_WINNT=0x0601)
target_compile_definitions(svxreflector_client_ui PRIVATE WINVER=0x0601 _WIN32_WINNT=0x0601)

set(SVX_WINDOWS_APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/resources/svxreflector-client-windows.ico")
if(NOT EXISTS "${SVX_WINDOWS_APP_ICON}")
  message(FATAL_ERROR "Windows application icon is missing")
endif()
file(SIZE "${SVX_WINDOWS_APP_ICON}" SVX_WINDOWS_APP_ICON_SIZE)
if(SVX_WINDOWS_APP_ICON_SIZE LESS 22)
  message(FATAL_ERROR "Windows application icon is truncated")
endif()
file(READ "${SVX_WINDOWS_APP_ICON}" SVX_WINDOWS_APP_ICON_HEADER LIMIT 6 HEX)
string(SUBSTRING "${SVX_WINDOWS_APP_ICON_HEADER}" 0 8 SVX_WINDOWS_APP_ICON_MAGIC)
if(NOT SVX_WINDOWS_APP_ICON_MAGIC STREQUAL "00000100")
  message(FATAL_ERROR "Windows application icon has an invalid ICO header")
endif()
string(SUBSTRING "${SVX_WINDOWS_APP_ICON_HEADER}" 8 2 SVX_WINDOWS_APP_ICON_COUNT_LO)
string(SUBSTRING "${SVX_WINDOWS_APP_ICON_HEADER}" 10 2 SVX_WINDOWS_APP_ICON_COUNT_HI)
if(NOT SVX_WINDOWS_APP_ICON_COUNT_HI STREQUAL "00" OR
   NOT SVX_WINDOWS_APP_ICON_COUNT_LO STREQUAL "09")
  message(FATAL_ERROR "Windows application icon must have 9 images")
endif()

configure_file("${CMAKE_CURRENT_SOURCE_DIR}/version.rc.in"
  "${CMAKE_CURRENT_BINARY_DIR}/version.rc" @ONLY)
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/version.rc" PROPERTIES
  OBJECT_DEPENDS "${SVX_WINDOWS_APP_ICON}")
add_executable(svxreflector-client-windows WIN32
  "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
  "${SVX_MACOS_CLIENT_DIR}/src/main.cpp"
  "${SVX_MACOS_CLIENT_DIR}/src/simple_gui.cpp"
  src/audio_backend_windows.cpp
  src/native_language_menu_windows.cpp
  src/voice_history_player_windows.cpp
  src/windows_power_signal.cpp
)
target_include_directories(svxreflector-client-windows PRIVATE
  src
  "${SVX_CORE_DIR}/src"
  "${SVX_MACOS_CLIENT_DIR}/src"
  "${OPUS_INCLUDE_DIR}"
)
target_link_libraries(svxreflector-client-windows PRIVATE
  svxreflector_protocol_core
  svxreflector_audio_core
  svxreflector_client_ui
  svxreflector_voice_history
  svxreflector_history_tempo
  OpenSSL::SSL
  OpenSSL::Crypto
  "${SVX_SDL2_TARGET}"
  ws2_32
  crypt32
  user32
  advapi32
  winmm
)
target_compile_definitions(svxreflector-client-windows PRIVATE
  SVX_ENABLE_VOICE_HISTORY=1
  SVX_CLIENT_VERSION=\"${SVX_CLIENT_VERSION}\"
  SVX_CLIENT_BUILD_NUMBER=\"${SVX_CLIENT_BUILD_NUMBER}\")
target_compile_definitions(svxreflector-client-windows PRIVATE
  WINVER=0x0601
  _WIN32_WINNT=0x0601
  SDL_MAIN_HANDLED
)

if(MSVC)
  target_compile_options(svxreflector_audio_core PRIVATE /W4 /permissive-)
  target_compile_options(svxreflector_voice_history PRIVATE /W4 /permissive- /utf-8)
  target_compile_options(svxreflector_client_ui PRIVATE /W4 /permissive- /utf-8)
  target_compile_options(svxreflector-client-windows PRIVATE /W4 /permissive- /utf-8)
else()
  target_compile_options(svxreflector_audio_core PRIVATE -Wall -Wextra -Wpedantic)
  target_compile_options(svxreflector_voice_history PRIVATE -Wall -Wextra -Wpedantic)
  target_compile_options(svxreflector-client-windows PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(BUILD_TESTING)

  add_executable(windows_power_signal_test src/windows_power_signal_test.cpp)
  target_include_directories(windows_power_signal_test PRIVATE src)
  add_test(NAME windows_power_signal_test COMMAND windows_power_signal_test)

  add_test(NAME windows_app_icon
    COMMAND "${CMAKE_COMMAND}"
      "-DSVX_ICO=${SVX_WINDOWS_APP_ICON}"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/resources/check_app_icon.cmake")

  add_executable(desktop_output_policy_test
    "${SVX_MACOS_CLIENT_DIR}/tests/desktop_output_policy_test.cpp"
  )
  target_include_directories(desktop_output_policy_test PRIVATE
    "${SVX_MACOS_CLIENT_DIR}/src"
  )
  target_compile_definitions(desktop_output_policy_test PRIVATE
    WINVER=0x0601 _WIN32_WINNT=0x0601
  )
  add_test(NAME desktop_output_policy_test COMMAND desktop_output_policy_test)

  add_executable(voice_history_test
    "${SVX_MACOS_CLIENT_DIR}/tests/voice_history_test.cpp"
    "${SVX_MACOS_CLIENT_DIR}/tests/voice_history_player_stub.cpp"
    "${SVX_MACOS_CLIENT_DIR}/src/voice_history.cpp"
    "${SVX_MACOS_CLIENT_DIR}/src/voice_history_reader.cpp"
  )
  target_include_directories(voice_history_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src" "${OPUS_INCLUDE_DIR}")
  target_link_libraries(voice_history_test PRIVATE svxreflector_sqlite "${OPUS_LIBRARY}")
  add_test(NAME voice_history_test COMMAND voice_history_test)

  add_executable(voice_history_reader_test
    "${SVX_MACOS_CLIENT_DIR}/tests/voice_history_reader_test.cpp"
    "${SVX_MACOS_CLIENT_DIR}/src/voice_history_reader.cpp"
  )
  target_include_directories(voice_history_reader_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src" "${OPUS_INCLUDE_DIR}")
  target_link_libraries(voice_history_reader_test PRIVATE "${OPUS_LIBRARY}")
  add_test(NAME voice_history_reader_test COMMAND voice_history_reader_test)

  add_executable(voice_history_sdl_player_test
    src/voice_history_sdl_player_test.cpp
    src/voice_history_player_windows.cpp
  )
  target_include_directories(voice_history_sdl_player_test PRIVATE
    "${SVX_MACOS_CLIENT_DIR}/src"
    "${OPUS_INCLUDE_DIR}"
  )
  target_link_libraries(voice_history_sdl_player_test PRIVATE
    svxreflector_voice_history
    svxreflector_history_tempo
    "${SVX_SDL2_TARGET}"
    "${OPUS_LIBRARY}"
  )
  target_compile_definitions(voice_history_sdl_player_test PRIVATE SDL_MAIN_HANDLED)
  add_test(NAME voice_history_sdl_player_test COMMAND voice_history_sdl_player_test)

  add_executable(protocol_core_test
    "${SVX_CORE_DIR}/tests/protocol_core_test.cpp")
  target_link_libraries(protocol_core_test PRIVATE svxreflector_protocol_core)
  add_test(NAME protocol_core_test COMMAND protocol_core_test)

  add_executable(audio_tx_codec_test
    "${SVX_MACOS_CLIENT_DIR}/tests/audio_tx_codec_test.cpp")
  target_link_libraries(audio_tx_codec_test PRIVATE svxreflector_audio_core)
  add_test(NAME audio_tx_codec_test COMMAND audio_tx_codec_test)

  add_executable(audio_rx_engine_test
    "${SVX_MACOS_CLIENT_DIR}/tests/audio_rx_engine_test.cpp")
  target_link_libraries(audio_rx_engine_test PRIVATE svxreflector_audio_core)
  add_test(NAME audio_rx_engine_test COMMAND audio_rx_engine_test)

  add_executable(tx_timer_warning_test
    "${SVX_MACOS_CLIENT_DIR}/tests/tx_timer_warning_test.cpp")
  target_include_directories(tx_timer_warning_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src")
  add_test(NAME tx_timer_warning_test COMMAND tx_timer_warning_test)

  add_executable(connection_error_test
    "${SVX_MACOS_CLIENT_DIR}/tests/connection_error_test.cpp")
  target_include_directories(connection_error_test PRIVATE "${SVX_MACOS_CLIENT_DIR}/src")
  target_link_libraries(connection_error_test PRIVATE svxreflector_client_ui)
  add_test(NAME connection_error_test COMMAND connection_error_test)

  if(MSVC)
    target_compile_options(voice_history_test PRIVATE /UNDEBUG)
    target_compile_options(voice_history_reader_test PRIVATE /UNDEBUG)
    target_compile_options(voice_history_sdl_player_test PRIVATE /UNDEBUG)
    target_compile_options(tx_timer_warning_test PRIVATE /UNDEBUG)
    target_compile_options(connection_error_test PRIVATE /UNDEBUG)
  else()
    target_compile_options(voice_history_test PRIVATE -UNDEBUG)
    target_compile_options(voice_history_reader_test PRIVATE -UNDEBUG)
    target_compile_options(voice_history_sdl_player_test PRIVATE -UNDEBUG)
    target_compile_options(tx_timer_warning_test PRIVATE -UNDEBUG)
    target_compile_options(connection_error_test PRIVATE -UNDEBUG)
  endif()
endif()
