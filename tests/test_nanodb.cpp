#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <stdexcept>
#include <string>

#include "nanodb/nanodb.hpp"

namespace {
struct TempFile {
    std::filesystem::path path;
    explicit TempFile(const std::string& name)
        : path(std::filesystem::temp_directory_path() / name) {
        std::filesystem::remove(path);
    }
    ~TempFile() { std::filesystem::remove(path); }
    std::string str() const { return path.string(); }
};
}  // namespace

TEST(NanoDB, HandlesMultipleBlocks) {
    NanoDB db(2);

    db.insert(1000, 10.0);
    db.insert(1001, 11.0);
    db.insert(1002, 12.0);
    db.insert(1003, 13.0);
    db.insert(1004, 14.0);

    ASSERT_EQ(db.getBlockCount(), 3u);
    ASSERT_EQ(db.getPointCount(), 5u);

    auto queryResult = db.query(1001, 1003);

    ASSERT_EQ(queryResult.size(), 3u);
    EXPECT_EQ(queryResult[0].first, 1001);
    EXPECT_DOUBLE_EQ(queryResult[0].second, 11.0);
    EXPECT_EQ(queryResult[1].first, 1002);
    EXPECT_DOUBLE_EQ(queryResult[1].second, 12.0);
    EXPECT_EQ(queryResult[2].first, 1003);
    EXPECT_DOUBLE_EQ(queryResult[2].second, 13.0);
}

TEST(NanoDB, SaveAndLoad) {
    TempFile file("nanodb_test_save_load.nano");

    NanoDB db1;
    db1.insert(1000, 10.0);
    db1.insert(1001, 11.0);
    db1.insert(1002, 12.0);
    db1.save(file.str());

    NanoDB db2;
    db2.load(file.str());

    auto queryResult = db2.query(1000, 1002);

    ASSERT_EQ(queryResult.size(), 3u);
    EXPECT_EQ(queryResult[0].first, 1000);
    EXPECT_DOUBLE_EQ(queryResult[0].second, 10.0);
    EXPECT_EQ(queryResult[1].first, 1001);
    EXPECT_DOUBLE_EQ(queryResult[1].second, 11.0);
    EXPECT_EQ(queryResult[2].first, 1002);
    EXPECT_DOUBLE_EQ(queryResult[2].second, 12.0);
}

TEST(NanoDB, InsertAfterSave) {
    TempFile file("nanodb_test_insert_after_save.nano");

    NanoDB db;
    db.insert(1000, 10.5);
    db.insert(1060, 10.6);
    db.save(file.str());

    ASSERT_NO_THROW(db.insert(1120, 10.7));

    auto res = db.query(1000, 1200);
    ASSERT_EQ(res.size(), 3u);
    EXPECT_EQ(res[0].first, 1000);
    EXPECT_DOUBLE_EQ(res[0].second, 10.5);
    EXPECT_EQ(res[1].first, 1060);
    EXPECT_DOUBLE_EQ(res[1].second, 10.6);
    EXPECT_EQ(res[2].first, 1120);
    EXPECT_DOUBLE_EQ(res[2].second, 10.7);
}

TEST(NanoDB, InsertAfterLoadAndRepeatedSaveLoad) {
    TempFile file1("nanodb_test_insert_after_load_1.nano");
    TempFile file2("nanodb_test_insert_after_load_2.nano");

    NanoDB db1;
    db1.insert(1000, 1.1);
    db1.insert(1060, 2.2);
    db1.save(file1.str());

    NanoDB db2;
    db2.load(file1.str());
    ASSERT_NO_THROW(db2.insert(1120, 3.3));
    ASSERT_NO_THROW(db2.insert(1180, 4.4));
    db2.save(file2.str());

    NanoDB db3;
    db3.load(file2.str());
    auto res = db3.query(0, 2000);
    ASSERT_EQ(res.size(), 4u);
    EXPECT_EQ(res[0].first, 1000);
    EXPECT_DOUBLE_EQ(res[0].second, 1.1);
    EXPECT_EQ(res[1].first, 1060);
    EXPECT_DOUBLE_EQ(res[1].second, 2.2);
    EXPECT_EQ(res[2].first, 1120);
    EXPECT_DOUBLE_EQ(res[2].second, 3.3);
    EXPECT_EQ(res[3].first, 1180);
    EXPECT_DOUBLE_EQ(res[3].second, 4.4);

    // Save -> load -> save -> load preserves point count identically
    db3.save(file1.str());
    NanoDB db4;
    db4.load(file1.str());
    EXPECT_EQ(db4.getPointCount(), 4u);
}

