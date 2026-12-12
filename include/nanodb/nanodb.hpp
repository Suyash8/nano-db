#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <mutex>
#include <shared_mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "block_iterator.hpp"
#include "time_series_block.hpp"

class NanoDB {
    std::vector<TimeSeriesBlock> blocks_;
    size_t max_block_size_;
    mutable std::shared_mutex rw_lock_;

    static constexpr char kFileMagic[5] = {'N', 'A', 'N', 'O', '2'};

public:
    explicit NanoDB(size_t max_block_size = 1000) : max_block_size_(max_block_size) {
        if (max_block_size_ == 0) {
            throw std::invalid_argument("max_block_size must be greater than zero");
        }
    }

    void insert(int64_t ts, double val) {
        std::unique_lock<std::shared_mutex> lock(rw_lock_);

        if (!blocks_.empty() && ts < blocks_.back().getEndTime()) {
            throw std::invalid_argument("Out-of-order timestamp");
        }

        if (blocks_.empty() || blocks_.back().isClosed() ||
            blocks_.back().getCount() >= max_block_size_) {
            if (!blocks_.empty() && !blocks_.back().isClosed()) {
                blocks_.back().close();
            }
            blocks_.emplace_back();
        }

        blocks_.back().append(ts, val);
    }

    std::vector<std::pair<int64_t, double>> query(int64_t start, int64_t end) const {
        std::shared_lock<std::shared_mutex> lock(rw_lock_);

        std::vector<std::pair<int64_t, double>> result;
        if (start > end || blocks_.empty()) return result;

        auto it = std::lower_bound(blocks_.begin(), blocks_.end(), start,
            [](const TimeSeriesBlock& block, int64_t val) {
                return block.getEndTime() < val;
            });

        for (; it != blocks_.end(); ++it) {
            const auto& block = *it;

            if (block.getStartTime() > end) break;

            BlockIterator block_it = block.getIterator();

            int64_t ts = 0;
            double val = 0.0;

            while (block_it.next(ts, val)) {
                if (ts > end) break;
                if (ts >= start) result.emplace_back(ts, val);
            }
        }

        return result;
    }

    void save(const std::string& filename) const {
        std::shared_lock<std::shared_mutex> lock(rw_lock_);

        std::ofstream file(filename, std::ios::binary | std::ios::trunc);
        if (!file.is_open()) {
            throw std::runtime_error("Could not open file for writing: " + filename);
        }

        file.write(kFileMagic, sizeof(kFileMagic));

        uint64_t block_count = static_cast<uint64_t>(blocks_.size());
        file.write(reinterpret_cast<const char*>(&block_count), sizeof(block_count));

        for (const auto& block : blocks_) {
            int64_t start_time = block.getStartTime();
            int64_t end_time = block.getEndTime();
            uint64_t point_count = static_cast<uint64_t>(block.getCount());
            std::vector<uint8_t> bytes = block.snapshot();
            uint64_t data_size = static_cast<uint64_t>(bytes.size());

            file.write(reinterpret_cast<const char*>(&start_time), sizeof(start_time));
            file.write(reinterpret_cast<const char*>(&end_time), sizeof(end_time));
            file.write(reinterpret_cast<const char*>(&point_count), sizeof(point_count));
            file.write(reinterpret_cast<const char*>(&data_size), sizeof(data_size));
            if (data_size > 0) {
                file.write(reinterpret_cast<const char*>(bytes.data()),
                           static_cast<std::streamsize>(data_size));
            }
        }

        file.flush();
        if (!file.good()) {
            throw std::runtime_error("Failed while writing file: " + filename);
        }
    }

    void load(const std::string& filename) {
        std::unique_lock<std::shared_mutex> lock(rw_lock_);

        std::ifstream file(filename, std::ios::binary | std::ios::ate);
        if (!file.is_open()) {
            throw std::runtime_error("Could not open file: " + filename);
        }

        const std::streampos file_end = file.tellg();
        if (file_end < static_cast<std::streampos>(sizeof(kFileMagic) + sizeof(uint64_t))) {
            throw std::runtime_error("Invalid or truncated file format");
        }
        const uint64_t total_size = static_cast<uint64_t>(file_end);
        file.seekg(0, std::ios::beg);

        char magic[sizeof(kFileMagic)];
        file.read(magic, sizeof(magic));
        if (!file || std::string(magic, sizeof(magic)) != std::string(kFileMagic, sizeof(kFileMagic))) {
            throw std::runtime_error("Invalid or unsupported file format");
        }

        uint64_t count = 0;
        file.read(reinterpret_cast<char*>(&count), sizeof(count));
        if (!file) throw std::runtime_error("Corrupt file: missing block count");

        std::vector<TimeSeriesBlock> loaded;
        for (uint64_t i = 0; i < count; ++i) {
            int64_t start_time = 0;
            int64_t end_time = 0;
            uint64_t point_count = 0;
            uint64_t data_size = 0;

            file.read(reinterpret_cast<char*>(&start_time), sizeof(start_time));
            file.read(reinterpret_cast<char*>(&end_time), sizeof(end_time));
            file.read(reinterpret_cast<char*>(&point_count), sizeof(point_count));
            file.read(reinterpret_cast<char*>(&data_size), sizeof(data_size));
            if (!file) throw std::runtime_error("Corrupt file: truncated block header");

            if (point_count > 0 && start_time > end_time) {
                throw std::runtime_error("Corrupt file: block start_time > end_time");
            }
            if (!loaded.empty() && point_count > 0 && start_time < loaded.back().getEndTime()) {
                throw std::runtime_error("Corrupt file: non-monotonic block timestamps");
            }

            const std::streampos cur = file.tellg();
            if (cur < 0 || static_cast<uint64_t>(cur) > total_size ||
                data_size > total_size - static_cast<uint64_t>(cur)) {
                throw std::runtime_error("Corrupt file: invalid block payload size");
            }

            std::vector<uint8_t> data(static_cast<size_t>(data_size));
            if (data_size > 0) {
                file.read(reinterpret_cast<char*>(data.data()),
                          static_cast<std::streamsize>(data_size));
                if (!file) throw std::runtime_error("Corrupt file: truncated block payload");
            }

            loaded.emplace_back(start_time, end_time, static_cast<size_t>(point_count), std::move(data));
        }

        blocks_ = std::move(loaded);
    }

    size_t getBlockCount() const {
        std::shared_lock<std::shared_mutex> lock(rw_lock_);
        return blocks_.size();
    }

    size_t getPointCount() const {
        std::shared_lock<std::shared_mutex> lock(rw_lock_);
        size_t total = 0;
        for (const auto& block : blocks_) total += block.getCount();
        return total;
    }

    size_t getCompressedBytes() const {
        std::shared_lock<std::shared_mutex> lock(rw_lock_);
        size_t total = 0;
        for (const auto& block : blocks_) total += block.getSize();
        return total;
    }
};
