// test_core.cpp — 核心编解码往返自检（不依赖 GUI）
//
// 用法（需编译器，可选）：
//   g++ -std=c++11 -Isrc tests/test_core.cpp src/compressor.cpp src/huffman.cpp src/stroke_table.cpp src/bitstream.cpp -o test_core
//   ./test_core
//
// 验证：任意 UTF-8 文本 → compressText → decompressText → 完全一致。

#include "compressor.h"
#include "huffman.h"
#include "stroke_table.h"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

static int failures = 0;

static void checkRoundTrip(const std::string& label, const std::string& input) {
    hzip::CompressStats cs, ds;
    std::vector<uint8_t> packed = hzip::compressText(input, cs, nullptr);
    std::string restored = hzip::decompressText(packed, ds, nullptr);

    if (restored != input) {
        ++failures;
        std::cerr << "[FAIL] " << label << ": 往返不一致\n";
        std::cerr << "  输入 " << input.size() << " 字节, 还原 " << restored.size() << " 字节\n";
        return;
    }
    if (cs.originalBytes != input.size()) {
        ++failures;
        std::cerr << "[FAIL] " << label << ": 原始字节数统计不一致\n";
        return;
    }
    std::cout << "[ OK ] " << label << "  (" << input.size() << "B -> "
              << packed.size() << "B, 压缩率 "
              << (input.empty() ? 0.0 : 100.0 * packed.size() / input.size()) << "%)\n";
}

// 加密模式自检：正确密钥可还原；错误密钥/无密钥必须报错
static void checkEncrypted(const std::string& label, const std::string& input) {
    hzip::CompressStats cs, ds;
    std::string key = hzip::generateKeyHex();
    std::vector<uint8_t> packed = hzip::compressTextEncrypted(input, cs, key, nullptr);

    if (!hzip::isEncryptedHzip(packed)) {
        ++failures;
        std::cerr << "[FAIL] " << label << ": 加密标志未写入\n";
        return;
    }
    try {
        std::string restored = hzip::decompressTextWithKey(packed, ds, key, nullptr);
        if (restored != input) {
            ++failures;
            std::cerr << "[FAIL] " << label << ": 加密往返不一致\n";
            return;
        }
    } catch (const std::exception& e) {
        ++failures;
        std::cerr << "[FAIL] " << label << ": 正确密钥解码异常: " << e.what() << "\n";
        return;
    }

    bool wrongRejected = false;
    try {
        hzip::decompressTextWithKey(packed, ds, key + "X", nullptr);
    } catch (const std::exception&) {
        wrongRejected = true;
    }
    if (!wrongRejected) {
        ++failures;
        std::cerr << "[FAIL] " << label << ": 错误密钥未被拒绝\n";
        return;
    }

    bool noKeyRejected = false;
    try {
        hzip::decompressText(packed, ds, nullptr);
    } catch (const std::exception&) {
        noKeyRejected = true;
    }
    if (!noKeyRejected) {
        ++failures;
        std::cerr << "[FAIL] " << label << ": 无密钥未被拒绝\n";
        return;
    }

    std::cout << "[ OK ] " << label << "  (加密往返 + 错误密钥/无密钥拒绝)\n";
}

int main() {
    // 空文件
    checkRoundTrip("空文件", "");
    // 纯 ASCII
    checkRoundTrip("纯ASCII", "Hello, world! 0123456789\n");
    // 单字符
    checkRoundTrip("单ASCII字节", "a");
    checkRoundTrip("单汉字", "\xE4\xB8\x80"); // 一
    // 中英混合
    checkRoundTrip("中英混合",
        "\xE9\x9D\x99\xE5\xA4\x9C\xE6\x80\x9D\x20\xE6\x9D\x8E\xE7\x99\xBD\n"
        "The quick brown fox jumps over the lazy dog.\n"
        "1234567890 ,.;:!?\n");
    // 全汉字
    checkRoundTrip("全汉字", "\xE4\xB8\x80\xE4\xBA\x8C\xE4\xB8\x89\xE5\x9B\x9B\xE4\xBA\x94");
    // emoji + 韩文（未覆盖 Unicode，原样保留）
    checkRoundTrip("emoji+韩文",
        "emoji \xF0\x9F\x98\x80\xF0\x9F\x9A\x80  \xED\x95\x9C\xEA\xB8\x80 \xE4\xBD\xA0\xE5\xA5\xBD\n");

    // 加密模式自检
    checkEncrypted("加密-空文件", "");
    checkEncrypted("加密-中英混合",
        "\xE5\x8A\xA0\xE5\xAF\x86\xE6\xB5\x8B\xE8\xAF\x95" "\x20" "\xE4\xB8\xAD\xE6\x96\x87" "\x20" "12345\n");

    // 笔画表自检：覆盖范围内每个汉字编码→解码必须还原
    {
        bool ok = true;
        int bad = 0;
        for (char32_t cp = 0x4E00; cp <= 0x9FFF; ++cp) {
            std::vector<uint8_t> strokes = hzip::strokeOf(cp);
            char32_t back = 0;
            if (strokes.empty() || !hzip::hanFromStrokes(strokes, back) || back != cp) {
                ok = false;
                if (++bad > 5) break;
            }
        }
        if (!ok) {
            ++failures;
            std::cerr << "[FAIL] 笔画表自检未通过\n";
        } else {
            std::cout << "[ OK ] 笔画表自检 (U+4E00..U+9FFF 全部可逆)\n";
        }
    }

    if (failures == 0) {
        std::cout << "全部测试通过。\n";
        return 0;
    }
    std::cerr << failures << " 项失败。\n";
    return 1;
}
