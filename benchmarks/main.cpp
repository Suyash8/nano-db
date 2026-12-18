#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <random>
#include <string>
#include <vector>

#include "nanodb/nanodb.hpp"

namespace {

enum class Shape { Smooth, Walk, Uniform };

std::string shapeName(Shape s) {
    switch (s) {
        case Shape::Smooth: return "smooth";
        case Shape::Walk: return "walk";
        case Shape::Uniform: return "uniform";
    }
    return "unknown";
}

std::vector<std::pair<int64_t, double>> generateSeries(Shape shape, size_t points, uint64_t seed) {
    std::vector<std::pair<int64_t, double>> series;
    series.reserve(points);

    std::mt19937_64 rng(seed);
    const int64_t base_ts = 1700000000000LL;  // ms epoch

    if (shape == Shape::Smooth) {
        for (size_t i = 0; i < points; ++i) {
            int64_t ts = base_ts + static_cast<int64_t>(i) * 1000LL;
            double val = 100.0 + std::sin(static_cast<double>(i) * 0.01) * 10.0;
            series.emplace_back(ts, val);
        }
    } else if (shape == Shape::Walk) {
        std::normal_distribution<double> step(0.0, 0.5);
        double price = 100.0;
        for (size_t i = 0; i < points; ++i) {
            int64_t ts = base_ts + static_cast<int64_t>(i) * 1000LL;
            price += step(rng);
            series.emplace_back(ts, price);
        }
    } else {
        std::uniform_real_distribution<double> dist(-1e9, 1e9);
        for (size_t i = 0; i < points; ++i) {
            int64_t ts = base_ts + static_cast<int64_t>(i) * 1000LL;
            series.emplace_back(ts, dist(rng));
        }
    }

    return series;
}

double percentile(std::vector<double>& samples, double p) {
    if (samples.empty()) return 0.0;
    std::sort(samples.begin(), samples.end());
    size_t idx = static_cast<size_t>(std::ceil(p * static_cast<double>(samples.size()))) - 1;
    if (idx >= samples.size()) idx = samples.size() - 1;
    return samples[idx];
}

void runBenchmark(Shape shape, size_t points, uint64_t seed, size_t queries, size_t block_size) {
    auto series = generateSeries(shape, points, seed);
    NanoDB db(block_size);

    auto t0 = std::chrono::steady_clock::now();
    for (const auto& [ts, val] : series) {
        db.insert(ts, val);
    }
    auto t1 = std::chrono::steady_clock::now();

    double insert_secs = std::chrono::duration<double>(t1 - t0).count();
    double insert_ops_sec = static_cast<double>(points) / insert_secs;

    size_t compressed_bytes = db.getCompressedBytes();
    double bytes_per_point = static_cast<double>(compressed_bytes) / static_cast<double>(points);
    double compression_ratio = 16.0 / bytes_per_point;

    // Measure 100-point range query latency (p50 / p99 in microseconds)
    std::mt19937_64 qrng(seed ^ 0x9e3779b97f4a7c15ULL);
    size_t window = std::min<size_t>(100, points);
    std::uniform_int_distribution<size_t> start_dist(0, points - window);

    std::vector<double> latencies_us;
    latencies_us.reserve(queries);
    volatile size_t sink = 0;

    for (size_t q = 0; q < queries; ++q) {
        size_t s = start_dist(qrng);
        int64_t ts_start = series[s].first;
        int64_t ts_end = series[s + window - 1].first;

        auto q0 = std::chrono::steady_clock::now();
        auto res = db.query(ts_start, ts_end);
        auto q1 = std::chrono::steady_clock::now();

        sink += res.size();
        latencies_us.push_back(
            std::chrono::duration<double, std::micro>(q1 - q0).count());
    }
    (void)sink;

    double p50_us = percentile(latencies_us, 0.50);
    double p99_us = percentile(latencies_us, 0.99);

    std::cout << std::fixed << std::setprecision(2);
    std::cout << "shape: " << shapeName(shape) << "\n"
              << "  bytes_per_point:    " << bytes_per_point << " B\n"
              << "  compression_ratio:  " << compression_ratio << "x (vs 16 B raw)\n"
              << "  insert_throughput:  " << (insert_ops_sec / 1e6) << "M ops/sec ("
              << static_cast<uint64_t>(insert_ops_sec) << " ops/sec)\n"
              << "  query_100pt_p50:    " << p50_us << " us\n"
              << "  query_100pt_p99:    " << p99_us << " us\n"
              << "  points:             " << db.getPointCount() << "\n"
              << "  blocks:             " << db.getBlockCount() << "\n"
              << "  compressed_bytes:   " << compressed_bytes << " B\n";
}

void printUsage(const char* prog) {
    std::cout << "Usage: " << prog << " [--bench] [--points <N>] [--shape <smooth|walk|uniform|all>] "
              << "[--seed <S>] [--queries <Q>] [--block-size <B>]\n";
}

}  // namespace

int main(int argc, char* argv[]) {
    size_t points = 1000000;
    std::string shape_arg = "all";
    uint64_t seed = 42;
    size_t queries = 1000;
    size_t block_size = 1000;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            printUsage(argv[0]);
            return 0;
        } else if (arg == "--bench") {
            // Explicit benchmark flag supported for CLI clarity
        } else if (arg == "--points" && i + 1 < argc) {
            points = static_cast<size_t>(std::strtoull(argv[++i], nullptr, 10));
        } else if (arg == "--shape" && i + 1 < argc) {
            shape_arg = argv[++i];
        } else if (arg == "--seed" && i + 1 < argc) {
            seed = std::strtoull(argv[++i], nullptr, 10);
        } else if (arg == "--queries" && i + 1 < argc) {
            queries = static_cast<size_t>(std::strtoull(argv[++i], nullptr, 10));
        } else if (arg == "--block-size" && i + 1 < argc) {
            block_size = static_cast<size_t>(std::strtoull(argv[++i], nullptr, 10));
        } else {
            std::cerr << "Unknown or incomplete option: " << arg << "\n";
            printUsage(argv[0]);
            return 1;
        }
    }

    if (points == 0) {
        std::cerr << "--points must be > 0\n";
        return 1;
    }

    if (shape_arg == "smooth") {
        runBenchmark(Shape::Smooth, points, seed, queries, block_size);
    } else if (shape_arg == "walk") {
        runBenchmark(Shape::Walk, points, seed, queries, block_size);
    } else if (shape_arg == "uniform") {
        runBenchmark(Shape::Uniform, points, seed, queries, block_size);
    } else if (shape_arg == "all") {
        runBenchmark(Shape::Smooth, points, seed, queries, block_size);
        runBenchmark(Shape::Walk, points, seed, queries, block_size);
        runBenchmark(Shape::Uniform, points, seed, queries, block_size);
    } else {
        std::cerr << "Invalid --shape: " << shape_arg << " (expected smooth|walk|uniform|all)\n";
        return 1;
    }

    return 0;
}
