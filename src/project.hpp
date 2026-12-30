#pragma once

#include "router.hpp"
#include <cstddef>
#include <string>

namespace vash {
struct ProjectConfig {
    std::string bind = "127.0.0.1";
    unsigned short port = 8080;
    std::size_t connections = 128;
    bool metrics = true;
};

// Installed once, before starting the I/O loop. Views live for the whole process.
const ProjectConfig& load_project(const std::string& file);
const ProjectConfig* project() noexcept;
Reply asset(std::string_view path);
}
