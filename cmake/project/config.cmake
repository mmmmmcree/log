# Per-library identity and explicit file lists. Consumers select BUILD_SHARED_LIBS.
set(lib_name log)
set(lib_package LCFLog)
set(lib_version 0.1.0)
set(lib_cxx_standard 23)
set(lib_header_only OFF)
set(lib_namespace "")
set(lib_option_prefix "")
file(GLOB_RECURSE lib_headers CONFIGURE_DEPENDS
    RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/${lib_name}/*.h")
set(lib_sources
    src/log.cpp
    src/color.cpp
    src/format_record.cpp
    src/logger.cpp
    src/sinks/console_sink.cpp
    src/sinks/file_sink.cpp
)
if(WIN32)
    list(APPEND lib_sources src/platform/platform_win32.cpp)
elseif(APPLE)
    list(APPEND lib_sources src/platform/platform_macos.cpp)
elseif(UNIX)
    list(APPEND lib_sources src/platform/platform_linux.cpp)
else()
    message(FATAL_ERROR "Unsupported platform for lcf::log.")
endif()
set(lib_module_files modules/log.cppm)
set(lib_module_name lcf.log)
set(lib_test_header log/log.h)
