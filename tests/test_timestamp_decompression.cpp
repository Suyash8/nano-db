#include <cstdint>
#include <gtest/gtest.h>
#include <limits>
#include <vector>

#include "nanodb/bit_reader.hpp"
#include "nanodb/bit_writer.hpp"
#include "nanodb/timestamp_compressor.hpp"
#include "nanodb/timestamp_decompressor.hpp"

namespace {
size_t checkTimestampRoundTrip(const std::vector<int64_t>& timestamps) {
    BitWriter writer;
    TimestampCompressor comp(writer);
    for (int64_t ts : timestamps) comp.addTimestamp(ts);
    writer.flush();

    BitReader reader(writer.getData());
    TimestampDecompressor decomp(reader);
    for (size_t i = 0; i < timestamps.size(); ++i) {
        EXPECT_EQ(decomp.next(), timestamps[i]) << "Mismatch at index " << i;
    }
    return writer.getData().size();
}
}

TEST(TimestampCompressor, RoundTripDecompression) {
    checkTimestampRoundTrip({1000, 1060, 1125, 1120, 1120});
}

TEST(TimestampCompressor, TierBoundaries) {
    // 7-bit: -64..63
    checkTimestampRoundTrip({0, 1000, 1936, 2936});
    checkTimestampRoundTrip({0, 1000, 2063, 3126});
    checkTimestampRoundTrip({0, 1000, 2064, 3128});

    // 9-bit: -256..255
    checkTimestampRoundTrip({0, 1000, 1744, 2488});
    checkTimestampRoundTrip({0, 1000, 2255, 3510});
    checkTimestampRoundTrip({0, 1000, 2256, 3512});

    // 12-bit: -2048..2047
    checkTimestampRoundTrip({0, 3000, 3952, 4904});
    checkTimestampRoundTrip({0, 1000, 4047, 7094});
    checkTimestampRoundTrip({0, 1000, 4048, 7096});
}

TEST(TimestampCompressor, LargeJumpsAndExtremes) {
    int64_t big_jump = 1LL << 35;
    checkTimestampRoundTrip({0, 1000, 1000 + big_jump, 2000 + big_jump});

    checkTimestampRoundTrip({
        0,
        std::numeric_limits<int64_t>::max(),
        std::numeric_limits<int64_t>::min(),
        0,
        -1,
    });
}

TEST(TimestampCompressor, Regular1sSeriesSize) {
    std::vector<int64_t> ts;
    ts.reserve(1000);
    int64_t base = 1000000000000LL;
    for (int i = 0; i < 1000; ++i) ts.push_back(base + i * 1000LL);

    EXPECT_EQ(checkTimestampRoundTrip(ts), 135u);
}
