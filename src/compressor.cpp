// compressor.cpp — 压缩/解压主控实现

#include "compressor.h"
#include "bitstream.h"
#include "huffman.h"
#include "stroke_table.h"

#include <chrono>
#include <cstring>
#include <map>

namespace hzip {

namespace {

// ---- UTF-8 解码/编码辅助 ----

// 解码一个 UTF-8 序列，返回该码点及消耗的字节数。
// 对非法序列：返回一个"伪码点"（0x110000 + byte），消耗 1 字节，
// 这样压缩/解压往返时原字节能被无损保留。
struct Decoded {
    char32_t cp;
    int len;
};

Decoded decodeUtf8(const uint8_t* p, size_t remaining) {
    if (remaining == 0) return { 0x110000, 0 };
    uint8_t b0 = p[0];
    if (b0 < 0x80) return { static_cast<char32_t>(b0), 1 };

    int len = 0;
    char32_t cp = 0;
    char32_t min = 0;
    if ((b0 & 0xE0) == 0xC0)      { len = 2; cp = b0 & 0x1F; min = 0x80; }
    else if ((b0 & 0xF0) == 0xE0) { len = 3; cp = b0 & 0x0F; min = 0x800; }
    else if ((b0 & 0xF8) == 0xF0) { len = 4; cp = b0 & 0x07; min = 0x10000; }
    else {
        // 非法起始字节
        return { static_cast<char32_t>(0x110000 + b0), 1 };
    }

    if (static_cast<size_t>(len) > remaining) {
        return { static_cast<char32_t>(0x110000 + b0), 1 };
    }
    for (int i = 1; i < len; ++i) {
        uint8_t b = p[i];
        if ((b & 0xC0) != 0x80) {
            // 后续字节非法：只消费首字节
            return { static_cast<char32_t>(0x110000 + b0), 1 };
        }
        cp = (cp << 6) | static_cast<char32_t>(b & 0x3F);
    }
    // 拒绝过长编码与代理区
    if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
        return { static_cast<char32_t>(0x110000 + b0), 1 };
    }
    return { cp, len };
}

// 把码点编码回 UTF-8（仅对合法码点使用）
void appendUtf8(std::string& out, char32_t cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

// 小端写入
void putU32(std::vector<uint8_t>& buf, uint32_t v) {
    for (int i = 0; i < 4; ++i) buf.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
}
void putU64(std::vector<uint8_t>& buf, uint64_t v) {
    for (int i = 0; i < 8; ++i) buf.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
}
uint64_t getU64(const std::vector<uint8_t>& data, size_t& off) {
    if (off + 8 > data.size()) throw std::runtime_error("文件头截断(长度字段)");
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= static_cast<uint64_t>(data[off++]) << (8 * i);
    return v;
}
uint32_t getU32(const std::vector<uint8_t>& data, size_t& off) {
    if (off + 4 > data.size()) throw std::runtime_error("文件头截断(u32)");
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= static_cast<uint32_t>(data[off++]) << (8 * i);
    return v;
}

// ---- 密钥流（演示级流密码：FNV-1a 播种 + SplitMix64 输出）----
uint32_t fnv1a32(const std::string& s) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < s.size(); ++i) {
        h ^= static_cast<uint8_t>(s[i]);
        h *= 16777619u;
    }
    return h;
}

uint64_t fnv1a64(const std::string& s) {
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < s.size(); ++i) {
        h ^= static_cast<uint8_t>(s[i]);
        h *= 1099511628211ULL;
    }
    return h;
}

class SplitMix64 {
public:
    explicit SplitMix64(uint64_t seed) : state_(seed) {}
    uint64_t next() {
        state_ += 0x9E3779B97F4A7C15ULL;
        uint64_t z = state_;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }
private:
    uint64_t state_;
};

