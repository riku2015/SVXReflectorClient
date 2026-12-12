cmake_minimum_required(VERSION 3.20)

add_library(svxreflector_protocol_core STATIC src/protocol_core.cpp)
target_include_directories(svxreflector_protocol_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(svxreflector_protocol_core PUBLIC cxx_std_17)
if(MSVC)
    target_compile_options(svxreflector_protocol_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(svxreflector_protocol_core PRIVATE -Wall -Wextra -Wpedantic)
endif()
