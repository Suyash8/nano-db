#include <atomic>
#include <cstdint>
#include <filesystem>
#include <gtest/gtest.h>
#include <stdexcept>
#include <thread>
#include <vector>

#include "nanodb/nanodb.hpp"

namespace {

void runConcurrentReadersAndWriters(int num_writers, int num_readers, int inserts_per_writer) {
    NanoDB db(32);
    db.insert(0, 0.0);

    std::atomic<int64_t> next_ts{1};
    std::atomic<size_t> successful_inserts{0};
    std::atomic<bool> done{false};

    std::vector<std::thread> readers;
    readers.reserve(num_readers);
    for (int r = 0; r < num_readers; ++r) {
        readers.emplace_back([&]() {
            while (!done.load(std::memory_order_acquire)) {
                auto res = db.query(0, 1000000);
                ASSERT_FALSE(res.empty());
                for (size_t i = 0; i < res.size(); ++i) {
                    EXPECT_DOUBLE_EQ(res[i].second, static_cast<double>(res[i].first) * 1.5);
                    if (i > 0) {
                        EXPECT_GE(res[i].first, res[i - 1].first);
                    }
                }
                std::this_thread::yield();
            }
        });
    }

    std::vector<std::thread> writers;
    writers.reserve(num_writers);
    for (int w = 0; w < num_writers; ++w) {
        writers.emplace_back([&]() {
            for (int i = 0; i < inserts_per_writer; ++i) {
                int64_t ts = next_ts.fetch_add(1, std::memory_order_relaxed);
                try {
                    db.insert(ts, static_cast<double>(ts) * 1.5);
                    successful_inserts.fetch_add(1, std::memory_order_relaxed);
                } catch (const std::invalid_argument&) {
                    // Another writer with a higher timestamp acquired rw_lock_ first;
                    // expected under our strict monotonic timestamp policy.
                }
            }
        });
    }

    for (auto& w : writers) w.join();
    done.store(true, std::memory_order_release);
    for (auto& r : readers) r.join();

    EXPECT_GT(successful_inserts.load(), 0u);
    EXPECT_EQ(db.getPointCount(), 1u + successful_inserts.load());
}

}  // namespace

TEST(NanoDBConcurrency, FourWritersFourReaders) {
    runConcurrentReadersAndWriters(4, 4, 100);
}

TEST(NanoDBConcurrency, SixteenWritersFourReaders) {
    runConcurrentReadersAndWriters(16, 4, 50);
}

TEST(NanoDBConcurrency, SingleWriterConcurrentReadersAndSaves) {
    NanoDB db(128);
    const int total_points = 2000;
    std::atomic<bool> done{false};

    auto save_path = (std::filesystem::temp_directory_path() / "nanodb_tsan_save.nano").string();
    std::filesystem::remove(save_path);

    std::vector<std::thread> readers;
    for (int r = 0; r < 4; ++r) {
        readers.emplace_back([&]() {
            while (!done.load(std::memory_order_acquire)) {
                auto res = db.query(0, total_points);
                for (size_t i = 0; i < res.size(); ++i) {
                    EXPECT_EQ(res[i].first, static_cast<int64_t>(i));
                    EXPECT_DOUBLE_EQ(res[i].second, static_cast<double>(i) * 2.0);
                }
            }
        });
    }

    std::thread saver([&]() {
        for (int i = 0; i < 10; ++i) {
            db.save(save_path);
        }
    });

    for (int i = 0; i < total_points; ++i) {
        db.insert(i, static_cast<double>(i) * 2.0);
    }
    done.store(true, std::memory_order_release);

    saver.join();
    for (auto& r : readers) r.join();
    std::filesystem::remove(save_path);

    EXPECT_EQ(db.getPointCount(), static_cast<size_t>(total_points));
}
