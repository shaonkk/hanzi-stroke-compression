// huffman.h — Huffman 树构建、编码、解码、序列化

#pragma once

#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace hzip {

// 符号空间：
//   0..255   —— 原始字节（ASCII 字节 + 未覆盖 Unicode 的 UTF-8 原字节）
//   256..262 —— 笔画类型 1..7（映射为 256 + stroke）
// 二者共用同一套 Huffman 编码空间，且互不重叠，解码无歧义。
constexpr uint32_t SYMBOL_STROKE_BASE = 256;

// 用频率表构建 Huffman 编码。返回每个符号的变长码（value + bit长度）。
// bitLengths 表以 symbol -> bitlen 形式返回，便于序列化/重建。
class HuffmanEncoder {
public:
    // 输入：符号 -> 频率
    explicit HuffmanEncoder(const std::map<uint32_t, uint64_t>& freq);
    HuffmanEncoder() = default;

    // 得到符号的 (code, bitlen)
    struct Code { uint32_t code = 0; int bits = 0; };
    bool getCode(uint32_t symbol, Code& out) const;

    const std::map<uint32_t, uint64_t>& frequencies() const { return freq_; }
    size_t symbolCount() const { return freq_.size(); }

    // 从频率表重建编码器（解压端使用）
    static HuffmanEncoder fromFrequencies(const std::map<uint32_t, uint64_t>& freq);

private:
    void build();
    std::map<uint32_t, uint64_t> freq_;
    std::unordered_map<uint32_t, Code> codes_;
};

// 解码端：根据频率表重建 Huffman 树，逐位解码。
class HuffmanDecoder {
public:
    explicit HuffmanDecoder(const std::map<uint32_t, uint64_t>& freq);

    // 喂入一位，返回 true 表示此时产生了一个符号（通过 out 输出）
    bool feedBit(uint32_t bit, uint32_t& out);

    // 是否只有一个符号（单符号文件）—— 此时不需要任何位即可解码
    bool singleSymbol() const { return singleSymbol_; }
    uint32_t singleValue() const { return singleValue_; }

private:
    struct Node {
        uint32_t symbol = 0;
        bool leaf = false;
        int left = -1;
        int right = -1;
    };
    std::vector<Node> nodes_;
    int root_ = -1;
    int current_ = -1;
    bool singleSymbol_ = false;
    uint32_t singleValue_ = 0;
};

// 序列化/反序列化辅助（供 .hzip 文件头使用，小端序）
// 频率表格式：uint32 symbolCount, 然后每对 (uint32 symbol, uint64 freq)
std::vector<uint8_t> serializeFrequencies(const std::map<uint32_t, uint64_t>& freq);
std::map<uint32_t, uint64_t> deserializeFrequencies(const std::vector<uint8_t>& data, size_t& offset);

} // namespace hzip
