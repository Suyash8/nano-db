#pragma once

#include <atomic>
#include <cerrno>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#define CLOSE_SOCKET(s) closesocket(s)
#define SHUTDOWN_BOTH SD_BOTH
#define IS_VALID_SOCKET(s) ((s) != INVALID_SOCKET)
using SocketFd = SOCKET;
#else
#include <arpa/inet.h>
#include <csignal>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#define CLOSE_SOCKET(s) ::close(s)
#define SHUTDOWN_BOTH SHUT_RDWR
#define IS_VALID_SOCKET(s) ((s) >= 0)
#ifndef INVALID_SOCKET
#define INVALID_SOCKET (-1)
#endif
#ifndef SOCKET_ERROR
#define SOCKET_ERROR (-1)
#endif
using SocketFd = int;
#endif

#include "command_dispatcher.hpp"

class TcpServer {
    struct ClientConn {
        SocketFd fd;
        std::string ip;
        uint16_t port;
    };

    CommandDispatcher& dispatcher_;
    uint16_t requested_port_;
    uint16_t bound_port_;
    size_t max_clients_;
    size_t max_line_bytes_;
    bool quiet_;

    SocketFd server_fd_;
    std::atomic<bool> running_;
    std::atomic<size_t> active_clients_;

    std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    std::queue<ClientConn> pending_queue_;

    std::mutex active_fds_mutex_;
    std::unordered_set<SocketFd> active_fds_;

    std::vector<std::thread> workers_;
    std::thread accept_thread_;

#ifdef _WIN32
    bool wsa_initialized_ = false;
#endif

    static bool sendAll(SocketFd fd, const std::string& data) {
        size_t total = 0;
        const char* ptr = data.data();
        size_t len = data.size();
        int flags = 0;
#ifdef MSG_NOSIGNAL
        flags = MSG_NOSIGNAL;
#endif
        while (total < len) {
            auto sent = ::send(fd, ptr + total, static_cast<int>(len - total), flags);
            if (sent <= 0) {
#ifndef _WIN32
                if (sent < 0 && errno == EINTR) continue;
#endif
                return false;
            }
            total += static_cast<size_t>(sent);
        }
        return true;
    }

    static std::string formatIp(const struct sockaddr_in& addr) {
        char buf[INET_ADDRSTRLEN] = {};
        if (::inet_ntop(AF_INET, &addr.sin_addr, buf, sizeof(buf)) != nullptr) {
            return std::string(buf);
        }
        return "unknown";
    }

    void trackFd(SocketFd fd) {
        std::lock_guard<std::mutex> lock(active_fds_mutex_);
        active_fds_.insert(fd);
    }

    void closeTrackedFd(SocketFd fd) {
        {
            std::lock_guard<std::mutex> lock(active_fds_mutex_);
            active_fds_.erase(fd);
        }
        CLOSE_SOCKET(fd);
    }

    void workerLoop() {
        while (true) {
            ClientConn conn{INVALID_SOCKET, "", 0};
            {
                std::unique_lock<std::mutex> lock(queue_mutex_);
                queue_cv_.wait(lock, [this]() {
                    return !pending_queue_.empty() || !running_;
                });
                if (pending_queue_.empty() && !running_) {
                    return;
                }
                conn = std::move(pending_queue_.front());
                pending_queue_.pop();
            }

            handleClient(conn);
            active_clients_--;
        }
    }

    void handleClient(const ClientConn& conn) {
        trackFd(conn.fd);

        std::string pending;
        char buffer[1024];

        while (running_) {
            auto bytes_read = ::recv(conn.fd, buffer, sizeof(buffer), 0);
            if (bytes_read <= 0) {
#ifndef _WIN32
                if (bytes_read < 0 && errno == EINTR) continue;
#endif
                break;
            }

            pending.append(buffer, static_cast<size_t>(bytes_read));

            bool close_conn = false;
            while (true) {
                size_t nl = pending.find('\n');
                if (nl == std::string::npos) {
                    if (pending.size() > max_line_bytes_) {
                        sendAll(conn.fd, "ERR request too large\n");
                        close_conn = true;
                    }
                    break;
                }

                if (nl > max_line_bytes_) {
                    sendAll(conn.fd, "ERR request too large\n");
                    close_conn = true;
                    break;
                }

                std::string line = pending.substr(0, nl);
                pending.erase(0, nl + 1);
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }

                std::string response = dispatcher_.dispatch(line);
                if (!sendAll(conn.fd, response + "\n")) {
                    close_conn = true;
                    break;
                }

                if (response == "BYE") {
                    close_conn = true;
                    break;
                }
            }

            if (close_conn) break;
        }

