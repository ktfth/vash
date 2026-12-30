#include "conn.hpp"
#include "parser.hpp"
#include "project.hpp"

#include <boost/asio/as_tuple.hpp>
#include <boost/asio/co_spawn.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/signal_set.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/asio/use_awaitable.hpp>

#include <charconv>
#include <csignal>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace vash {
namespace {
struct Options {
    net::ip::address address = net::ip::address_v4::loopback();
    unsigned short port = 8080;
    std::optional<unsigned short> tls_port;
    std::string cert;
    std::string key;
    bool check = false;
};

unsigned short port_number(std::string_view value) {
    unsigned short port = 0;
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), port);
    if (error != std::errc{} || end != value.data() + value.size()) {
        throw std::invalid_argument("invalid port");
    }
    return port;
}

Options options(int argc, char** argv) {
    Options result;
    if (argc == 3 && (std::string_view(argv[1]) == "--config" || std::string_view(argv[1]) == "--check")) {
        const auto cfg = load_project(argv[2]);
        result.address = net::ip::make_address(cfg.bind);
        result.port = cfg.port;
        result.check = std::string_view(argv[1]) == "--check";
        return result;
    }
    for (int arg = 1; arg < argc; arg += 2) {
        if (arg + 1 >= argc) {
            throw std::invalid_argument("missing option value");
        }
        const std::string_view name(argv[arg]);
        const std::string value(argv[arg + 1]);
        if (name == "--bind") {
            result.address = net::ip::make_address(value);
        } else if (name == "--port") {
            result.port = port_number(value);
        } else if (name == "--tls-port") {
            result.tls_port = port_number(value);
        } else if (name == "--cert") {
            result.cert = value;
        } else if (name == "--key") {
            result.key = value;
        } else {
            throw std::invalid_argument("unknown option");
        }
    }
    if (result.tls_port ? (result.cert.empty() || result.key.empty())
                        : (!result.cert.empty() || !result.key.empty())) {
        throw std::invalid_argument("use --tls-port, --cert and --key together");
    }
    return result;
}

struct Admission {
    Metrics& metrics;
    ~Admission() { --metrics.connections; }
};

net::awaitable<void> accept(tcp::acceptor& listener, Metrics& metrics, ssl::context* context) {
    net::steady_timer retry(listener.get_executor());
    const auto limit = project() ? project()->connections : connection_limit;
    for (;;) {
        auto [error, socket] = co_await listener.async_accept(net::as_tuple(net::use_awaitable));
        if (error == net::error::operation_aborted) {
            co_return;
        }
        if (error) {
            retry.expires_after(std::chrono::milliseconds(100));
            co_await retry.async_wait(net::use_awaitable);
            continue;
        }
        if (metrics.connections >= limit) {
            ++metrics.refused;
            continue;
        }
        socket.set_option(tcp::no_delay(true), error);
        if (error) {
            continue;
        }
        ++metrics.accepted;
        ++metrics.connections;
        net::co_spawn(listener.get_executor(),
                      context ? tls_connection(std::move(socket), metrics, *context)
                              : plain_connection(std::move(socket), metrics),
                      [guard = std::make_unique<Admission>(metrics)](std::exception_ptr) {});
    }
}

int run(const Options& config) {
    if (config.check) {
        std::cout << "{\"event\":\"validated\"}\n";
        return 0;
    }
    Metrics metrics;
    std::optional<ssl::context> tls;
    if (config.tls_port) {
        configure_tls(tls.emplace(ssl::context::tls_server), config.cert, config.key);
    }
    net::io_context io(1);
    tcp::acceptor plain(io, {config.address, config.port});
    std::optional<tcp::acceptor> encrypted;
    if (config.tls_port) {
        encrypted.emplace(io, tcp::endpoint(config.address, *config.tls_port));
    }
    net::signal_set signals(io, SIGINT, SIGTERM);
    signals.async_wait([&](const boost::system::error_code& ec, int) {
        if (!ec) {
            io.stop();
        }
    });
    const auto accept_stopped = [&](std::exception_ptr error) {
        if (error) {
            std::rethrow_exception(error);
        }
    };
    net::co_spawn(io, accept(plain, metrics, nullptr), accept_stopped);
    if (encrypted) {
        net::co_spawn(io, accept(*encrypted, metrics, &*tls), accept_stopped);
    }
    std::cout << "{\"event\":\"listening\",\"port\":" << plain.local_endpoint().port()
              << ",\"tls_port\":" << (encrypted ? encrypted->local_endpoint().port() : 0)
              << "}" << std::endl;
    io.run();
    std::cout << "{\"event\":\"stopped\",\"connections_accepted\":" << metrics.accepted
              << ",\"connections_refused\":" << metrics.refused
              << ",\"requests_rejected\":" << metrics.rejected << "}" << std::endl;
    return 0;
}
}
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << "vash --config FILE | --check FILE\n"
                     "vash [--bind ADDRESS] [--port PORT] "
                     "[--tls-port PORT --cert FILE --key FILE]\n";
        return 0;
    }
    try {
        return vash::run(vash::options(argc, argv));
    } catch (const std::exception& error) {
        std::cout << "{\"event\":\"fatal\"}" << std::endl;
        std::cerr << error.what() << '\n';
        return 1;
    }
}
