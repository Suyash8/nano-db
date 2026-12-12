#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

class BitWriter {
    std::vector<uint8_t> buffer_;
    uint8_t scratch_;
    int bit_count_;

public:
    BitWriter() : scratch_(0), bit_count_(0) {}

    void writeBit(bool bit) {
        if (bit) scratch_ |= static_cast<uint8_t>(1u << (7 - bit_count_));
        bit_count_++;

        if (bit_count_ == 8) {
            buffer_.push_back(scratch_);
            scratch_ = 0;
            bit_count_ = 0;
        }
    }

    void writeBits(uint64_t value, int num_bits) {
        for (int i = num_bits - 1; i >= 0; --i)
            writeBit((value >> i) & 1u);
    }

    void flush() {
        if (bit_count_ > 0) {
            buffer_.push_back(scratch_);
            scratch_ = 0;
            bit_count_ = 0;
        }
    }

    std::vector<uint8_t> snapshot() const {
        std::vector<uint8_t> out = buffer_;
        if (bit_count_ > 0) out.push_back(scratch_);
        return out;
    }

    size_t snapshotSize() const {
        return buffer_.size() + (bit_count_ > 0 ? 1u : 0u);
    }

    const std::vector<uint8_t>& getData() const { return buffer_; }

    void setData(std::vector<uint8_t> d) {
        buffer_ = std::move(d);
        scratch_ = 0;
        bit_count_ = 0;
    }
};
