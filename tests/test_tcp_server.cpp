#include <chrono>
#include <cstring>
#include <gtest/gtest.h>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "nanodb/command_dispatcher.hpp"
#include "nanodb/nanodb.hpp"
#include "nanodb/tcp_server.hpp"

namespace {

class TestClient {
    NanoSocket fd_;
    std::string rx_buf_;

public:
    explicit TestClient(uint16_t port) : fd_(INVALID_SOCKET) {
        fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        if (!NANODB_IS_VALID_SOCKET(fd_)) {
            throw std::runtime_error("client socket() failed");
        }

        struct sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

        if (::connect(fd_, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
            NANODB_CLOSE_SOCKET(fd_);
            fd_ = INVALID_SOCKET;
            throw std::runtime_error("client connect() failed");
        }
    }

    ~TestClient() { close(); }

    TestClient(const TestClient&) = delete;
    TestClient& operator=(const TestClient&) = delete;

    void close() {
        if (NANODB_IS_VALID_SOCKET(fd_)) {
            NANODB_CLOSE_SOCKET(fd_);
            fd_ = INVALID_SOCKET;
        }
    }

    void sendRaw(const std::string& data) {
        size_t sent = 0;
        while (sent < data.size()) {
            auto n = ::send(fd_, data.data() + sent, static_cast<int>(data.size() - sent), 0);
            ASSERT_GT(n, 0);
            sent += static_cast<size_t>(n);
        }
    }

    std::string readLine() {
        while (true) {
            size_t nl = rx_buf_.find('\n');
            if (nl != std::string::npos) {
                std::string line = rx_buf_.substr(0, nl);
                rx_buf_.erase(0, nl + 1);
                return line;
            }
            char buf[512];
            auto n = ::recv(fd_, buf, sizeof(buf), 0);
            if (n <= 0) return "";
            rx_buf_.append(buf, static_cast<size_t>(n));
        }
    }

    bool expectEof() {
        char buf[16];
        auto n = ::recv(fd_, buf, sizeof(buf), 0);
        return n == 0;
    }
};

}  // namespace

TEST(TcpServer, SplitPacketCommandExecutedOnce) {
    NanoDB db;
    CommandDispatcher dispatcher(db);
    TcpServer server(dispatcher, 0, 4, 4096, /*quiet=*/true);
    server.start();

    TestClient client(server.port());
    client.sendRaw("insert ");
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
    client.sendRaw("1000 42.5\n");

    EXPECT_EQ(client.readLine(), "OK");

    client.sendRaw("query 1000 1000\n");
    EXPECT_EQ(client.readLine(), "RESULT 1");
    EXPECT_EQ(client.readLine(), "1000: 42.5");
    EXPECT_EQ(db.getPointCount(), 1u);

    server.stop();
}

TEST(TcpServer, PipelinedCommandsInOnePacketBothExecute) {
    NanoDB db;
    CommandDispatcher dispatcher(db);
    TcpServer server(dispatcher, 0, 4, 4096, /*quiet=*/true);
    server.start();

    TestClient client(server.port());
    client.sendRaw("insert 1000 10.5\ninsert 1060 20.5\nquery 1000 1060\n");

    EXPECT_EQ(client.readLine(), "OK");
    EXPECT_EQ(client.readLine(), "OK");
    EXPECT_EQ(client.readLine(), "RESULT 2");
    EXPECT_EQ(client.readLine(), "1000: 10.5");
    EXPECT_EQ(client.readLine(), "1060: 20.5");

    server.stop();
}

TEST(TcpServer, ErrorCommandsDoNotCrashServer) {
    NanoDB db;
    CommandDispatcher dispatcher(db);
    TcpServer server(dispatcher, 0, 4, 4096, /*quiet=*/true);
    server.start();

    TestClient client(server.port());
    client.sendRaw("load /nonexistent_nanodb_file_xyz.nano\n");
    std::string err1 = client.readLine();
    EXPECT_EQ(err1.rfind("ERR ", 0), 0u);

    client.sendRaw("insert 100 1.0 extra_token\n");
    std::string err2 = client.readLine();
    EXPECT_EQ(err2.rfind("ERR ", 0), 0u);

    client.sendRaw("insert 100 1.0\n");
    EXPECT_EQ(client.readLine(), "OK");

    client.sendRaw("insert 50 2.0\n");
    std::string err3 = client.readLine();
    EXPECT_EQ(err3.rfind("ERR ", 0), 0u);

    // Server must still be alive and healthy
    client.sendRaw("stats\n");
    EXPECT_NE(client.readLine().find("Points: 1"), std::string::npos);

    server.stop();
}

TEST(TcpServer, OversizedRequestRejectedCleanly) {
    NanoDB db;
    CommandDispatcher dispatcher(db);
    TcpServer server(dispatcher, 0, 4, 128, /*quiet=*/true);
    server.start();

    {
        TestClient client(server.port());
        std::string huge(300, 'a');
        huge.push_back('\n');
        client.sendRaw(huge);
        EXPECT_EQ(client.readLine(), "ERR request too large");
    }

    // Subsequent client works cleanly
    TestClient ok_client(server.port());
    ok_client.sendRaw("stats\n");
    EXPECT_NE(ok_client.readLine().find("Blocks: 0"), std::string::npos);

    server.stop();
}

TEST(TcpServer, TwentyConcurrentClientsAllowedAndTwentyFirstRefused) {
    NanoDB db;
    CommandDispatcher dispatcher(db);
    TcpServer server(dispatcher, 0, 20, 4096, /*quiet=*/true);
    server.start();

    std::vector<std::unique_ptr<TestClient>> clients;
    clients.reserve(20);
    for (int i = 0; i < 20; ++i) {
        clients.push_back(std::make_unique<TestClient>(server.port()));
        clients.back()->sendRaw("stats\n");
        std::string line = clients.back()->readLine();
        ASSERT_NE(line.find("Blocks: 0"), std::string::npos) << "Client " << i << " failed";
    }

    // 21st client must be refused with a clear message
    {
        TestClient extra(server.port());
        EXPECT_EQ(extra.readLine(), "ERR max clients reached");
    }

    // Close all 20 clients and confirm a new client is admitted again
    for (auto& c : clients) c->close();
    clients.clear();

    // Give workers a brief moment to observe EOF and release slots
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    TestClient after(server.port());
    after.sendRaw("insert 1000 7.5\n");
    EXPECT_EQ(after.readLine(), "OK");

    server.stop();
}

TEST(TcpServer, QuitClosesConnectionCleanly) {
    NanoDB db;
    CommandDispatcher dispatcher(db);
    TcpServer server(dispatcher, 0, 4, 4096, /*quiet=*/true);
    server.start();

    TestClient client(server.port());
    client.sendRaw("quit\n");
    EXPECT_EQ(client.readLine(), "BYE");
    EXPECT_TRUE(client.expectEof());

    server.stop();
}