        closeTrackedFd(conn.fd);
        if (!quiet_) {
            std::cout << "Connection closed from " << conn.ip << ":" << conn.port << std::endl;
        }
    }

    void acceptLoop() {
        while (running_) {
            struct sockaddr_in client_addr{};
            socklen_t client_len = sizeof(client_addr);

            SocketFd client_fd =
                ::accept(server_fd_, reinterpret_cast<struct sockaddr*>(&client_addr), &client_len);

            if (!IS_VALID_SOCKET(client_fd)) {
                if (!running_) break;
#ifndef _WIN32
                if (errno == EINTR) continue;
#endif
                continue;
            }

            size_t current = active_clients_.load();
            bool admitted = false;
            while (current < max_clients_) {
                if (active_clients_.compare_exchange_weak(current, current + 1)) {
                    admitted = true;
                    break;
                }
            }

            if (!admitted) {
                sendAll(client_fd, "ERR max clients reached\n");
                CLOSE_SOCKET(client_fd);
                continue;
            }

            std::string ip = formatIp(client_addr);
            uint16_t port = ntohs(client_addr.sin_port);
            if (!quiet_) {
                std::cout << "Connection accepted from " << ip << ":" << port << std::endl;
            }

            {
                std::lock_guard<std::mutex> lock(queue_mutex_);
                pending_queue_.push(ClientConn{client_fd, std::move(ip), port});
            }
            queue_cv_.notify_one();
        }
    }

public:
    TcpServer(CommandDispatcher& dispatcher,
              uint16_t port = 8080,
              size_t max_clients = 16,
              size_t max_line_bytes = 4096,
              bool quiet = false)
        : dispatcher_(dispatcher),
          requested_port_(port),
          bound_port_(0),
          max_clients_(max_clients),
          max_line_bytes_(max_line_bytes),
          quiet_(quiet),
          server_fd_(INVALID_SOCKET),
          running_(false),
          active_clients_(0) {
        if (max_clients_ == 0) {
            throw std::invalid_argument("max_clients must be > 0");
        }
        if (max_line_bytes_ == 0) {
            throw std::invalid_argument("max_line_bytes must be > 0");
        }
    }

    ~TcpServer() { stop(); }

    TcpServer(const TcpServer&) = delete;
    TcpServer& operator=(const TcpServer&) = delete;

    void start() {
        if (running_) return;

#ifdef _WIN32
        WSADATA wsaData;
        if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
            throw std::runtime_error("WSAStartup failed");
        }
        wsa_initialized_ = true;
#else
        std::signal(SIGPIPE, SIG_IGN);
#endif

        server_fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        if (!IS_VALID_SOCKET(server_fd_)) {
            throw std::runtime_error("Socket creation failed");
        }

        int opt = 1;
        ::setsockopt(server_fd_, SOL_SOCKET, SO_REUSEADDR,
                     reinterpret_cast<const char*>(&opt), sizeof(opt));

        struct sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = INADDR_ANY;
        address.sin_port = htons(requested_port_);

        if (::bind(server_fd_, reinterpret_cast<struct sockaddr*>(&address), sizeof(address)) ==
            SOCKET_ERROR) {
            CLOSE_SOCKET(server_fd_);
            server_fd_ = INVALID_SOCKET;
            throw std::runtime_error("Bind failed on port " + std::to_string(requested_port_));
        }

        struct sockaddr_in actual{};
        socklen_t actual_len = sizeof(actual);
        if (::getsockname(server_fd_, reinterpret_cast<struct sockaddr*>(&actual), &actual_len) == 0) {
            bound_port_ = ntohs(actual.sin_port);
        } else {
            bound_port_ = requested_port_;
        }

        if (::listen(server_fd_, SOMAXCONN) == SOCKET_ERROR) {
            CLOSE_SOCKET(server_fd_);
            server_fd_ = INVALID_SOCKET;
            throw std::runtime_error("Listen failed");
        }

        running_ = true;

        workers_.reserve(max_clients_);
        for (size_t i = 0; i < max_clients_; ++i) {
            workers_.emplace_back(&TcpServer::workerLoop, this);
        }

        accept_thread_ = std::thread(&TcpServer::acceptLoop, this);

        if (!quiet_) {
            std::cout << "Listening on port " << bound_port_
                      << " (max clients: " << max_clients_ << ")" << std::endl;
        }
    }

    void stop() {
        bool expected = true;
        if (!running_.compare_exchange_strong(expected, false)) {
            return;
        }

        if (IS_VALID_SOCKET(server_fd_)) {
            ::shutdown(server_fd_, SHUTDOWN_BOTH);
        }

        if (accept_thread_.joinable()) {
            accept_thread_.join();
        }

        if (IS_VALID_SOCKET(server_fd_)) {
            CLOSE_SOCKET(server_fd_);
            server_fd_ = INVALID_SOCKET;
        }

        {
            std::lock_guard<std::mutex> lock(active_fds_mutex_);
            for (SocketFd fd : active_fds_) {
                ::shutdown(fd, SHUTDOWN_BOTH);
            }
        }

        {
            std::lock_guard<std::mutex> lock(queue_mutex_);
            while (!pending_queue_.empty()) {
                CLOSE_SOCKET(pending_queue_.front().fd);
                pending_queue_.pop();
                active_clients_--;
            }
        }

        queue_cv_.notify_all();
        for (auto& w : workers_) {
            if (w.joinable()) w.join();
        }
        workers_.clear();

#ifdef _WIN32
        if (wsa_initialized_) {
            WSACleanup();
            wsa_initialized_ = false;
        }
#endif
    }

    uint16_t port() const noexcept { return bound_port_; }
    size_t maxClients() const noexcept { return max_clients_; }
    bool isRunning() const noexcept { return running_.load(); }
};
