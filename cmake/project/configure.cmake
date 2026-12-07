# Compile-time minimum log level override (empty = Debug: TRACE, Release/NDEBUG: INFO).
set(LCF_LOG_ACTIVE_LEVEL "" CACHE STRING
    "Compile-time minimum log level (TRACE, DEBUG, INFO, WARN, ERROR, CRITICAL, OFF, or 0..6). Empty = auto via NDEBUG.")

if(NOT "${LCF_LOG_ACTIVE_LEVEL}" STREQUAL "")
    string(TOUPPER "${LCF_LOG_ACTIVE_LEVEL}" _lcf_log_level_upper)
    if(_lcf_log_level_upper STREQUAL "TRACE" OR _lcf_log_level_upper STREQUAL "0")
        set(_lcf_log_level_value 0)
    elseif(_lcf_log_level_upper STREQUAL "DEBUG" OR _lcf_log_level_upper STREQUAL "1")
        set(_lcf_log_level_value 1)
    elseif(_lcf_log_level_upper STREQUAL "INFO" OR _lcf_log_level_upper STREQUAL "2")
        set(_lcf_log_level_value 2)
    elseif(_lcf_log_level_upper STREQUAL "WARN" OR _lcf_log_level_upper STREQUAL "3")
        set(_lcf_log_level_value 3)
    elseif(_lcf_log_level_upper STREQUAL "ERROR" OR _lcf_log_level_upper STREQUAL "4")
        set(_lcf_log_level_value 4)
    elseif(_lcf_log_level_upper STREQUAL "CRITICAL" OR _lcf_log_level_upper STREQUAL "5")
        set(_lcf_log_level_value 5)
    elseif(_lcf_log_level_upper STREQUAL "OFF" OR _lcf_log_level_upper STREQUAL "6")
        set(_lcf_log_level_value 6)
    else()
        message(FATAL_ERROR
            "Invalid LCF_LOG_ACTIVE_LEVEL='${LCF_LOG_ACTIVE_LEVEL}'. "
            "Expected TRACE, DEBUG, INFO, WARN, ERROR, CRITICAL, OFF, or 0..6.")
    endif()
    target_compile_definitions(${lib_target} PUBLIC LCF_LOG_ACTIVE_LEVEL=${_lcf_log_level_value})
endif()

# Library-private platform sources and compilation settings; keep platform macros strictly out of public headers.
if(WIN32)
    target_sources(${lib_target} PRIVATE
        src/platform/platform_win32.cpp
    )
    target_compile_definitions(${lib_target} PRIVATE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
    )
elseif(APPLE)
    target_sources(${lib_target} PRIVATE
        src/platform/platform_macos.cpp
    )
    find_package(Threads REQUIRED)
    target_link_libraries(${lib_target} PRIVATE Threads::Threads)
elseif(UNIX)
    target_sources(${lib_target} PRIVATE
        src/platform/platform_linux.cpp
    )
    find_package(Threads REQUIRED)
    target_link_libraries(${lib_target} PRIVATE Threads::Threads)
else()
    message(FATAL_ERROR "Unsupported platform for lcf::log.")
endif()

target_compile_options(${lib_target} PRIVATE
    "$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/W4;/utf-8>"
    "$<$<COMPILE_LANG_AND_ID:CXX,GNU,Clang>:-Wall;-Wextra>"
)
