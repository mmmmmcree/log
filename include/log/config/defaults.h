#pragma once

#include <log/config/macros.h>
#include <log/declarations/enums.h>

#include <cstddef>
#include <string_view>

LCF_LOG_EXPORT
namespace lcf::log::config {

inline constexpr std::string_view k_default_logger_name = "app";
inline constexpr std::string_view k_default_separator = " ";
inline constexpr Level k_default_level = Level::eInfo;
inline constexpr Level k_default_sink_level = Level::eTrace;
inline constexpr Level k_default_file_flush_level = Level::eError;
inline constexpr DispatchMode k_default_dispatch_mode = DispatchMode::eSync;
inline constexpr OverflowPolicy k_default_overflow_policy = OverflowPolicy::eDropOldest;
inline constexpr std::size_t k_default_queue_capacity = 1024u;
inline constexpr std::size_t k_default_batch_capacity = 64u;
inline constexpr std::size_t k_default_max_message_bytes = 512u;
inline constexpr std::size_t k_default_max_line_bytes = 2048u;
inline constexpr std::size_t k_max_color_stops = 16u;

} // namespace lcf::log::config
