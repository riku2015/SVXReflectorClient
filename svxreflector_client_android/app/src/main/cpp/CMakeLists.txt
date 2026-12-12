cmake_minimum_required(VERSION 3.22.1)
project(svxclient_android LANGUAGES C CXX)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(SVXREFLECTOR_CLIENT_CORE_DIR
    "${CMAKE_CURRENT_LIST_DIR}/../../../../../svxreflector_client_core")
set(SVXREFLECTOR_ANDROID_ROOT
    "${CMAKE_CURRENT_LIST_DIR}/../../../../")

add_subdirectory("${SVXREFLECTOR_CLIENT_CORE_DIR}"
    "${CMAKE_CURRENT_BINARY_DIR}/shared-core")
add_subdirectory("${SVXREFLECTOR_CLIENT_CORE_DIR}/history_tempo"
    "${CMAKE_CURRENT_BINARY_DIR}/history-tempo")

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(CMAKE_DISABLE_FIND_PACKAGE_Git TRUE)
set(OPUS_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_CMAKE_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
add_subdirectory("${SVXREFLECTOR_ANDROID_ROOT}/../third_party/opus-1.5.2"
    "${CMAKE_CURRENT_BINARY_DIR}/opus")

add_library(svxreflector_android_audio STATIC
    "${SVXREFLECTOR_CLIENT_CORE_DIR}/src/audio_rx.cpp"
    "${SVXREFLECTOR_CLIENT_CORE_DIR}/src/audio_tx.cpp")
target_include_directories(svxreflector_android_audio PUBLIC
    "${SVXREFLECTOR_CLIENT_CORE_DIR}/src")
target_compile_features(svxreflector_android_audio PUBLIC cxx_std_17)
target_compile_options(svxreflector_android_audio PRIVATE
    -Wall -Wextra -Wpedantic)
target_link_libraries(svxreflector_android_audio PUBLIC Opus::opus)

add_library(svxclient_android SHARED native_bridge.cpp history_tempo_jni.cpp)
target_compile_features(svxclient_android PRIVATE cxx_std_17)
target_compile_options(svxclient_android PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(svxclient_android PRIVATE
    svxreflector_protocol_core
    svxreflector_android_audio
    svxreflector_history_tempo)