class KeyStream {
public:
    explicit KeyStream(const std::string& key)
        : gen_(fnv1a64(key) ^ (static_cast<uint64_t>(key.size()) << 56) ^ 0xA5A5A5A5A5A5A5A5ULL),
          buf_(0), left_(0) {}
    uint8_t next() {
        if (left_ == 0) {
            buf_ = gen_.next();
            left_ = 8;
        }
        uint8_t b = static_cast<uint8_t>(buf_ & 0xFF);
        buf_ >>= 8;
        --left_;
        return b;
    }
private:
    SplitMix64 gen_;
    uint64_t buf_;
    int left_;
};

void xorKeyStream(std::vector<uint8_t>& body, const std::string& key) {
    KeyStream ks(key);
    for (size_t i = 0; i < body.size(); ++i) {
        body[i] ^= ks.next();
    }
}

} // namespace

// 统计码点数
void countTextStats(const std::string& utf8Text, uint64_t& hanChars, uint64_t& nonHanChars) {
    hanChars = 0;
    nonHanChars = 0;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(utf8Text.data());
    size_t i = 0;
    while (i < utf8Text.size()) {
        Decoded d = decodeUtf8(p + i, utf8Text.size() - i);
        if (d.len <= 0) break;
        if (d.cp < 0x110000 && isCoveredHan(d.cp)) ++hanChars;
        else ++nonHanChars;
        i += static_cast<size_t>(d.len);
    }
}

static std::vector<uint8_t> compressTextImpl(const std::string& utf8Text, CompressStats& stats,
                                             bool encrypt, const std::string& key,
                                             const ProgressFn& progress) {
    if (encrypt && key.empty()) throw std::runtime_error("加密模式需要密钥");

    stats = CompressStats{};
    stats.originalBytes = utf8Text.size();

    const uint8_t* p = reinterpret_cast<const uint8_t*>(utf8Text.data());
    size_t n = utf8Text.size();

    // 先统计总码点数（用于进度），并生成符号流 + 频率表
    std::vector<uint32_t> symbols;
    symbols.reserve(n);

    // 第一遍：统计码点数
    uint64_t totalCodepoints = 0;
    {
        size_t i = 0;
        while (i < n) {
            Decoded d = decodeUtf8(p + i, n - i);
            if (d.len <= 0) break;
            ++totalCodepoints;
            i += static_cast<size_t>(d.len);
        }
    }

    std::map<uint32_t, uint64_t> freq;
    size_t i = 0;
    uint64_t processed = 0;
    while (i < n) {
        Decoded d = decodeUtf8(p + i, n - i);
        if (d.len <= 0) break;

        if (d.cp < 0x110000 && isCoveredHan(d.cp)) {
            ++stats.hanChars;
            // 汉字 -> 定长笔画序列 -> 笔画符号（256 + stroke 1..7）
            std::vector<uint8_t> strokes = strokeOf(d.cp);
            for (uint8_t s : strokes) {
                uint32_t sym = SYMBOL_STROKE_BASE + static_cast<uint32_t>(s);
                symbols.push_back(sym);
                freq[sym]++;
            }
        } else {
            ++stats.nonHanChars;
            // ASCII / 其他 Unicode / 非法字节：保留 UTF-8 原字节
            for (int k = 0; k < d.len; ++k) {
                uint8_t b = p[i + static_cast<size_t>(k)];
                symbols.push_back(static_cast<uint32_t>(b));
                freq[b]++;
            }
        }

        i += static_cast<size_t>(d.len);
        ++processed;
        if (progress && (processed % 1024 == 0 || processed == totalCodepoints)) {
            progress(processed, totalCodepoints);
        }
    }

    std::vector<uint8_t> body;
    uint64_t bitLength = 0;
    uint64_t symbolCount = static_cast<uint64_t>(symbols.size());
    if (!symbols.empty()) {
        HuffmanEncoder enc(freq);
        BitWriter writer;
        for (size_t k = 0; k < symbols.size(); ++k) {
            HuffmanEncoder::Code code;
            if (!enc.getCode(symbols[k], code)) throw std::runtime_error("huffman: 找不到符号编码");
            writer.writeBits(code.code, code.bits);
        }
        bitLength = writer.bitSize();
        body = writer.finish();
    }

    // 加密模式：用密钥流对数据体逐字节 XOR（解码端用同一密钥流还原）
    if (encrypt) xorKeyStream(body, key);

    // 组装文件
    std::vector<uint8_t> out;
    out.reserve(6 + (encrypt ? 4 : 0) + 8 + 8 + 8 + body.size() + 256);
    out.insert(out.end(), HZIP_MAGIC, HZIP_MAGIC + 4);
    out.push_back(HZIP_VERSION);
    out.push_back(encrypt ? 0x01 : 0x00);
    if (encrypt) putU32(out, fnv1a32(key));
    std::vector<uint8_t> freqBytes = serializeFrequencies(freq);
    out.insert(out.end(), freqBytes.begin(), freqBytes.end());
    putU64(out, stats.originalBytes);
    putU64(out, symbolCount);
    putU64(out, bitLength);
    out.insert(out.end(), body.begin(), body.end());

    stats.compressedBytes = out.size();
    if (progress) progress(totalCodepoints, totalCodepoints);
    return out;
}

