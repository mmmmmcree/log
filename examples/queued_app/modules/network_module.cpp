#include "network_module.h"

#include <log/log.h>

#include <algorithm>
#include <ranges>

namespace demo {

namespace llog = lcf::log;
namespace stdr = std::ranges;
namespace stdv = std::views;

void start_network_service()
{
    llog::debug("binding socket on \"0.0.0.0:8443\" (TLS 1.3)");
    llog::info("network service ready - peer discovery \"enabled\" ({}ms)", 9);
    llog::warn("peer \"edge-node-03\" latency elevated ({}ms)", 214);
    llog::error("handshake failed for \"192.168.1.42:9000\" (attempt {}/{})", 3, 3);
    llog::info<llog::presets::k_rose_ice>("Rose-Ice gradient banner from network_module.cpp translation unit");
}

void emit_network_burst(int count)
{
    stdr::for_each(stdv::iota(1, count + 1), [count](int batch_index) {
        if (batch_index == count) {
            llog::info<llog::rainbow>("network burst {}/{} completed on \"eth0\" (rainbow marker)", batch_index, count);
        } else {
            llog::info("network packet batch {}/{} forwarded to \"gateway-a\"", batch_index, count);
        }
    });
}

} // namespace demo
