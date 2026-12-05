# log

[English](README.md) | [简体中文](README.zh-CN.md)

独立的 C++23 编译型日志库（命名空间 `lcf::log`，CMake 目标 `LCFLog::log`），零第三方运行时依赖（不依赖 `fmt`），代码风格、PMR 存储模型与生命周期契约对齐 `lcf::async`。

## 架构与核心特性

* **纯 C++23 零 `fmt`**：基于 `<format>`（编译期格式串检查 + `std::vformat_to` 定界格式化）、`<source_location>`、`<expected>` 与 `<memory_resource>`。
* **极薄公共头文件**：`include/log/` 不暴露系统头文件、`<fstream>`、`<filesystem>`、`<mutex>` 或 `<thread>`，支持静态库与 `BUILD_SHARED_LIBS=ON` 动态库构建。
* **通过 `LogOptions` 全局配置**：在 `main()` 中通过 `lcf::log::configure(std::move(options))` 统一配置级别、主题、Section 布局、固定 PMR 内存资源、Sink、分发模式与唤醒目标，其他所有 `.cpp` 编译单元直接调用 `lcf::log::info(...)` 即全 App 生效。
* **除消息正文外每个 Section 均可选，格式/颜色/顺序均可配置**：通过 `FormatOptions` / `SectionOptions` 自由启停并定制 `eTimestamp`、`eThreadId`、`eLoggerName`、`eLevel`、`eSourceLocation`、`eLiteral` 的顺序、格式串、分隔符及独立单色/渐变/随级别配色；`eMessage` 为必选核心内容不可关闭。默认布局将定宽元信息置于前部、长度不定的 `(file:line)` 置于末尾并通过独立色相区分。
* **编译期空实现裁剪**：低于 `LCF_LOG_ACTIVE_LEVEL` 的日志接口（如 Release/`NDEBUG` 模式下的 `log::trace` 与 `log::debug`）直接编译为空函数（保留编译期格式串校验，不捕获 `source_location`，无运行时开销）；可通过 CMake `-DLCF_LOG_ACTIVE_LEVEL=DEBUG` 或宏覆盖。
* **固定 `std::pmr::memory_resource` 运行时（零隐式堆分配）**：`LogOptions` 通过 move 传入构造，无需关注配置期内存管理；同时提供 `options.getStorageRequirements()`（对齐 `lcf::async::StorageRequirements`）精确计算持久化 `Logger` 与内置 Sink 所需字节数。配合 `std::pmr::monotonic_buffer_resource(..., std::pmr::null_memory_resource())` 可在稳态日志记录、格式化与队列批处理阶段实现零隐式堆分配。
* **类 `spdlog` 核心接口 + 模板值参数配色（单色与渐变）**：核心接口保持 `trace`/`debug`/`info`/`warn`/`error`/`critical`，通过非类型模板参数按需指定预定义单色、十六进制字面量单色或渐变色板：
  * `lcf::log::info<lcf::log::green>(...)`（预定义命名单色）
  * `lcf::log::info<"#3eb498">(...)` / `lcf::log::info<"#3eb">(...)` / `lcf::log::info<0x3eb498>(...)`（编译期解析十六进制单色）
  * `lcf::log::trace<lcf::log::rainbow>(...)` / `lcf::log::info<lcf::log::accent>(...)`
  * `lcf::log::warn<lcf::log::presets::k_rose_ice>(...)`
* **独立颜色预设目录**：纯 `constexpr` 命名单色（`green`、`red`、`cyan`、`mint` 等）与渐变色板存放在 `include/log/presets/`（`k_prism_rainbow`、`k_violet_cyan`、`k_rose_ice`、`k_amber_coral`、`k_coral_crimson`、`make_neon_prism_theme()`）。
* **不自建线程，自然接入 App 线程 / `lcf::async` Service**：库内不声明任何 `std::thread`。在 `DispatchMode::eQueued` 模式下，生产者写入固定内存环形队列并通过 `AnyWakeableRef` 唤醒外部消费者；由 App 自管线程或 `lcf::async` 事件循环通过 `drive_one()` / `drive_batch()` / `drain_all()` / `can_wait()` / `request_stop()` 驱动消费。
* **跨平台后端**：OS 相关逻辑集中在 `src/platform/`，已实现 `platform_win32.cpp`（Windows）、`platform_linux.cpp`（Linux）与 `platform_macos.cpp`（macOS）。

## 构建与运行

```powershell
cmake --preset gcc
cmake --build build/gcc --config Debug
.\build\gcc\tests\sandbox\Debug\log_sandbox.exe
```

运行 Debug 与 Release 验证及 Sandbox 测试：

```powershell
cmake --build build/gcc --config Debug --target log_verify_run
ctest --test-dir build/gcc -C Debug --output-on-failure

cmake --build build/gcc --config Release --target log log_sandbox log_verify_run
ctest --test-dir build/gcc -C Release --output-on-failure
```

## 快速示例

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
        .setConsole(lcf::log::ConsoleSinkOptions {}.setShowSourceLocation(true));

    // 可选：根据 options 计算精确字节数，用固定 PMR 缓冲区运行持久化 Logger
    const auto req = options.getStorageRequirements();
    std::vector<std::byte> storage(req.m_size_in_bytes + req.m_alignment);
    std::pmr::monotonic_buffer_resource pool {
        storage.data(), storage.size(), std::pmr::null_memory_resource()};
    options.setMemoryResource(pool);

    lcf::log::LogGuard guard; // 析构先于 pool，确保先释放持久化 Logger
    if (const auto ec = lcf::log::configure(std::move(options))) {
        lcf::log::error("Failed to configure log: {}", ec.message());
        return 1;
    }

    lcf::log::debug("Release 模式下自动裁剪为空实现");
    lcf::log::info("loaded profile \"{}\" in {}ms", "neon-prism", 12);
    lcf::log::info<lcf::log::green>("预定义单色 green");
    lcf::log::info<"#3eb498">("编译期十六进制单色 #3eb498");
    lcf::log::info<lcf::log::rainbow>("rainbow banner");
    lcf::log::info<lcf::log::presets::k_rose_ice>("rose-ice gradient");
}
```
