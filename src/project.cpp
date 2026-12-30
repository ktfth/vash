#include "project.hpp"
#include "parser.hpp"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

namespace vash {
namespace {
namespace fs = std::filesystem;
struct File {
    std::string_view type;
    std::string data;
};
struct Site {
    ProjectConfig config;
    std::map<std::string, File, std::less<>> files;
};
std::unique_ptr<const Site> site;

void ensure(bool ok, const char* reason) {
    if (!ok) {
        throw std::invalid_argument(reason);
    }
}

std::string read_file(const fs::path& path, std::uintmax_t limit) {
    ensure(fs::is_regular_file(fs::symlink_status(path)), "expected a regular file");
    const auto size = fs::file_size(path);
    ensure(size <= limit, "file exceeds project budget");
    std::ifstream in(path, std::ios::binary);
    std::string data(size, '\0');
    ensure(in.read(data.data(), size) && in.peek() == EOF && !in.bad(), "cannot read project file");
    return data;
}

std::string trim(const std::string& text) {
    const auto start = text.find_first_not_of(" \t\r");
    return start == std::string::npos ? "" : text.substr(start, text.find_last_not_of(" \t\r") - start + 1);
}

std::string quoted(const std::string& s) {
    ensure(s.size() > 2 && s.front() == '"' && s.back() == '"' &&
           s.find_first_of("\\\"\r\n", 1) == s.size() - 1, "expected a plain quoted string");
    return s.substr(1, s.size() - 2);
}

unsigned number(const std::string& s, unsigned max) {
    unsigned value = 0;
    auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    ensure(ec == std::errc{} && end == s.data() + s.size() && value <= max &&
           (s.size() == 1 || s.front() != '0'), "invalid numeric setting");
    return value;
}

// Strict subset of TOML. Fail on misspelled keys instead of silently using defaults.
fs::path parse(const fs::path& path, ProjectConfig& config) {
    std::istringstream input(read_file(path, 8192));
    std::set<std::string> seen;
    std::string line, section, root;
    while (std::getline(input, line)) {
        line = trim(line);
        if (line.empty() || line.front() == '#') {
            continue;
        }
        if (line.front() == '[') {
            ensure(line == "[server]" || line == "[static]" || line == "[metrics]" ||
                   line == "[security]", "unknown section");
            section = line;
            ensure(seen.insert(section).second, "duplicate section");
            continue;
        }
        const auto eq = line.find('=');
        ensure(eq != std::string::npos, "expected key = value");
        const auto key = section + trim(line.substr(0, eq));
        const auto value = trim(line.substr(eq + 1));
        ensure(seen.insert(key).second, "duplicate key");
        if (key == "[server]bind") {
            config.bind = quoted(value);
        } else if (key == "[server]port") {
            config.port = number(value, 65535);
        } else if (key == "[static]root") {
            root = quoted(value);
        } else if (key == "[metrics]enabled") {
            ensure(value == "true" || value == "false", "expected boolean");
            config.metrics = value == "true";
        } else if (key == "[security]max_connections") {
            config.connections = number(value, connection_limit);
            ensure(config.connections != 0, "empty connection limit");
        } else {
            throw std::invalid_argument("unknown configuration key");
        }
    }
    ensure(!root.empty(), "missing static root");
    return path.parent_path() / root;
}

std::string_view mime(const fs::path& path) {
    static const std::map<std::string, std::string_view> types{
        {".html", "text/html; charset=utf-8"}, {".css", "text/css; charset=utf-8"},
        {".js", "text/javascript; charset=utf-8"}, {".json", "application/json"},
        {".svg", "image/svg+xml"}, {".png", "image/png"}, {".ico", "image/x-icon"},
        {".jpg", "image/jpeg"}, {".jpeg", "image/jpeg"}, {".webp", "image/webp"},
        {".woff2", "font/woff2"}, {".txt", "text/plain; charset=utf-8"}};
    const auto it = types.find(path.extension().string());
    ensure(it != types.end(), "unsupported public extension");
    return it->second;
}
}

const ProjectConfig& load_project(const std::string& path) {
    ensure(!site, "project already loaded");
    auto next = std::make_unique<Site>();
    const auto root = parse(path, next->config);
    ensure(fs::is_directory(fs::symlink_status(root)), "expected a public directory");
    std::size_t entries = 0;
    std::uintmax_t remaining = 16 * 1024 * 1024;
    for (fs::recursive_directory_iterator it(root), end; it != end; ++it) {
        const auto& file = it->path();
        const auto name = file.filename().string();
        ensure(++entries <= 1024 && it.depth() <= 8, "too many public entries or directories");
        ensure(!it->is_symlink() && !name.starts_with('.') &&
               name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-")
                   == std::string::npos, "invalid public entry");
        if (it->is_directory()) {
            continue;
        }
        const auto type = mime(file);
        auto data = read_file(file, std::min<std::uintmax_t>(remaining, 4 * 1024 * 1024));
        remaining -= data.size();
        auto url = file.lexically_relative(root).generic_string();
        url.insert(url.begin(), '/');
        next->files.emplace(url, File{type, std::move(data)});
    }
    ensure(next->files.contains("/index.html"), "missing public/index.html");
    site = std::move(next);
    return site->config;
}

const ProjectConfig* project() noexcept {
    return site ? &site->config : nullptr;
}

Reply asset(std::string_view path) {
    const auto found = site->files.find(path == "/" ? "/index.html" : path);
    if (found == site->files.end()) {
        return {404, "text/plain", "not found\n"};
    }
    return {200, found->second.type, found->second.data};
}
}
