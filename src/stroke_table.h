// stroke_table.h — 汉字 ↔ 笔画序列映射表
//
// 设计说明（本项目核心是验证"结构编码"思路，而非追求真实笔画数据库的精确性）：
//   * 对 CJK Unified Ideographs 区段 (U+4E00..U+9FFF) 的每个汉字，
//     使用一种**确定性的、可逆的**编码：把该汉字在区段内的序号用 7 进制展开，
//     每位数映射为笔画类型 1..7，并固定为 6 位（不足补 1）。
//   * 笔画类型：1横 2竖 3撇 4捺 5点 6提 7折/钩（uint8_t）。
//   * 编码为 6 位定长序列 => 解码端按"固定长度分组"即可无歧义还原，天然满足
//     "最长匹配 / 固定长度分组"的边界确定要求，保证 txt -> hzip -> txt 完全可逆。
//   * 区段外字符（emoji、韩文、未收录汉字等）不在映射表中，压缩器将其 UTF-8 原字节保留。
//
// 若日后需要真实笔画顺序数据，只需把 generateStroke() 换成查外部数据源
// (如 Unihan kTotalStrokes / 笔画顺序)，接口保持不变。

#pragma once

#include <cstdint>
#include <vector>

namespace hzip {

// 笔画类型定义
enum StrokeType : uint8_t {
    STROKE_HENG   = 1, // 横
    STROKE_SHU    = 2, // 竖
    STROKE_PIE    = 3, // 撇
    STROKE_NA     = 4, // 捺
    STROKE_DIAN   = 5, // 点
    STROKE_TI     = 6, // 提
    STROKE_ZHE    = 7  // 折/钩
};

// 每个汉字对应的固定笔画序列长度
constexpr int STROKE_SEQ_LEN = 6;

// 判断一个 Unicode 码点是否在映射表覆盖范围内（CJK Unified Ideographs 基本区）
bool isCoveredHan(char32_t cp);

// 由码点生成定长笔画序列（覆盖范围内保证非空、长度 == STROKE_SEQ_LEN）
std::vector<uint8_t> strokeOf(char32_t cp);

// 由定长笔画序列反查汉字码点（成功返回 true 并写入 out）
bool hanFromStrokes(const std::vector<uint8_t>& strokes, char32_t& out);

} // namespace hzip
