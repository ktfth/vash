#pragma once

#include "metrics.hpp"

#include <memory>
#include <string>
#include <string_view>

namespace vash {
inline constexpr std::string_view browser_policy =
    "frame-ancestors 'none'; base-uri 'none'; object-src 'none'; form-action 'none'";

enum class MetricsAccess { deny, allow };

struct Reply {
    int status;
    std::string_view type;
    // Static content lives in the binary. Dynamic replies own a stable snapshot.
    std::string_view body;
    std::unique_ptr<const std::string> snapshot{};
};

Reply route(std::string_view method, std::string_view target, const Metrics& metrics,
            MetricsAccess access = MetricsAccess::deny);
}
