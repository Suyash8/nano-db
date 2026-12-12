#include <cstdint>
#include <gtest/gtest.h>
#include <vector>

#include "nanodb/time_series_block.hpp"

TEST(TimeSeriesBlock, StoresDataAndTracksMetadata) {
    TimeSeriesBlock block;

    block.append(1000, 10.5);
    block.append(1060, 10.6);
    block.append(1120, 10.7);

    ASSERT_EQ(block.getStartTime(), 1000);
    ASSERT_EQ(block.getEndTime(), 1120);
    ASSERT_EQ(block.getCount(), 3u);
    ASSERT_NEAR(block.getSize(), 33, 4);

    block.close();
    ASSERT_NO_THROW(block.getData());
}

TEST(TimeSeriesBlock, CanReadBackData) {
    TimeSeriesBlock block;

    block.append(1000, 10.0);
    block.append(1060, 11.0);
    block.append(1120, 12.0);

    auto it = block.getIterator();

    int64_t ts = 0;
    double val = 0.0;

    ASSERT_TRUE(it.next(ts, val));
    EXPECT_EQ(ts, 1000);
    EXPECT_DOUBLE_EQ(val, 10.0);

    ASSERT_TRUE(it.next(ts, val));
    EXPECT_EQ(ts, 1060);
    EXPECT_DOUBLE_EQ(val, 11.0);

    ASSERT_TRUE(it.next(ts, val));
    EXPECT_EQ(ts, 1120);
    EXPECT_DOUBLE_EQ(val, 12.0);

    ASSERT_FALSE(it.next(ts, val));
}

TEST(TimeSeriesBlock, GetIteratorDoesNotCorruptSubsequentAppends) {
    TimeSeriesBlock block;

    block.append(1000, 10.5);
    block.append(1060, 10.6);

    // Mid-block read must not flush padding bits into the live bitstream
    {
        auto it = block.getIterator();
        int64_t ts = 0;
        double val = 0.0;
        ASSERT_TRUE(it.next(ts, val));
        EXPECT_DOUBLE_EQ(val, 10.5);
        ASSERT_TRUE(it.next(ts, val));
        EXPECT_DOUBLE_EQ(val, 10.6);
        ASSERT_FALSE(it.next(ts, val));
    }

    block.append(1120, 10.7);
    block.append(1180, 10.8);

    auto it = block.getIterator();
    int64_t ts = 0;
    double val = 0.0;

    ASSERT_TRUE(it.next(ts, val));
    EXPECT_EQ(ts, 1000);
    EXPECT_DOUBLE_EQ(val, 10.5);

    ASSERT_TRUE(it.next(ts, val));
    EXPECT_EQ(ts, 1060);
    EXPECT_DOUBLE_EQ(val, 10.6);

    ASSERT_TRUE(it.next(ts, val));
    EXPECT_EQ(ts, 1120);
    EXPECT_DOUBLE_EQ(val, 10.7);

    ASSERT_TRUE(it.next(ts, val));
    EXPECT_EQ(ts, 1180);
    EXPECT_DOUBLE_EQ(val, 10.8);

    ASSERT_FALSE(it.next(ts, val));
}

TEST(TimeSeriesBlock, CopyAndMoveAcrossVectorReallocationSafe) {
    std::vector<TimeSeriesBlock> blocks;
    blocks.emplace_back();
    blocks[0].append(1000, 1.25);

    // Force multiple reallocations so block 0 is moved/copied across buffers
    for (int i = 0; i < 16; ++i) blocks.emplace_back();

    // Appending to block 0 must write into its own BitWriter, not freed memory
    blocks[0].append(1060, 2.50);
    blocks[0].append(1120, 3.75);

    auto it = blocks[0].getIterator();
    int64_t ts = 0;
    double val = 0.0;

    ASSERT_TRUE(it.next(ts, val));
    EXPECT_EQ(ts, 1000);
    EXPECT_DOUBLE_EQ(val, 1.25);
    ASSERT_TRUE(it.next(ts, val));
    EXPECT_EQ(ts, 1060);
    EXPECT_DOUBLE_EQ(val, 2.50);
    ASSERT_TRUE(it.next(ts, val));
    EXPECT_EQ(ts, 1120);
    EXPECT_DOUBLE_EQ(val, 3.75);
    ASSERT_FALSE(it.next(ts, val));
}
