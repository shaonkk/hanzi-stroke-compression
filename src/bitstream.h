// bitstream.h — 位流读写（按位打包/解包到字节缓冲区）

#pragma once

#include <cstdint>
#include <stdexcept>
#include <vector>

namespace hzip {

// BitWriter：把变长码按位写入 std::vector<uint8_t> 缓冲区。
// 位顺序：先写入的位落在较高位（MSB-first），与常见 Huffman 一致。
class BitWriter {
public:
    BitWriter() : currentByte_(0), bitCount_(0) {}

    void writeBit(uint32_t bit) {
        currentByte_ = static_cast<uint8_t>((currentByte_ << 1) | (bit & 1u));
        if (++bitCount_ == 8) {
            data_.push_back(currentByte_);
            currentByte_ = 0;
            bitCount_ = 0;
        }
    }

    // 写入若干位（低位优先取 code 的 value 的最低位开始）
    void writeBits(uint32_t value, int nbits) {
        for (int i = nbits - 1; i >= 0; --i) {
            writeBit((value >> i) & 1u);
        }
    }

    // 结束：不足 8 位补 0，返回最终字节缓冲
    std::vector<uint8_t> finish() {
        if (bitCount_ > 0) {
            currentByte_ = static_cast<uint8_t>(currentByte_ << (8 - bitCount_));
            data_.push_back(currentByte_);
            currentByte_ = 0;
            bitCount_ = 0;
        }
        return std::move(data_);
    }

    size_t bitSize() const { return data_.size() * 8 + bitCount_; }

private:
    std::vector<uint8_t> data_;
    uint8_t currentByte_;
    int bitCount_;
};

// BitReader：从字节缓冲区按位读取（与 BitWriter 的 MSB-first 顺序匹配）。
class BitReader {
public:
    explicit BitReader(const std::vector<uint8_t>& data)
        : data_(data), bytePos_(0), bitPos_(0) {}

    // 读取 1 位
    uint32_t readBit() {
        if (bytePos_ >= data_.size()) {
            throw std::runtime_error("BitReader: 超出数据末尾");
        }
        uint32_t bit = (data_[bytePos_] >> (7 - bitPos_)) & 1u;
        if (++bitPos_ == 8) {
            bitPos_ = 0;
            ++bytePos_;
        }
        return bit;
    }

    // 读取 nbits 位（MSB-first）
    uint32_t readBits(int nbits) {
        uint32_t value = 0;
        for (int i = 0; i < nbits; ++i) {
            value = (value << 1) | readBit();
        }
        return value;
    }

    bool eof() const { return bytePos_ >= data_.size(); }

private:
    const std::vector<uint8_t>& data_;
    size_t bytePos_;
    int bitPos_;
};

} // namespace hzip
