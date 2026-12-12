#pragma once

#include <bit>
#include <cstdint>
#include <stdexcept>

#include "bit_reader.hpp"

class ValueDecompressor {
    BitReader& reader_;
    uint64_t prev_bits_;
    int prev_leading_;
    int prev_trailing_;
    bool first_;
    bool have_window_;

public:
    ValueDecompressor(BitReader& reader)
        : reader_(reader), prev_bits_(0), prev_leading_(0), prev_trailing_(0),
          first_(true), have_window_(false) {}

    double next() {
        if (first_) {
            uint64_t val_bits = reader_.readBits(64);
            prev_bits_ = val_bits;
            first_ = false;
            return std::bit_cast<double>(val_bits);
        }

        if (reader_.readBit() == 0) return std::bit_cast<double>(prev_bits_);

        uint64_t xor_val;
        if (reader_.readBit() == 0) {
            if (!have_window_) {
                throw std::runtime_error("corrupt value stream: reuse before window");
            }
            int len = 64 - prev_leading_ - prev_trailing_;
            xor_val = reader_.readBits(len) << prev_trailing_;
        } else {
            int leading = static_cast<int>(reader_.readBits(6));
            int len = static_cast<int>(reader_.readBits(6));
            if (len == 0) len = 64;
            int trailing = 64 - leading - len;
            if (trailing < 0) {
                throw std::runtime_error("corrupt value stream: impossible window");
            }
            xor_val = reader_.readBits(len) << trailing;
            prev_leading_ = leading;
            prev_trailing_ = trailing;
            have_window_ = true;
        }

        prev_bits_ ^= xor_val;
        return std::bit_cast<double>(prev_bits_);
    }
};
