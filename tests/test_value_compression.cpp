#include <bit>
#include <cstdint>
#include <gtest/gtest.h>
#include <stdexcept>
#include <vector>

#include "nanodb/bit_reader.hpp"
#include "nanodb/bit_writer.hpp"
#include "nanodb/value_compressor.hpp"
#include "nanodb/value_decompressor.hpp"

namespace {
void expectExactBitwiseRoundTrip(const std::vector<double>& values) {
    BitWriter writer;
    ValueCompressor comp(writer);
    for (double v : values) comp.addValue(v);
    writer.flush();

    BitReader reader(writer.getData());
    ValueDecompressor decomp(reader);
    for (size_t i = 0; i < values.size(); ++i) {
        double got = decomp.next();
        EXPECT_EQ(std::bit_cast<uint64_t>(got), std::bit_cast<uint64_t>(values[i]))
            << "Mismatch at index " << i;
    }
}
}  // namespace

TEST(ValueCompressor, CompressesDuplicateValues) {
    BitWriter writer;
    ValueCompressor val_comp(writer);

    val_comp.addValue(100.50);
    val_comp.addValue(100.50);
    val_comp.addValue(100.50);

    writer.flush();

    EXPECT_EQ(writer.getData().size(), 9u);  // 8 bytes for first value + 1 bit for each subsequent duplicate
}

TEST(ValueCompressor, CompressesChangingValues) {
    BitWriter writer;
    ValueCompressor val_comp(writer);

    val_comp.addValue(1.0);
    val_comp.addValue(1.0001);
    val_comp.addValue(1.0002);

    writer.flush();

    EXPECT_LT(writer.getData().size(), 24u);  // Should be less than 3 full doubles (24 bytes)
}

TEST(ValueCompressor, RoundTrip) {
    std::vector<double> values = {3.14, 3.1415, 3.14159, 2.71828, 2.7182818, 1.61803, 1.6180339};
    expectExactBitwiseRoundTrip(values);
}

TEST(ValueCompressor, RegressionFaultA_Full64BitXorLength) {
    // XOR = 0x8000000000000001 -> leading=0, trailing=0, len=64
    std::vector<double> values = {
        std::bit_cast<double>(uint64_t{0x3ff0000000000000ULL}),
        std::bit_cast<double>(uint64_t{0xbff0000000000001ULL}),
        42.25,
    };
    expectExactBitwiseRoundTrip(values);
}

TEST(ValueCompressor, RegressionFaultB_MoreThan31LeadingZeros) {
    // 2.0 -> 2.0000000000000004 has XOR = 1 -> leading=63
    std::vector<double> values = {
        std::bit_cast<double>(uint64_t{0x3ff0000000000000ULL}),
        std::bit_cast<double>(uint64_t{0x4000000000000000ULL}),
        std::bit_cast<double>(uint64_t{0x4000000000000001ULL}),
        std::bit_cast<double>(uint64_t{0x4000000000000002ULL}),
    };
    expectExactBitwiseRoundTrip(values);
}

TEST(ValueCompressor, RegressionFaultC_AdjacentDoublesFirstTransition) {
    // First transition has 63 leading zeros; encoder & decoder must start with symmetric state
    std::vector<double> values = {
        std::bit_cast<double>(uint64_t{0x3ff0000000000000ULL}),
        std::bit_cast<double>(uint64_t{0x3ff0000000000001ULL}),
        std::bit_cast<double>(uint64_t{0x3ff0000000000002ULL}),
    };
    expectExactBitwiseRoundTrip(values);
}

TEST(ValueDecompressor, RejectsReuseBeforeWindow) {
    BitWriter writer;
    writer.writeBits(std::bit_cast<uint64_t>(1.0), 64);
    writer.writeBits(0b10, 2);  // reuse-window path before any window exists
    writer.flush();

    BitReader reader(writer.getData());
    ValueDecompressor decomp(reader);
    EXPECT_DOUBLE_EQ(decomp.next(), 1.0);
    EXPECT_THROW(decomp.next(), std::runtime_error);
}

TEST(ValueDecompressor, RejectsImpossibleWindow) {
    BitWriter writer;
    writer.writeBits(std::bit_cast<uint64_t>(1.0), 64);
    writer.writeBits(0b11, 2);   // new window
    writer.writeBits(50, 6);     // leading = 50
    writer.writeBits(20, 6);     // len = 20 -> leading + len = 70 > 64
    writer.flush();

    BitReader reader(writer.getData());
    ValueDecompressor decomp(reader);
    EXPECT_DOUBLE_EQ(decomp.next(), 1.0);
    EXPECT_THROW(decomp.next(), std::runtime_error);
}
