#pragma once

#include "metrics.hpp"

#include <string>
#include <string_view>

namespace vash {
struct Reply {
    int status;
    std::string_view type;
    std::string body;
};

Reply route(std::string_view method, std::string_view target, const Metrics& metrics);
}
