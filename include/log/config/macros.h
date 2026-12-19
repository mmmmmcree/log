#pragma once

// The module interface overrides this locally after loading standard headers.
#ifndef LCF_LOG_EXPORT
#define LCF_LOG_EXPORT
#endif

#ifndef LCF_LOG_NO_UNIQUE_ADDRESS
#if defined(_MSC_VER)
#define LCF_LOG_NO_UNIQUE_ADDRESS [[msvc::no_unique_address]]
#else
#define LCF_LOG_NO_UNIQUE_ADDRESS [[no_unique_address]]
#endif
#endif

// Levels strictly below LCF_LOG_ACTIVE_LEVEL compile down to empty no-op functions.
#define LCF_LOG_LEVEL_TRACE 0
#define LCF_LOG_LEVEL_DEBUG 1
#define LCF_LOG_LEVEL_INFO 2
#define LCF_LOG_LEVEL_WARN 3
#define LCF_LOG_LEVEL_ERROR 4
#define LCF_LOG_LEVEL_CRITICAL 5
#define LCF_LOG_LEVEL_OFF 6

#ifndef LCF_LOG_ACTIVE_LEVEL
#if defined(NDEBUG)
#define LCF_LOG_ACTIVE_LEVEL LCF_LOG_LEVEL_INFO
#else
#define LCF_LOG_ACTIVE_LEVEL LCF_LOG_LEVEL_TRACE
#endif
#endif