std::vector<uint8_t> compressText(const std::string& utf8Text, CompressStats& stats, const ProgressFn& progress) {
    return compressTextImpl(utf8Text, stats, false, std::string(), progress);
}

std::vector<uint8_t> compressTextEncrypted(const std::string& utf8Text, CompressStats& stats,
                                           const std::string& key, const ProgressFn& progress) {
    return compressTextImpl(utf8Text, stats, true, key, progress);
}

static std::string decompressTextImpl(const std::vector<uint8_t>& hzipData, CompressStats& stats,
                                      const std::string& key, const ProgressFn& progress) {
    stats = CompressStats{};
    stats.compressedBytes = hzipData.size();

    if (hzipData.size() < 5) throw std::runtime_error("文件过小，无法解析文件头");
    if (std::memcmp(hzipData.data(), HZIP_MAGIC, 4) != 0) {
        throw std::runtime_error("魔数错误：不是有效的 .hzip 文件");
    }

    uint8_t version = hzipData[4];
    uint8_t flags = 0;
    uint32_t keyCheck = 0;
    size_t off = 5;
    if (version == HZIP_VERSION) {
        if (hzipData.size() < 6) throw std::runtime_error("文件头截断(标志位)");
        flags = hzipData[5];
        off = 6;
        if (flags & 0x01) keyCheck = getU32(hzipData, off);
    } else if (version == HZIP_VERSION_LEGACY) {
        flags = 0; // 旧版 v1：无标志位，永远明文
    } else {
        throw std::runtime_error("不支持的版本号");
    }

    bool encrypted = (flags & 0x01) != 0;
    if (encrypted) {
        if (key.empty()) throw std::runtime_error("文件已加密：请先输入密钥");
        if (fnv1a32(key) != keyCheck) throw std::runtime_error("密钥错误：无法解密该文件");
    }

    std::map<uint32_t, uint64_t> freq = deserializeFrequencies(hzipData, off);
    uint64_t originalLen = getU64(hzipData, off);
    uint64_t symbolCount = getU64(hzipData, off);
    uint64_t bitLength = getU64(hzipData, off);

    if (off > hzipData.size()) throw std::runtime_error("文件头截断");

    // 数据体（对齐到字节的位流）
    const uint8_t* bodyPtr = hzipData.data() + off;
    size_t bodyLen = hzipData.size() - off;

    std::string out;
    out.reserve(static_cast<size_t>(originalLen));

    if (freq.empty()) {
        if (symbolCount != 0 || originalLen != 0) throw std::runtime_error("空频率表但长度不一致");
        stats.originalBytes = 0;
        if (progress) progress(0, 0);
        return out;
    }

    HuffmanDecoder decoder(freq);
    // 注意：BitReader 保存的是引用，body 必须存活到解码结束
    std::vector<uint8_t> body(bodyPtr, bodyPtr + bodyLen);
    if (encrypted) xorKeyStream(body, key);
    BitReader reader(body);

    std::vector<uint8_t> strokeBuf; // 累积笔画，6 个一组还原汉字
    uint64_t emitted = 0;
    uint64_t bitPos = 0;
    uint64_t totalSymbols = symbolCount;

    auto emitSymbol = [&](uint32_t sym) -> void {
        if (sym >= SYMBOL_STROKE_BASE && sym < SYMBOL_STROKE_BASE + 8) {
            // 笔画符号
            strokeBuf.push_back(static_cast<uint8_t>(sym - SYMBOL_STROKE_BASE));
            if (strokeBuf.size() == static_cast<size_t>(STROKE_SEQ_LEN)) {
                char32_t han = 0;
                if (!hanFromStrokes(strokeBuf, han)) {
                    throw std::runtime_error("未知笔画序列：无法还原汉字");
                }
                appendUtf8(out, han);
                strokeBuf.clear();
            }
        } else if (sym <= 0xFF) {
            // 原始字节
            out.push_back(static_cast<char>(sym));
        } else {
            throw std::runtime_error("非法符号值");
        }
        ++emitted;
    };

    if (decoder.singleSymbol()) {
        // 单符号文件：所有符号相同，无需读取任何位
        uint32_t v = decoder.singleValue();
        for (uint64_t k = 0; k < totalSymbols; ++k) {
            emitSymbol(v);
            if (progress && (k % 1024 == 0)) progress(k, totalSymbols);
        }
    } else {
        while (bitPos < bitLength) {
            uint32_t sym = 0;
            bool got = decoder.feedBit(reader.readBit(), sym);
            ++bitPos;
            if (got) {
                emitSymbol(sym);
                if (progress && (emitted % 1024 == 0)) progress(emitted, totalSymbols);
            }
        }
    }

    // 收尾：笔画缓冲必须为空（定长序列不会残留）
    if (!strokeBuf.empty()) throw std::runtime_error("笔画序列不完整");

    // 校验原始长度
    if (out.size() != originalLen) {
        throw std::runtime_error("解码长度与文件头记录不一致");
    }
    stats.originalBytes = out.size();
    countTextStats(out, stats.hanChars, stats.nonHanChars);
    if (progress) progress(totalSymbols, totalSymbols);
    return out;
}

