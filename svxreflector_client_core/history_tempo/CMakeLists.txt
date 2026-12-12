cmake_minimum_required(VERSION 3.20)

project(svxreflector_history_tempo LANGUAGES C CXX)

file(SHA256 "${CMAKE_CURRENT_LIST_DIR}/../third_party/sonic/sonic.c" SONIC_C_SHA256)
file(SHA256 "${CMAKE_CURRENT_LIST_DIR}/../third_party/sonic/sonic.h" SONIC_H_SHA256)
file(SHA256 "${CMAKE_CURRENT_LIST_DIR}/../third_party/sonic/LICENSE" SONIC_LICENSE_SHA256)
if(NOT SONIC_C_SHA256 STREQUAL "4a21d8086f844e3e68cb4f85961623a69d35da8ca93cf6ea704ccd125e64eaf5"
   OR NOT SONIC_H_SHA256 STREQUAL "a2fc087b68c25141e2fb7ab56e71b111bee79cf311fcc850d492eb574c0eeffe"
   OR NOT SONIC_LICENSE_SHA256 STREQUAL "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30")
  message(FATAL_ERROR "Vendored Sonic source hash mismatch; expected values are recorded in third_party/sonic/PINNED.md")
endif()
add_library(svxreflector_history_tempo STATIC
    ../src/history_tempo.cpp
    ../third_party/sonic/sonic.c)
target_include_directories(svxreflector_history_tempo PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../src" PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../third_party/sonic")
target_compile_features(svxreflector_history_tempo PUBLIC cxx_std_17)
set_target_properties(svxreflector_history_tempo PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
  target_compile_options(svxreflector_history_tempo PRIVATE /W4 /permissive-)
else()
  target_compile_options(svxreflector_history_tempo PRIVATE -Wall -Wextra -Wpedantic)
endif()
