#pragma once

#include <cstdint>

#include "bit_reader.hpp"

class TimestampDecompressor {
    BitReader& reader_;
    uint64_t prev_timestamp_;
    uint64_t prev_delta_;
    bool first_;

public:
    TimestampDecompressor(BitReader& reader)
        : reader_(reader), prev_timestamp_(0), prev_delta_(0), first_(true) {}

    int64_t next() {
        if (first_) {
            uint64_t ts_u = reader_.readBits(64);
            prev_timestamp_ = ts_u;
            prev_delta_ = 0;
            first_ = false;
            return static_cast<int64_t>(ts_u);
        }

        int bits = 0;
        if (reader_.readBit() == 0) bits = 0;
        else if (reader_.readBit() == 0) bits = 7;
        else if (reader_.readBit() == 0) bits = 9;
        else if (reader_.readBit() == 0) bits = 12;
        else bits = 64;

        uint64_t raw = reader_.readBits(bits);
        int64_t dod = static_cast<int64_t>(raw);
        if (bits > 0 && bits < 64 && (raw & (1ULL << (bits - 1)))) {
            dod -= static_cast<int64_t>(1ULL << bits);
        }

        prev_delta_ += static_cast<uint64_t>(dod);
        prev_timestamp_ += prev_delta_;
        return static_cast<int64_t>(prev_timestamp_);
    }
};
