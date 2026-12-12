#include <cstdint>
#include <gtest/gtest.h>
#include <limits>
#include <vector>

#include "nanodb/bit_reader.hpp"
#include "nanodb/bit_writer.hpp"
#include "nanodb/timestamp_compressor.hpp"
#include "nanodb/timestamp_decompressor.hpp"

namespace {
size_t expectTimestampRoundTrip(const std::vector<int64_t>& timestamps) {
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
}  // namespace

TEST(TimestampCompressor, RoundTripDecompression) {
    expectTimestampRoundTrip({1000, 1060, 1125, 1120, 1120});
}

TEST(TimestampCompressor, TierBoundariesExact) {
    // 7-bit boundaries: -64, +63, +64 (escalates to 9-bit)
    expectTimestampRoundTrip({0, 1000, 1936, 2936});  // dod = -64
    expectTimestampRoundTrip({0, 1000, 2063, 3126});  // dod = +63
    expectTimestampRoundTrip({0, 1000, 2064, 3128});  // dod = +64

    // 9-bit boundaries: -256, +255, +256 (escalates to 12-bit)
    expectTimestampRoundTrip({0, 1000, 1744, 2488});  // dod = -256
    expectTimestampRoundTrip({0, 1000, 2255, 3510});  // dod = +255
    expectTimestampRoundTrip({0, 1000, 2256, 3512});  // dod = +256

    // 12-bit boundaries: -2048, +2047, +2048 (escalates to 64-bit escape)
    expectTimestampRoundTrip({0, 3000, 3952, 4904});  // dod = -2048
    expectTimestampRoundTrip({0, 1000, 4047, 7094});  // dod = +2047
    expectTimestampRoundTrip({0, 1000, 4048, 7096});  // dod = +2048
}

TEST(TimestampCompressor, EscapeBeyond32BitsAndExtremes) {
    // Jump beyond 2^31 ms (~24.8 days)
    const int64_t big_jump = 1LL << 35;
    expectTimestampRoundTrip({0, 1000, 1000 + big_jump, 2000 + big_jump});

    // Extreme int64 values (must not trigger signed overflow UB)
    expectTimestampRoundTrip({
        0,
        std::numeric_limits<int64_t>::max(),
        std::numeric_limits<int64_t>::min(),
        0,
        -1,
    });
}

TEST(TimestampCompressor, Regular1sSeriesSizeUnchanged) {
    std::vector<int64_t> ts;
    ts.reserve(1000);
    int64_t base = 1000000000000LL;
    for (int i = 0; i < 1000; ++i) ts.push_back(base + i * 1000LL);

    size_t encoded_bytes = expectTimestampRoundTrip(ts);
    EXPECT_EQ(encoded_bytes, 135u);
}
