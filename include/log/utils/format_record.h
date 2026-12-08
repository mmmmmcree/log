#pragma once

#include <log/Theme.h>
#include <log/config/macros.h>
#include <log/declarations/structs.h>
#include <log/export.h>
#include <log/options.h>

#include <string>

LCF_LOG_EXPORT
namespace lcf::log {

[[nodiscard]] LCF_LOG_API std::string format_record_plain(const Record & record, const FormatOptions & options = {});
[[nodiscard]] LCF_LOG_API std::string format_record_ansi(const Record & record, const FormatOptions & options = {}, const Theme & theme = Theme::make_default());

} // namespace lcf::log
