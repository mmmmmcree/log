#pragma once

#include <log/Theme.h>
#include <log/config/macros.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/export.h>
#include <log/options.h>

#include <atomic>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <memory_resource>
#include <system_error>

LCF_LOG_EXPORT
namespace lcf::log {

class Sink
{
public:
    LCF_LOG_API virtual ~Sink();
    Sink(const Sink &) = delete;
    Sink(Sink &&) = delete;
    Sink & operator=(const Sink &) = delete;
    Sink & operator=(Sink &&) = delete;
public:
    virtual void write(const Record & record) = 0;
    virtual void flush() = 0;
    LCF_LOG_API void setLevel(Level level) noexcept;
public:
    LCF_LOG_API Level getLevel() const noexcept;
    LCF_LOG_API bool shouldLog(Level level) const noexcept;
protected:
    Sink() noexcept = default;
private:
    std::atomic<std::uint8_t> m_min_level {static_cast<std::uint8_t>(Level::eTrace)};
};

class ConsoleSink : public Sink
{
public:
    ~ConsoleSink() override = default;
public:
    virtual void setTheme(Theme theme) = 0;
    virtual Theme getTheme() const = 0;
    virtual void setFormat(FormatOptions format) = 0;
    virtual FormatOptions getFormat() const = 0;
    virtual void setColorMode(ColorMode mode) = 0;
    virtual ColorMode getColorMode() const noexcept = 0;
    virtual bool isColorEnabled() const noexcept = 0;
};

LCF_LOG_API std::shared_ptr<ConsoleSink> make_console_sink(
    ConsoleSinkOptions options = {},
    std::pmr::memory_resource * resource_p = nullptr);

LCF_LOG_API std::expected<std::shared_ptr<Sink>, std::error_code> try_make_file_sink(
    FileSinkOptions options,
    std::pmr::memory_resource * resource_p = nullptr);

LCF_LOG_API std::shared_ptr<Sink> make_callback_sink(
    std::function<void(const Record &)> callback,
    std::pmr::memory_resource * resource_p = nullptr);

} // namespace lcf::log
