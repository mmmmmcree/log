# log

[English](README.md) | [简体中文](README.zh-CN.md)

Standalone C++23 compiled logging library (`lcf::log`, CMake target `LCFLog::log`) built solely on the C++ standard library with zero third-party runtime dependencies.

## Architecture & Highlights

- **Pure C++23 standard library**: Built on `<format>` (compile-time format verification + bounded `std::vformat_to`), `<source_location>`, `<expected>`, and `<memory_resource>`.
- **Thin public headers**: `include/log/` keeps OS headers, `<fstream>`, `<filesystem>`, `<mutex>`, and `<thread>` strictly out of consumer translation units. Supports both static and `BUILD_SHARED_LIBS=ON` shared builds.
- **Process-wide `LogOptions` configuration**: Configure sinks, level, theme, section layout, fixed PMR resource, dispatch mode, and wake target once in `main()` via `lcf::log::configure(options)`; every other `.cpp` translation unit simply calls `lcf::log::trace/debug/info/warn/error/critical`.
- **Configurable optional sections (order, format, per-section color)**: Every section except `eMessage` (`eTimestamp`, `eThreadId`, `eLoggerName`, `eLevel`, `eSourceLocation`, `eLiteral`) is optional and fully customizable in `FormatOptions` / `SectionOptions`. By default, fixed-width metadata comes first and variable-length `(file:line)` sits at the end with its own distinct color.
- **Compile-time no-op elimination**: Levels strictly below `LCF_LOG_ACTIVE_LEVEL` compile to empty `constexpr` functions (still verifying format strings at compile time while skipping `source_location` capture and runtime calls). Defaults to `TRACE` in Debug and `INFO` in Release (`NDEBUG`), so `log::trace` and `log::debug` compile out in Release; override via CMake `-DLCF_LOG_ACTIVE_LEVEL=DEBUG` or macro.
- **Fixed `std::pmr::memory_resource` runtime (zero implicit heap allocations)**: Query exact backing storage needs via `lcf::log::storage_requirements_of<lcf::log::Logger>(options)`. The persistent `Logger` and built-in sinks pre-allocate all slabs, ring buffers, and formatting scratch buffers once from the provided `std::pmr::memory_resource` (works cleanly with `std::pmr::monotonic_buffer_resource(..., std::pmr::null_memory_resource())`).
- **Concise core API with NTTP color styles**: Keep the call surface minimal (`trace`, `debug`, `info`, `warn`, `error`, `critical`) and opt into solid colors or gradients via non-type template arguments (`info<lcf::log::green>(...)`, `info<0x3eb498>(...)`, `info<lcf::log::rainbow>(...)`, `info<lcf::log::accent>(...)`, `warn<lcf::log::presets::k_rose_ice>(...)`).
- **Color & theme presets**: Pure `constexpr` named solid colors (`lcf::log::green`, `red`, `cyan`, `mint`, ...) and gradient stop tables live under `include/log/presets/` (`k_prism_rainbow`, `k_violet_cyan`, `k_rose_ice`, `k_amber_coral`, `k_coral_crimson`, `make_neon_prism_theme()`).
- **Zero internal threads (externally driven queued mode)**: `lcf::log` never owns or spawns a `std::thread`. In `DispatchMode::eQueued`, producers enqueue into a bounded ring buffer and notify a borrowed `AnyWakeableRef`; the host thread or event loop dispatches records via `dispatch_queued(max_count)` / `drain_queued()` together with `has_pending()` / `request_stop()` / `is_stopped()`.
- **Cross-platform backends**: OS primitives are isolated in `src/platform/{win32,linux,macos}/` with `win32/platform_win32.cpp` (Windows), `linux/platform_linux.cpp` (Linux), and `macos/platform_macos.cpp` (macOS).

## Build & Run

```powershell
cmake --preset clang
cmake --build --preset clang-debug --target log_examples log_sandbox
.\build\clang\examples\basic\Debug\log_example_basic.exe
.\build\clang\examples\queued_app\Debug\log_example_queued_app.exe
.\build\clang\sandbox\Debug\log_sandbox.exe
```

Run verification tests (Debug and Release):

```powershell
ctest --preset clang-debug --output-on-failure
ctest --preset clang-release --output-on-failure
```

## Quick Example

```cpp
#include <log/log.h>
#include <memory_resource>
#include <vector>

int main()
{
    auto theme = lcf::log::presets::make_neon_prism_theme();
    theme.setRainbowQuotedStrings(true);

    lcf::log::LogOptions options;
    options.setLoggerName("my_app")
        .setLevel(lcf::log::Level::eTrace)
        .setTheme(theme)
        .setConsoleOptions(lcf::log::ConsoleSinkOptions {}
            .setSectionEnabled(lcf::log::SectionKind::eSourceLocation, true));

    // Optional: back persistent Logger storage with a fixed PMR buffer.
    const auto requirements = lcf::log::storage_requirements_of<lcf::log::Logger>(options);
    std::vector<std::byte> storage(requirements.getSizeBytes() + requirements.getAlignment());
    std::pmr::monotonic_buffer_resource pool {storage.data(), storage.size(), std::pmr::null_memory_resource()};
    options.setMemoryResource(pool);

    auto expected_guard = lcf::log::configure(options); // shuts down before pool is destroyed
    if (not expected_guard) {
        lcf::log::error("Failed to configure log: {}", expected_guard.error().message());
        return 1;
    }

    lcf::log::debug("compiled out to a no-op in Release builds");
    lcf::log::info("loaded profile \"{}\" in {}ms", "neon-prism", 12);
    lcf::log::info<lcf::log::green>("named solid green");
    lcf::log::info<0x3eb498>("compile-time hex color 0x3eb498");
    lcf::log::info<lcf::log::rainbow>("rainbow banner");
    lcf::log::info<lcf::log::presets::k_rose_ice>("rose-ice gradient");
}
```
