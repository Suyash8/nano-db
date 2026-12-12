#pragma once

#include <bit>
#include <cstdint>

#include "bit_writer.hpp"
#include "utils.hpp"

class ValueCompressor {
    BitWriter* writer_;
    uint64_t prev_bits_;
    int prev_leading_;
    int prev_trailing_;
    bool first_;
    bool have_window_;

public:
    ValueCompressor(BitWriter& writer)
        : writer_(&writer), prev_bits_(0), prev_leading_(0), prev_trailing_(0),
          first_(true), have_window_(false) {}

    void rebind(BitWriter& writer) noexcept { writer_ = &writer; }

    void addValue(double value) {
        uint64_t val_bits = std::bit_cast<uint64_t>(value);

        if (first_) {
            writer_->writeBits(val_bits, 64);
            prev_bits_ = val_bits;
            first_ = false;
            return;
        }

        uint64_t xor_val = val_bits ^ prev_bits_;
        if (xor_val == 0) {
            writer_->writeBit(0);
            prev_bits_ = val_bits;
            return;
        }

        int leading = nanodb::countLeadingZeros(xor_val);    // 0..63
        int trailing = nanodb::countTrailingZeros(xor_val);  // 0..63

        if (have_window_ && leading >= prev_leading_ && trailing >= prev_trailing_) {
            writer_->writeBits(0b10, 2);
            int len = 64 - prev_leading_ - prev_trailing_;
            writer_->writeBits(xor_val >> prev_trailing_, len);
        } else {
            writer_->writeBits(0b11, 2);
            writer_->writeBits(static_cast<uint64_t>(leading), 6);
            int len = 64 - leading - trailing;                        // 1..64
            writer_->writeBits(static_cast<uint64_t>(len & 0x3F), 6);  // 64 encodes as 0
            writer_->writeBits(xor_val >> trailing, len);
            prev_leading_ = leading;
            prev_trailing_ = trailing;
            have_window_ = true;
        }

        prev_bits_ = val_bits;
    }
};
