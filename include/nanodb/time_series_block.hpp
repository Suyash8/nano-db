#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

#include "bit_writer.hpp"
#include "block_iterator.hpp"
#include "timestamp_compressor.hpp"
#include "value_compressor.hpp"

class TimeSeriesBlock {
    BitWriter writer_;
    TimestampCompressor ts_compressor_;
    ValueCompressor val_compressor_;
    int64_t start_time_;
    int64_t end_time_;
    size_t count_;
    bool closed_;

public:
    TimeSeriesBlock()
        : ts_compressor_(writer_),
          val_compressor_(writer_),
          start_time_(0),
          end_time_(0),
          count_(0),
          closed_(false) {}

    // Constructor for loading an immutable block from disk
    TimeSeriesBlock(int64_t start, int64_t end, size_t count, std::vector<uint8_t> data)
        : ts_compressor_(writer_),
          val_compressor_(writer_),
          start_time_(start),
          end_time_(end),
          count_(count),
          closed_(true) {
        writer_.setData(std::move(data));
    }

    TimeSeriesBlock(const TimeSeriesBlock& other)
        : writer_(other.writer_),
          ts_compressor_(other.ts_compressor_),
          val_compressor_(other.val_compressor_),
          start_time_(other.start_time_),
          end_time_(other.end_time_),
          count_(other.count_),
          closed_(other.closed_) {
        ts_compressor_.rebind(writer_);
        val_compressor_.rebind(writer_);
    }

    TimeSeriesBlock& operator=(const TimeSeriesBlock& other) {
        if (this != &other) {
            writer_ = other.writer_;
            ts_compressor_ = other.ts_compressor_;
            val_compressor_ = other.val_compressor_;
            start_time_ = other.start_time_;
            end_time_ = other.end_time_;
            count_ = other.count_;
            closed_ = other.closed_;
            ts_compressor_.rebind(writer_);
            val_compressor_.rebind(writer_);
        }
        return *this;
    }

    TimeSeriesBlock(TimeSeriesBlock&& other) noexcept
        : writer_(std::move(other.writer_)),
          ts_compressor_(other.ts_compressor_),
          val_compressor_(other.val_compressor_),
          start_time_(other.start_time_),
          end_time_(other.end_time_),
          count_(other.count_),
          closed_(other.closed_) {
        ts_compressor_.rebind(writer_);
        val_compressor_.rebind(writer_);
    }

    TimeSeriesBlock& operator=(TimeSeriesBlock&& other) noexcept {
        if (this != &other) {
            writer_ = std::move(other.writer_);
            ts_compressor_ = other.ts_compressor_;
            val_compressor_ = other.val_compressor_;
            start_time_ = other.start_time_;
            end_time_ = other.end_time_;
            count_ = other.count_;
            closed_ = other.closed_;
            ts_compressor_.rebind(writer_);
            val_compressor_.rebind(writer_);
        }
        return *this;
    }

    void append(int64_t ts, double value) {
        if (closed_) throw std::runtime_error("Cannot append to a closed TimeSeriesBlock");

        if (count_ == 0) start_time_ = ts;
        end_time_ = ts;
        ++count_;

        ts_compressor_.addTimestamp(ts);
        val_compressor_.addValue(value);
    }

    void close() {
        if (!closed_) {
            writer_.flush();
            closed_ = true;
        }
    }

    int64_t getStartTime() const { return start_time_; }
    int64_t getEndTime() const { return end_time_; }
    size_t getCount() const { return count_; }
    size_t getSize() const { return writer_.snapshotSize(); }
    bool isClosed() const { return closed_; }
    const std::vector<uint8_t>& getData() const { return writer_.getData(); }
    std::vector<uint8_t> snapshot() const { return writer_.snapshot(); }

    BlockIterator getIterator() const {
        return BlockIterator(writer_.snapshot(), count_);
    }
};