TEST(NanoDB, InsertQueryInsertDoesNotCorrupt) {
    NanoDB db(100);
    db.insert(1000, 10.5);
    db.insert(1060, 10.6);

    auto r1 = db.query(0, 2000);
    ASSERT_EQ(r1.size(), 2u);

    db.insert(1120, 10.7);
    db.insert(1180, 10.8);

    auto r2 = db.query(0, 2000);
    ASSERT_EQ(r2.size(), 4u);
    EXPECT_DOUBLE_EQ(r2[0].second, 10.5);
    EXPECT_DOUBLE_EQ(r2[1].second, 10.6);
    EXPECT_DOUBLE_EQ(r2[2].second, 10.7);
    EXPECT_DOUBLE_EQ(r2[3].second, 10.8);
}

TEST(NanoDB, SaveAtExactBlockSizeMultiple) {
    TempFile file("nanodb_test_exact_multiple.nano");

    NanoDB db(3);
    db.insert(1000, 10.5);
    db.insert(1060, 10.6);
    db.insert(1120, 10.7);  // exact multiple of max_block_size_
    db.save(file.str());

    NanoDB loaded(3);
    loaded.load(file.str());
    auto res = loaded.query(0, 2000);
    ASSERT_EQ(res.size(), 3u);
    EXPECT_DOUBLE_EQ(res[0].second, 10.5);
    EXPECT_DOUBLE_EQ(res[1].second, 10.6);
    EXPECT_DOUBLE_EQ(res[2].second, 10.7);
}

TEST(NanoDB, SaveToInvalidPathThrows) {
    NanoDB db;
    db.insert(1000, 1.0);
    EXPECT_THROW(db.save("/nonexistent_nanodb_dir_xyz/file.nano"), std::runtime_error);
}

TEST(NanoDB, LoadLegacyNano1OrTruncatedFilePreservesExistingData) {
    TempFile legacy("nanodb_test_legacy.nano");
    {
        std::ofstream f(legacy.str(), std::ios::binary);
        f.write("NANO\0\0\0\0\0\0\0\0\0\0\0\0", 16);
    }

    TempFile truncated("nanodb_test_truncated.nano");
    {
        std::ofstream f(truncated.str(), std::ios::binary);
        f.write("NANO2", 5);
        uint64_t blocks = 1;
        f.write(reinterpret_cast<const char*>(&blocks), sizeof(blocks));
        // Missing block header/payload
    }

    NanoDB db;
    db.insert(1000, 42.0);

    EXPECT_THROW(db.load(legacy.str()), std::runtime_error);
    EXPECT_THROW(db.load(truncated.str()), std::runtime_error);

    // Existing in-memory data must still be intact after failed loads
    auto res = db.query(0, 2000);
    ASSERT_EQ(res.size(), 1u);
    EXPECT_DOUBLE_EQ(res[0].second, 42.0);
}

TEST(NanoDB, RejectsOutOfOrderTimestampsAndAllowsDuplicates) {
    NanoDB db(2);
    db.insert(100, 1.0);
    db.insert(200, 2.0);

    // Duplicate timestamp allowed and preserved in order
    ASSERT_NO_THROW(db.insert(200, 2.5));
    // Out-of-order timestamp rejected
    EXPECT_THROW(db.insert(199, 9.9), std::invalid_argument);

    auto res = db.query(100, 300);
    ASSERT_EQ(res.size(), 3u);
    EXPECT_EQ(res[0].first, 100);
    EXPECT_EQ(res[1].first, 200);
    EXPECT_DOUBLE_EQ(res[1].second, 2.0);
    EXPECT_EQ(res[2].first, 200);
    EXPECT_DOUBLE_EQ(res[2].second, 2.5);
}

TEST(NanoDB, ZeroMaxBlockSizeThrows) {
    EXPECT_THROW(NanoDB(0), std::invalid_argument);
}

TEST(NanoDB, BinarySearchOptimization) {
    NanoDB db(10);

    for (int i = 0; i < 10000; ++i) db.insert(i, static_cast<double>(i));

    auto queryResult = db.query(9950, 9960);

    ASSERT_EQ(queryResult.size(), 11u);
    for (int i = 0; i <= 10; ++i) {
        EXPECT_EQ(queryResult[i].first, 9950 + i);
        EXPECT_DOUBLE_EQ(queryResult[i].second, static_cast<double>(9950 + i));
    }
}
