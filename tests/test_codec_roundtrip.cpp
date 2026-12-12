#include <bit>
#include <cmath>
#include <cstdint>
#include <gtest/gtest.h>
#include <limits>
#include <random>
#include <vector>

#include "nanodb/bit_reader.hpp"
#include "nanodb/bit_writer.hpp"
#include "nanodb/timestamp_compressor.hpp"
#include "nanodb/timestamp_decompressor.hpp"
#include "nanodb/value_compressor.hpp"
#include "nanodb/value_decompressor.hpp"

namespace {

size_t checkValues(const std::vector<double>& vals) {
    BitWriter w;
    {
        ValueCompressor c(w);
        for (double v : vals) c.addValue(v);
    }
    w.flush();

    BitReader r(w.getData());
    ValueDecompressor d(r);
    for (size_t i = 0; i < vals.size(); ++i) {
        double got = d.next();
        EXPECT_EQ(std::bit_cast<uint64_t>(got), std::bit_cast<uint64_t>(vals[i]))
            << "Value mismatch at index " << i;
    }
    return w.getData().size();
}

size_t checkTimestamps(const std::vector<int64_t>& ts) {
    BitWriter w;
    {
        TimestampCompressor c(w);
        for (int64_t t : ts) c.addTimestamp(t);
    }
    w.flush();

    BitReader r(w.getData());
    TimestampDecompressor d(r);
    for (size_t i = 0; i < ts.size(); ++i) {
        EXPECT_EQ(d.next(), ts[i]) << "Timestamp mismatch at index " << i;
    }
    return w.getData().size();
}

}  // namespace

TEST(CodecRoundTrip, Value_SineAround100) {
    std::vector<double> v;
    v.reserve(2000);
    for (int i = 0; i < 2000; ++i) v.push_back(100.0 + std::sin(i * 0.01) * 10.0);
    size_t bytes = checkValues(v);
    EXPECT_LT(bytes, 2000u * 8u);
}

TEST(CodecRoundTrip, Value_SineCrossingZeroAmp50) {
    std::vector<double> v;
    v.reserve(2000);
    for (int i = 0; i < 2000; ++i) v.push_back(std::sin(i * 0.05) * 50.0);
    checkValues(v);
}

TEST(CodecRoundTrip, Value_UniformRandom1e9) {
    std::mt19937_64 rng(12345);
    std::uniform_real_distribution<double> u(-1e9, 1e9);
    std::vector<double> v;
    v.reserve(1000);
    for (int i = 0; i < 1000; ++i) v.push_back(u(rng));
    checkValues(v);
}

TEST(CodecRoundTrip, Value_NextafterChainFrom1) {
    std::vector<double> v;
    v.reserve(200);
    double x = 1.0;
    for (int i = 0; i < 200; ++i) {
        v.push_back(x);
        x = std::nextafter(x, 2.0);
    }
    size_t bytes = checkValues(v);
    EXPECT_LE(bytes, 250u);
}

TEST(CodecRoundTrip, Value_SignFlipsOddMantissa) {
    std::vector<double> v;
    v.reserve(500);
    for (int i = 0; i < 500; ++i) {
        v.push_back((i % 2 ? -1.0 : 1.0) * (1.0 + (i * 2 + 1) * std::ldexp(1.0, -52)));
    }
    checkValues(v);
}

TEST(CodecRoundTrip, Value_Subnormals) {
    std::vector<double> v;
    v.reserve(300);
    uint64_t b = 1;
    for (int i = 0; i < 300; ++i) {
        v.push_back(std::bit_cast<double>(b));
        b = b * 3 + 1;
        b &= 0x000FFFFFFFFFFFFFULL;
        if (!b) b = 1;
    }
    checkValues(v);
}

TEST(CodecRoundTrip, Value_RandomRawBitPatterns) {
    std::mt19937_64 rng(12345);
    std::vector<double> v;
    v.reserve(5000);
    for (int i = 0; i < 5000; ++i) v.push_back(std::bit_cast<double>(rng()));
    checkValues(v);
}

TEST(CodecRoundTrip, Value_RandomWalkPrices) {
    std::mt19937_64 rng(12345);
    std::normal_distribution<double> n(0.0, 0.5);
    std::vector<double> v;
    v.reserve(5000);
    double p = 100.0;
    for (int i = 0; i < 5000; ++i) {
        p += n(rng);
        v.push_back(p);
    }
    checkValues(v);
}

TEST(CodecRoundTrip, Value_SignedZeros) {
    checkValues({0.0, -0.0, 0.0, -0.0, 1.0, -1.0, 0.0});
}

TEST(CodecRoundTrip, Value_ExtremesAndInf) {
    checkValues({0.0, 1e-320, 1e308, -1e308, std::numeric_limits<double>::infinity(), 0.0});
}

TEST(CodecRoundTrip, Timestamp_MsRegular1s) {
    std::vector<int64_t> t;
    t.reserve(1000);
    int64_t base = 1000000000000LL;
    for (int i = 0; i < 1000; ++i) t.push_back(base + i * 1000LL);
    EXPECT_EQ(checkTimestamps(t), 135u);
}

TEST(CodecRoundTrip, Timestamp_DodPlus64) {
    checkTimestamps({0, 1000, 2064});
}

TEST(CodecRoundTrip, Timestamp_DodPlus63) {
    checkTimestamps({0, 1000, 2063});
}

TEST(CodecRoundTrip, Timestamp_DodPlus256) {
    checkTimestamps({0, 1000, 2256});
}

TEST(CodecRoundTrip, Timestamp_DodPlus2048) {
    checkTimestamps({0, 1000, 4048});
}

TEST(CodecRoundTrip, Timestamp_DodPlus5e6Escape) {
    checkTimestamps({0, 1000, 1000 + 5000000LL});
}

TEST(CodecRoundTrip, Timestamp_NegativeAndZeroDeltas) {
    checkTimestamps({0, 0, -1, 0, 1, 0});
}
