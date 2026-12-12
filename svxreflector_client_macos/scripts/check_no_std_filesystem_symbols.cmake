# Post-link guard for macOS deployment targets below 10.15.
#
# std::filesystem only exists in libc++ from macOS 10.15 on. A binary built
# for an older deployment target must therefore not carry any undefined
# std::__fs::filesystem symbols: they link fine on the build host but make
# dyld abort at launch on the old system. Code must go through
# filesystem_compat.hpp (svx_filesystem) instead, which uses its POSIX
# fallback below 10.15.
#
# Invoked from CMake as:
#   cmake -DCHECK_BINARY=<path> -DCMAKE_MODULE_PATH=<scripts dir>
#         -DMACOSX_DEPLOYMENT_TARGET=<target>
#         -DNM_EXECUTABLE=<nm> -P check_no_std_filesystem_symbols.cmake
# Exits non-zero (FATAL_ERROR) when undefined std::filesystem symbols are
# found, when nm fails, or when the inspected file has no Mach-O symbols.

if(NOT CHECK_BINARY)
  message(FATAL_ERROR "check_no_std_filesystem_symbols: CHECK_BINARY not set")
endif()
if(NOT NM_EXECUTABLE)
  set(NM_EXECUTABLE "nm")
endif()

# Only a parsed "<major>.<minor>" target below 10.15 needs the guard. An
# unset deployment target inherits the host default (newer than 10.15), and
# non-Mach-O targets are out of scope.
if(DEFINED MACOSX_DEPLOYMENT_TARGET AND MACOSX_DEPLOYMENT_TARGET)
  string(REGEX MATCH "^([0-9]+)\\.([0-9]+)" _svx_match "${MACOSX_DEPLOYMENT_TARGET}")
  if(NOT CMAKE_MATCH_1 STREQUAL "")
    math(EXPR _svx_major_minor "${CMAKE_MATCH_1} * 100 + ${CMAKE_MATCH_2}")
    if(_svx_major_minor LESS 1015)
      message(STATUS "Checking ${CHECK_BINARY} for undefined std::filesystem symbols (deployment target ${MACOSX_DEPLOYMENT_TARGET})")
      execute_process(
        COMMAND "${NM_EXECUTABLE}" -u "${CHECK_BINARY}"
        OUTPUT_VARIABLE _svx_nm_output
        ERROR_VARIABLE _svx_nm_error
        RESULT_VARIABLE _svx_nm_result
        OUTPUT_STRIP_TRAILING_WHITESPACE)
      if(NOT _svx_nm_result EQUAL 0)
        message(FATAL_ERROR
          "check_no_std_filesystem_symbols: nm failed (${_svx_nm_result}) on ${CHECK_BINARY}: ${_svx_nm_error}")
      endif()
      # libc++ std::filesystem symbols look like
      # __ZNSt3__14__fs10filesystem... / __ZNKSt3__14__fs10filesystem...
      # (undefined entries list the leading underscore). The length-prefixed
      # forms avoid false positives from unrelated identifiers.
      string(REGEX MATCHALL "[A-Za-z0-9_.$]*St3__14__fs10filesystem[A-Za-z0-9_.$]*" _svx_found "${_svx_nm_output}")
      if(_svx_found)
        string(REPLACE ";" "\n  " _svx_found_text "${_svx_found}")
        message(FATAL_ERROR
          "check_no_std_filesystem_symbols: ${CHECK_BINARY} has undefined std::filesystem symbols but the deployment target is ${MACOSX_DEPLOYMENT_TARGET} (< 10.15), where libc++ provides no std::filesystem. Use filesystem_compat.hpp (svx_filesystem) instead of <filesystem>/std::filesystem:\n  ${_svx_found_text}")
      endif()
      message(STATUS "check_no_std_filesystem_symbols: OK, no undefined std::filesystem symbols in ${CHECK_BINARY}")
    endif()
  endif()
endif()
