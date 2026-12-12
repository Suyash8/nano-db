#pragma once

#include <cstdint>

#include "bit_writer.hpp"

class TimestampCompressor {
    BitWriter* writer_;
    uint64_t prev_timestamp_;
    uint64_t prev_delta_;
    bool first_;

public:
    TimestampCompressor(BitWriter& writer)
        : writer_(&writer), prev_timestamp_(0), prev_delta_(0), first_(true) {}

    void rebind(BitWriter& writer) noexcept { writer_ = &writer; }

    void addTimestamp(int64_t timestamp) {
        uint64_t ts_u = static_cast<uint64_t>(timestamp);

        if (first_) {
            writer_->writeBits(ts_u, 64);
            prev_timestamp_ = ts_u;
            first_ = false;
            return;
        }

        uint64_t delta_u = ts_u - prev_timestamp_;
        uint64_t dod_u = delta_u - prev_delta_;
        int64_t dod = static_cast<int64_t>(dod_u);

        if (dod == 0) {
            writer_->writeBit(0);
        } else if (dod >= -64 && dod <= 63) {          // 7-bit two's complement
            writer_->writeBits(0b10, 2);
            writer_->writeBits(dod_u, 7);
        } else if (dod >= -256 && dod <= 255) {        // 9-bit two's complement
            writer_->writeBits(0b110, 3);
            writer_->writeBits(dod_u, 9);
        } else if (dod >= -2048 && dod <= 2047) {      // 12-bit two's complement
            writer_->writeBits(0b1110, 4);
            writer_->writeBits(dod_u, 12);
        } else {                                       // full-width 64-bit escape
            writer_->writeBits(0b1111, 4);
            writer_->writeBits(dod_u, 64);
        }

        prev_timestamp_ = ts_u;
        prev_delta_ = delta_u;
    }
};
