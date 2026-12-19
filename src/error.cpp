#include <log/error.h>

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace lcf::log {

namespace {

constexpr std::array<std::string_view, 7> k_error_messages {{
    "success",
    "queued dispatch requires non-zero queue capacity",
    "message/line buffer size is below the minimum requirement",
    "file sink path must not be empty",
    "failed to open log file",
    "out of memory",
    "unexpected exception",
}};

class LogErrorCategory final : public std::error_category
{
public:
    const char * name() const noexcept override { return "lcf.log"; }
    std::string message(int value) const override
    {
        if (value >= 0 and static_cast<std::size_t>(value) < k_error_messages.size()) {
            return std::string {k_error_messages[static_cast<std::size_t>(value)]};
        }
        return "unknown log error";
    }
};

} // namespace

const std::error_category & error_category() noexcept
{
    static const LogErrorCategory k_category {};
    return k_category;
}

} // namespace lcf::log
