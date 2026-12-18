#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

#include "nanodb/command_dispatcher.hpp"
#include "nanodb/nanodb.hpp"
#include "nanodb/tcp_server.hpp"

namespace {
std::atomic<bool> g_stop_requested{false};

void handleSignal(int) {
    g_stop_requested.store(true, std::memory_order_release);
}

void printUsage(const char* prog) {
    std::cout << "Usage: " << prog << " [--port <port>] [--max-clients <n>]\n"
              << "  --port <port>         TCP port to listen on (default: 8080)\n"
              << "  --max-clients <n>     Max concurrent client connections (default: 16)\n";
}
}  // namespace

int main(int argc, char* argv[]) {
    uint16_t port = 8080;
    size_t max_clients = 16;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            printUsage(argv[0]);
            return 0;
        } else if (arg == "--port" && i + 1 < argc) {
            long p = std::strtol(argv[++i], nullptr, 10);
            if (p < 0 || p > 65535) {
                std::cerr << "Invalid port: " << p << "\n";
                return 1;
            }
            port = static_cast<uint16_t>(p);
        } else if (arg == "--max-clients" && i + 1 < argc) {
            long n = std::strtol(argv[++i], nullptr, 10);
            if (n <= 0 || n > 4096) {
                std::cerr << "Invalid max-clients: " << n << "\n";
                return 1;
            }
            max_clients = static_cast<size_t>(n);
        } else {
            std::cerr << "Unknown or incomplete option: " << arg << "\n";
            printUsage(argv[0]);
            return 1;
        }
    }

    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);

    try {
        NanoDB db;
        CommandDispatcher dispatcher(db);
        TcpServer server(dispatcher, port, max_clients);
        server.start();

        while (!g_stop_requested.load(std::memory_order_acquire)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }

        std::cout << "\nShutting down NanoDB server..." << std::endl;
        server.stop();
    } catch (const std::exception& e) {
        std::cerr << "Server error: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
