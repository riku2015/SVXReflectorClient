cmake_minimum_required(VERSION 3.25)
include("${CMAKE_CURRENT_LIST_DIR}/../client_version.cmake")
project(SvxReflectorIOS VERSION ${SVX_CLIENT_VERSION_MARKETING} LANGUAGES C CXX OBJCXX Swift)

if(NOT CMAKE_GENERATOR STREQUAL "Xcode")
    message(FATAL_ERROR "Generate the iOS app with the Xcode generator.")
endif()
if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
    message(FATAL_ERROR "This project must be configured with CMAKE_SYSTEM_NAME=iOS.")
endif()

set(CMAKE_XCODE_GENERATE_SCHEME ON)
set(CMAKE_XCODE_GENERATE_TOP_LEVEL_PROJECT_ONLY ON)

set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "Minimum iOS version" FORCE)
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "iPhone device architecture" FORCE)

# Public-release identity, overridable from the command line / Xcode.
# Default keeps the project's generic bundle identifiers; a distributor must
# set their own bundle ID (and development team for a device build) — no
# personal team, account or provisioning profile is shipped.
set(SVX_IOS_BUNDLE_ID "fi.svxlink.client.ios" CACHE STRING "Main app bundle identifier")
set(SVX_IOS_LIVEACTIVITY_BUNDLE_ID "${SVX_IOS_BUNDLE_ID}.liveactivity" CACHE STRING "Live Activity extension bundle identifier")
set(SVX_IOS_DEVELOPMENT_TEAM "" CACHE STRING "Apple development team ID (empty = Xcode automatic / unsigned compile-check)")
option(SVX_IOS_CODE_SIGNING "Enable code signing for the app and extension" ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

get_filename_component(SVX_WORKSPACE_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(SVX_CORE_DIR "${SVX_WORKSPACE_ROOT}/svxreflector_client_core")
set(SVX_UI_TEXTS_JSON "${SVX_WORKSPACE_ROOT}/svxreflector_client_ui/ui_texts.json")
if(NOT EXISTS "${SVX_UI_TEXTS_JSON}")
    message(FATAL_ERROR "The shared UI text catalog is missing: ${SVX_UI_TEXTS_JSON}")
endif()
set(OPUS_SOURCE_DIR "${SVX_WORKSPACE_ROOT}/third_party/opus-1.5.2")
if(NOT EXISTS "${OPUS_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "The vendored Opus source directory is missing.")
endif()
set(CMAKE_DISABLE_FIND_PACKAGE_Git TRUE)

add_subdirectory("${SVX_CORE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/shared-core")

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_CMAKE_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
add_subdirectory("${OPUS_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/opus")

add_library(svxreflector_ios_audio_rx STATIC
    "${SVX_CORE_DIR}/src/audio_rx.cpp")
target_include_directories(svxreflector_ios_audio_rx PUBLIC
    "${SVX_CORE_DIR}/src")
target_compile_features(svxreflector_ios_audio_rx PUBLIC cxx_std_17)
target_compile_options(svxreflector_ios_audio_rx PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(svxreflector_ios_audio_rx PUBLIC Opus::opus)

add_library(svxreflector_ios_audio_tx STATIC
    "${SVX_CORE_DIR}/src/audio_tx.cpp")
target_include_directories(svxreflector_ios_audio_tx PUBLIC
    "${SVX_CORE_DIR}/src")
target_compile_features(svxreflector_ios_audio_tx PUBLIC cxx_std_17)
target_compile_options(svxreflector_ios_audio_tx PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(svxreflector_ios_audio_tx PUBLIC Opus::opus)

find_library(AVFOUNDATION_FRAMEWORK AVFoundation REQUIRED)
find_library(AUDIOTOOLBOX_FRAMEWORK AudioToolbox REQUIRED)
find_library(SWIFTUI_FRAMEWORK SwiftUI REQUIRED)
find_library(FOUNDATION_FRAMEWORK Foundation REQUIRED)
execute_process(
    COMMAND xcrun --sdk iphoneos --show-sdk-path
    OUTPUT_VARIABLE IOS_SDK_PATH
    OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY)
find_library(SQLITE3_LIBRARY NAMES sqlite3
    PATHS "${IOS_SDK_PATH}/usr/lib"
    NO_DEFAULT_PATH
    REQUIRED)

add_executable(SvxReflectorIOS MACOSX_BUNDLE
    src/SvxReflectorIOSApp.swift
    src/V1RxClient.swift
    src/IOSServerProfiles.swift
    src/V1RuntimePolicies.swift
    src/V1TransmitStartTonePlayer.swift
    src/MeterPresentation.swift
    src/VoiceHistoryModel.swift
    src/VoiceHistoryView.swift
    src/RadioLiveActivity.swift
    src/IOSLiveActivityFreshnessPolicy.swift
    src/IOSPeriodicRefreshPolicy.swift
    src/RadioLiveActivityController.swift
    src/AudioRxBridge.mm
    src/AudioTxBridge.mm
    src/VoiceHistoryBridge.mm
    "${SVX_WORKSPACE_ROOT}/svxreflector_client_macos/src/voice_history.cpp"
    "${SVX_WORKSPACE_ROOT}/svxreflector_client_macos/src/voice_history_reader.cpp"
    "${SVX_WORKSPACE_ROOT}/svxreflector_client_macos/src/voice_history_player_macos.cpp"
    src/AudioMeterSnapshotPolicy.h)

# iOS app icon asset catalog.
set(SVX_IOS_ASSET_CATALOG "${CMAKE_CURRENT_LIST_DIR}/resources/Assets.xcassets")
target_sources(SvxReflectorIOS PRIVATE "${SVX_IOS_ASSET_CATALOG}")
set_source_files_properties("${SVX_IOS_ASSET_CATALOG}" PROPERTIES
    MACOSX_PACKAGE_LOCATION Resources)
set_source_files_properties("${SVX_UI_TEXTS_JSON}" PROPERTIES
    MACOSX_PACKAGE_LOCATION Resources
    HEADER_FILE_ONLY TRUE)
target_sources(SvxReflectorIOS PRIVATE "${SVX_UI_TEXTS_JSON}")
target_include_directories(SvxReflectorIOS PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/src"
    "${SVX_CORE_DIR}/src"
    "${SVX_WORKSPACE_ROOT}/svxreflector_client_macos/src")
target_compile_features(SvxReflectorIOS PRIVATE cxx_std_17)
target_link_libraries(SvxReflectorIOS PRIVATE
    svxreflector_protocol_core
    svxreflector_ios_audio_rx
    svxreflector_ios_audio_tx
    "${AVFOUNDATION_FRAMEWORK}"
    "${AUDIOTOOLBOX_FRAMEWORK}"
    "${SWIFTUI_FRAMEWORK}"
    "${FOUNDATION_FRAMEWORK}"
    "${SQLITE3_LIBRARY}"
    Opus::opus)
configure_file("${CMAKE_CURRENT_LIST_DIR}/src/Info.plist"
    "${CMAKE_CURRENT_BINARY_DIR}/Info.plist" @ONLY)
set_target_properties(SvxReflectorIOS PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
    XCODE_ATTRIBUTE_INFOPLIST_FILE "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
    XCODE_ATTRIBUTE_GENERATE_INFOPLIST_FILE "NO"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${SVX_IOS_BUNDLE_ID}"
    XCODE_ATTRIBUTE_PRODUCT_NAME "SvxReflector"
    XCODE_ATTRIBUTE_OTHER_LDFLAGS "-weak_framework ActivityKit"
    XCODE_ATTRIBUTE_SDKROOT "iphoneos"
    XCODE_ATTRIBUTE_SUPPORTED_PLATFORMS "iphoneos"
    XCODE_ATTRIBUTE_ARCHS "arm64"
    XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET "15.0"
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1"
    XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${SVX_IOS_DEVELOPMENT_TEAM}"
    XCODE_ATTRIBUTE_SWIFT_VERSION "5.0"
    XCODE_ATTRIBUTE_SWIFT_OBJC_BRIDGING_HEADER "${CMAKE_CURRENT_LIST_DIR}/src/AudioRxBridge.h"
    XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME "AppIcon"
    XCODE_ATTRIBUTE_CODE_SIGN_STYLE "Automatic"
    XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "${SVX_IOS_CODE_SIGNING}")

configure_file("${CMAKE_CURRENT_LIST_DIR}/src/LiveActivity-Info.plist"
    "${CMAKE_CURRENT_BINARY_DIR}/LiveActivity-Info.plist" @ONLY)
add_executable(SvxReflectorLiveActivityExtension MACOSX_BUNDLE
    src/RadioLiveActivity.swift
    src/V1RuntimePolicies.swift
    src/IOSLiveActivityFreshnessPolicy.swift
    src/SvxReflectorLiveActivityWidget.swift)
set_target_properties(SvxReflectorLiveActivityExtension PROPERTIES
    XCODE_PRODUCT_TYPE "com.apple.product-type.app-extension"
    XCODE_EXPLICIT_FILE_TYPE "wrapper.app-extension"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/LiveActivity-Info.plist"
    XCODE_ATTRIBUTE_INFOPLIST_FILE "${CMAKE_CURRENT_BINARY_DIR}/LiveActivity-Info.plist"
    XCODE_ATTRIBUTE_GENERATE_INFOPLIST_FILE "NO"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${SVX_IOS_LIVEACTIVITY_BUNDLE_ID}"
    XCODE_ATTRIBUTE_PRODUCT_NAME "SvxReflectorLiveActivityExtension"
    XCODE_ATTRIBUTE_WRAPPER_EXTENSION "appex"
    XCODE_ATTRIBUTE_SDKROOT "iphoneos"
    XCODE_ATTRIBUTE_SUPPORTED_PLATFORMS "iphoneos"
    XCODE_ATTRIBUTE_ARCHS "arm64"
    XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET "16.1"
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1"
    XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${SVX_IOS_DEVELOPMENT_TEAM}"
    XCODE_ATTRIBUTE_SWIFT_VERSION "5.0"
    XCODE_ATTRIBUTE_APPLICATION_EXTENSION_API_ONLY "YES"
    XCODE_ATTRIBUTE_CODE_SIGN_STYLE "Automatic"
    XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "${SVX_IOS_CODE_SIGNING}")
set_property(TARGET SvxReflectorIOS APPEND PROPERTY
    XCODE_EMBED_APP_EXTENSIONS SvxReflectorLiveActivityExtension)
set_target_properties(SvxReflectorIOS PROPERTIES
    XCODE_EMBED_APP_EXTENSIONS "SvxReflectorLiveActivityExtension"
    XCODE_EMBED_APP_EXTENSIONS_CODE_SIGN_ON_COPY TRUE)
add_dependencies(SvxReflectorIOS SvxReflectorLiveActivityExtension)
