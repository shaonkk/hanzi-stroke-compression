// compressor.h — 压缩/解压主控

#pragma once

#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

namespace hzip {

// .hzip 文件格式（v2，当前写出）：
//   [0..3]   魔数 "HZIP" (0x48 0x5A 0x49 0x50)
//   [4]      版本 0x02
//   [5]      标志位 flags（bit0 = 1 表示加密）
//   [6..]    若加密：密钥校验码 uint32（小端，FNV-1a 32 of key）
//   [..]     频率表（序列化 Huffman 频率表）
//   [..]     原始文本字节长度 uint64 (小端)
//   [..]     编码符号总数 uint64 (小端)（= 原始字节数 + 汉字笔画符号数）
//   [..]     数据体位流总位数 uint64 (小端)
//   [..]     数据体（Huffman 编码后的位流，按字节打包；加密时按密钥流 XOR）
//
// 兼容读取旧版 v1 格式：
//   [0..3] 魔数 "HZIP"；[4] 版本 0x01；之后直接是频率表/长度字段/数据体。
constexpr uint8_t  HZIP_MAGIC[4] = { 'H', 'Z', 'I', 'P' };
constexpr uint8_t  HZIP_VERSION        = 0x02; // 当前写出格式
constexpr uint8_t  HZIP_VERSION_LEGACY = 0x01; // 只读兼容

struct CompressStats {
    uint64_t originalBytes = 0;    // 原始文件字节数
    uint64_t compressedBytes = 0;  // 压缩后文件字节数
    uint64_t hanChars = 0;         // 汉字字符数
    uint64_t nonHanChars = 0;      // 非汉字字符数（按码点计）
};

// 进度回调：processed 为已处理码点数，total 为总码点数
using ProgressFn = std::function<void(uint64_t processed, uint64_t total)>;

// 生成一个随机密钥（32 个十六进制字符，即 128 位）
std::string generateKeyHex();

// 压缩（普通模式，不加密）：UTF-8 文本 -> .hzip 字节流
// 成功返回压缩后字节；抛 std::runtime_error 表示失败。
std::vector<uint8_t> compressText(const std::string& utf8Text, CompressStats& stats, const ProgressFn& progress = nullptr);

// 压缩（加密模式）：用 key 对数据体做密钥流加密；key 必须非空。
std::vector<uint8_t> compressTextEncrypted(const std::string& utf8Text, CompressStats& stats,
                                           const std::string& key, const ProgressFn& progress = nullptr);

// 解压：.hzip 字节流 -> UTF-8 文本。
// 自动识别 v1/v2；若文件为加密文件而 key 为空，或 key 错误，抛 std::runtime_error。
std::string decompressText(const std::vector<uint8_t>& hzipData, CompressStats& stats, const ProgressFn& progress = nullptr);
std::string decompressTextWithKey(const std::vector<uint8_t>& hzipData, CompressStats& stats,
                                  const std::string& key, const ProgressFn& progress = nullptr);

// 判断 .hzip 数据是否为加密文件（格式不符/旧版返回 false）
bool isEncryptedHzip(const std::vector<uint8_t>& hzipData);

// UTF-8 文本分类统计（不压缩，仅统计字符数），供文件信息面板使用
void countTextStats(const std::string& utf8Text, uint64_t& hanChars, uint64_t& nonHanChars);

} // namespace hzip
