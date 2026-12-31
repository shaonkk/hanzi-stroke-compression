// stroke_table.cpp — 汉字 ↔ 笔画序列映射表实现

#include "stroke_table.h"

namespace hzip {

namespace {
constexpr char32_t CJK_BASE = 0x4E00;      // 一
constexpr char32_t CJK_END  = 0x9FFF;      // CJK Unified Ideographs 区段末尾
constexpr char32_t CJK_COUNT = CJK_END - CJK_BASE + 1; // 20992
} // namespace

bool isCoveredHan(char32_t cp) {
    return cp >= CJK_BASE && cp <= CJK_END;
}

// 7 进制定长编码：idx -> 6 位 7 进制数字（每位数 +1 映射为 1..7）
static std::vector<uint8_t> encodeIndex(uint32_t idx) {
    std::vector<uint8_t> digits(STROKE_SEQ_LEN, 0);
    for (int i = STROKE_SEQ_LEN - 1; i >= 0; --i) {
        digits[i] = static_cast<uint8_t>(idx % 7);
        idx /= 7;
    }
    // digits 目前为 0..6，映射为笔画 1..7
    std::vector<uint8_t> strokes(STROKE_SEQ_LEN, 0);
    for (int i = 0; i < STROKE_SEQ_LEN; ++i) {
        strokes[i] = static_cast<uint8_t>(digits[i] + 1);
    }
    return strokes;
}

// 与 encodeIndex 互逆：6 位笔画 -> idx（调用方需保证长度与值域合法）
static bool decodeIndex(const std::vector<uint8_t>& strokes, uint32_t& out) {
    if (strokes.size() != static_cast<size_t>(STROKE_SEQ_LEN)) return false;
    uint32_t idx = 0;
    for (uint8_t s : strokes) {
        if (s < 1 || s > 7) return false;
        idx = idx * 7 + static_cast<uint32_t>(s - 1);
    }
    if (idx >= CJK_COUNT) return false;
    out = idx;
    return true;
}

std::vector<uint8_t> strokeOf(char32_t cp) {
    if (!isCoveredHan(cp)) return {}; // 未覆盖：返回空序列，调用方回退为保留 UTF-8 原字节
    return encodeIndex(static_cast<uint32_t>(cp - CJK_BASE));
}

bool hanFromStrokes(const std::vector<uint8_t>& strokes, char32_t& out) {
    uint32_t idx = 0;
    if (!decodeIndex(strokes, idx)) return false;
    out = static_cast<char32_t>(CJK_BASE + idx);
    return true;
}

} // namespace hzip