std::string decompressText(const std::vector<uint8_t>& hzipData, CompressStats& stats, const ProgressFn& progress) {
    return decompressTextImpl(hzipData, stats, std::string(), progress);
}

std::string decompressTextWithKey(const std::vector<uint8_t>& hzipData, CompressStats& stats,
                                  const std::string& key, const ProgressFn& progress) {
    return decompressTextImpl(hzipData, stats, key, progress);
}

std::string generateKeyHex() {
    uint64_t seed = static_cast<uint64_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count());
    seed ^= static_cast<uint64_t>(reinterpret_cast<uintptr_t>(&seed));
    seed ^= seed >> 33;
    seed *= 0xff51afd7ed558ccdULL;
    seed ^= seed >> 33;
    seed *= 0xc4ceb9fe1a85ec53ULL;
    seed ^= seed >> 33;

    SplitMix64 gen(seed);
    static const char* hex = "0123456789ABCDEF";
    std::string key;
    key.reserve(32);
    for (int i = 0; i < 16; ++i) {
        uint8_t b = static_cast<uint8_t>(gen.next() & 0xFF);
        key.push_back(hex[b >> 4]);
        key.push_back(hex[b & 0x0F]);
    }
    return key;
}

bool isEncryptedHzip(const std::vector<uint8_t>& hzipData) {
    if (hzipData.size() < 6) return false;
    if (std::memcmp(hzipData.data(), HZIP_MAGIC, 4) != 0) return false;
    if (hzipData[4] != HZIP_VERSION) return false;
    return (hzipData[5] & 0x01) != 0;
}

} // namespace hzip
