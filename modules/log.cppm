module;

#include <log/log.h>

export module lcf.log;

export namespace lcf::log {

namespace config {
using lcf::log::config::k_default_logger_name;
using lcf::log::config::k_default_separator;
using lcf::log::config::k_default_level;
using lcf::log::config::k_default_sink_level;
using lcf::log::config::k_default_file_flush_level;
using lcf::log::config::k_default_dispatch_mode;
using lcf::log::config::k_default_overflow_policy;
using lcf::log::config::k_default_queue_capacity;
using lcf::log::config::k_default_batch_capacity;
using lcf::log::config::k_default_max_message_bytes;
using lcf::log::config::k_default_max_line_bytes;
using lcf::log::config::k_max_color_stops;
} // namespace config

inline namespace colors {
using lcf::log::colors::red;
using lcf::log::colors::green;
using lcf::log::colors::blue;
using lcf::log::colors::cyan;
using lcf::log::colors::yellow;
using lcf::log::colors::orange;
using lcf::log::colors::magenta;
using lcf::log::colors::purple;
using lcf::log::colors::pink;
using lcf::log::colors::mint;
using lcf::log::colors::coral;
using lcf::log::colors::amber;
using lcf::log::colors::violet;
using lcf::log::colors::white;
using lcf::log::colors::gray;
} // namespace colors

namespace presets {
using lcf::log::presets::k_prism_rainbow;
using lcf::log::presets::k_violet_cyan;
using lcf::log::presets::k_rose_ice;
using lcf::log::presets::k_slate_muted;
using lcf::log::presets::k_cyan_azure;
using lcf::log::presets::k_amber_coral;
using lcf::log::presets::k_coral_crimson;
using lcf::log::presets::k_magenta_crimson;
using lcf::log::presets::k_coral_mint_cyan;
using lcf::log::presets::make_neon_prism_theme;
} // namespace presets

using lcf::log::errc;
using lcf::log::error_category;
using lcf::log::make_error_code;

using lcf::log::wakeable_c;
using lcf::log::sink_c;
using lcf::log::AnySink;

using lcf::log::Level;
using lcf::log::ColorMode;
using lcf::log::ConsoleTarget;
using lcf::log::TextStyle;
using lcf::log::DispatchMode;
using lcf::log::OverflowPolicy;
using lcf::log::SectionKind;
using lcf::log::SectionColorMode;
using lcf::log::k_loggable_level_count;
using lcf::log::k_level_count;
using lcf::log::k_section_kind_count;
using lcf::log::k_compiled_min_level;
using lcf::log::default_style;
using lcf::log::rainbow;
using lcf::log::accent;
using lcf::log::is_compiled_level;
using lcf::log::level_index;
using lcf::log::section_index;
using lcf::log::level_name;
using lcf::log::level_short_name;

using lcf::log::Rgb;
using lcf::log::rgb;
using lcf::log::ColorStyle;
using lcf::log::Palette;
using lcf::log::StorageRequirements;
using lcf::log::Record;
using lcf::log::FormatLocation;
using lcf::log::ActiveFormatLocation;

using lcf::log::Theme;
using lcf::log::SectionOptions;
using lcf::log::FormatOptions;
using lcf::log::ConsoleSinkOptions;
using lcf::log::FileSinkOptions;
using lcf::log::LogOptions;

using lcf::log::ConsoleSink;
using lcf::log::FileSink;
using lcf::log::CallbackSink;
using lcf::log::make_console_sink;
using lcf::log::make_file_sink;
using lcf::log::make_callback_sink;

using lcf::log::Logger;
using lcf::log::make_logger;
using lcf::log::LogGuard;

namespace utils {
using lcf::log::utils::storage_requirements_of;

using lcf::log::utils::adopt_handle_t;
using lcf::log::utils::retain_handle_t;
using lcf::log::utils::adopt_handle;
using lcf::log::utils::retain_handle;
using lcf::log::utils::handle_c;
using lcf::log::utils::handle_traits;
using lcf::log::utils::handle_traits_c;
using lcf::log::utils::unique_handle_traits;
using lcf::log::utils::unique_handle_traits_c;
using lcf::log::utils::shared_handle_traits;
using lcf::log::utils::shared_handle_traits_c;
using lcf::log::utils::BorrowedHandle;
using lcf::log::utils::UniqueHandle;
using lcf::log::utils::SharedHandle;
using lcf::log::utils::is_borrowed_handle_v;
using lcf::log::utils::is_unique_handle_v;
using lcf::log::utils::is_shared_handle_v;
using lcf::log::utils::handle_wrapper_c;
using lcf::log::utils::owning_handle_wrapper_c;
using lcf::log::utils::operator==;
using lcf::log::utils::operator<=>;
using lcf::log::utils::OutHandleProxy;
using lcf::log::utils::adopt_out_t;
using lcf::log::utils::adopt_out;

using lcf::log::utils::AnyWakeableRef;
using lcf::log::utils::sample_palette;
using lcf::log::utils::apply_gradient_ansi;
using lcf::log::utils::apply_color_ansi;
using lcf::log::utils::format_record_plain;
using lcf::log::utils::format_record_ansi;
} // namespace utils

using lcf::log::configure;
using lcf::log::shutdown;
using lcf::log::is_configured;
using lcf::log::default_logger;
using lcf::log::default_console_sink;
using lcf::log::default_file_sink;
using lcf::log::set_level;
using lcf::log::set_flush_level;
using lcf::log::flush;
using lcf::log::dispatch_queued;
using lcf::log::drain_queued;
using lcf::log::request_stop;
using lcf::log::is_stop_requested;
using lcf::log::is_stopped;
using lcf::log::has_pending;
using lcf::log::get_pending_count;
using lcf::log::get_dropped_count;
using lcf::log::log;
using lcf::log::trace;
using lcf::log::debug;
using lcf::log::info;
using lcf::log::warn;
using lcf::log::error;
using lcf::log::critical;

} // namespace lcf::log
