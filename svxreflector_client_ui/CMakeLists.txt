set(SVXREFLECTOR_UI_TEXTS_FILE "${CMAKE_CURRENT_SOURCE_DIR}/ui_texts.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${SVXREFLECTOR_UI_TEXTS_FILE}"
)
file(READ "${SVXREFLECTOR_UI_TEXTS_FILE}" SVXREFLECTOR_UI_TEXTS_JSON)

function(_svxreflector_collect_ui_keys locale output)
  string(JSON entry_count LENGTH "${SVXREFLECTOR_UI_TEXTS_JSON}" "${locale}")
  if(entry_count LESS 1)
    message(FATAL_ERROR "UI text catalog locale '${locale}' is empty")
  endif()
  math(EXPR last_index "${entry_count} - 1")
  set(keys)
  foreach(index RANGE 0 ${last_index})
    string(JSON key MEMBER "${SVXREFLECTOR_UI_TEXTS_JSON}" "${locale}" ${index})
    list(APPEND keys "${key}")
  endforeach()
  set(${output} "${keys}" PARENT_SCOPE)
endfunction()

_svxreflector_collect_ui_keys(en SVXREFLECTOR_UI_EN_KEYS)
_svxreflector_collect_ui_keys(fi SVXREFLECTOR_UI_FI_KEYS)
set(sorted_en_keys "${SVXREFLECTOR_UI_EN_KEYS}")
set(sorted_fi_keys "${SVXREFLECTOR_UI_FI_KEYS}")
list(SORT sorted_en_keys)
list(SORT sorted_fi_keys)
if(NOT "${sorted_en_keys}" STREQUAL "${sorted_fi_keys}")
  message(FATAL_ERROR "English and Finnish UI catalog keys do not match")
endif()

set(SVXREFLECTOR_REQUIRED_STATUS_KEYS
  status.connecting
  status.authenticated
  status.registering_udp
  status.busy
  status.transmitting
  status.online
  status.mic_error
  status.rx_active
  status.settings_error
  status.connecting_v3
  status.setting_up_udp
  status.connected
  status.connection_failed
  status.error_dns
  status.error_tcp
  status.error_timeout
  status.error_auth_denied
  status.error_callsign
  status.error_server
  status.error_closed
)
foreach(key IN LISTS SVXREFLECTOR_REQUIRED_STATUS_KEYS)
  list(FIND SVXREFLECTOR_UI_EN_KEYS "${key}" key_index)
  if(key_index EQUAL -1)
    message(FATAL_ERROR "Required UI status key '${key}' is missing")
  endif()
endforeach()

function(_svxreflector_escape_cpp_string input output)
  string(REPLACE "\\" "\\\\" escaped "${input}")
  string(REPLACE "\"" "\\\"" escaped "${escaped}")
  string(REPLACE "\n" "\\n" escaped "${escaped}")
  string(REPLACE "\r" "\\r" escaped "${escaped}")
  set(${output} "${escaped}" PARENT_SCOPE)
endfunction()

set(SVXREFLECTOR_UI_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${SVXREFLECTOR_UI_GENERATED_DIR}")
set(SVXREFLECTOR_UI_GENERATED_HEADER
    "${SVXREFLECTOR_UI_GENERATED_DIR}/ui_texts_generated.hpp")
file(WRITE "${SVXREFLECTOR_UI_GENERATED_HEADER}"
  "#pragma once\n\n#include <string_view>\n\nnamespace svxreflector_client_ui::generated {\nstruct TextEntry { std::string_view key; std::string_view en; std::string_view fi; };\ninline constexpr TextEntry kTexts[] = {\n")
foreach(key IN LISTS SVXREFLECTOR_UI_EN_KEYS)
  string(JSON english GET "${SVXREFLECTOR_UI_TEXTS_JSON}" en "${key}")
  string(JSON finnish GET "${SVXREFLECTOR_UI_TEXTS_JSON}" fi "${key}")
  string(STRIP "${english}" english_nonempty)
  string(STRIP "${finnish}" finnish_nonempty)
  if(english_nonempty STREQUAL "" OR finnish_nonempty STREQUAL "")
    message(FATAL_ERROR "UI text catalog entry '${key}' has an empty translation")
  endif()
  _svxreflector_escape_cpp_string("${key}" escaped_key)
  _svxreflector_escape_cpp_string("${english}" escaped_english)
  _svxreflector_escape_cpp_string("${finnish}" escaped_finnish)
  file(APPEND "${SVXREFLECTOR_UI_GENERATED_HEADER}"
    "  {\"${escaped_key}\", \"${escaped_english}\", \"${escaped_finnish}\"},\n")
endforeach()
file(APPEND "${SVXREFLECTOR_UI_GENERATED_HEADER}" "};\n}\n")

add_library(svxreflector_client_ui ui_texts.cpp)
target_include_directories(svxreflector_client_ui PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}"
  "${SVXREFLECTOR_UI_GENERATED_DIR}"
)
target_compile_features(svxreflector_client_ui PUBLIC cxx_std_17)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(svxreflector_client_ui PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(BUILD_TESTING)
  add_executable(ui_texts_catalog_test tests/ui_texts_catalog_test.cpp)
  target_link_libraries(ui_texts_catalog_test PRIVATE svxreflector_client_ui)
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(ui_texts_catalog_test PRIVATE -Wall -Wextra -Wpedantic)
  endif()
  add_test(NAME ui_texts_catalog_test COMMAND ui_texts_catalog_test)

  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_test(
    NAME ui_texts_json_test
    COMMAND Python3::Interpreter
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/ui_texts_json_test.py"
            "${SVXREFLECTOR_UI_TEXTS_FILE}"
  )
endif()
