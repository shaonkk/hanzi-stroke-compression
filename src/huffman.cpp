// huffman.cpp — Huffman 树构建、编码、解码、序列化实现

#include "huffman.h"

#include <algorithm>
#include <cstring>
#include <queue>

namespace hzip {

namespace {

// 序列化用小端序写入
void putU32(std::vector<uint8_t>& buf, uint32_t v) {
    for (int i = 0; i < 4; ++i) buf.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
}
void putU64(std::vector<uint8_t>& buf, uint64_t v) {
    for (int i = 0; i < 8; ++i) buf.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
}
uint32_t getU32(const std::vector<uint8_t>& data, size_t& off) {
    if (off + 4 > data.size()) throw std::runtime_error("huffman: 数据截断(u32)");
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= static_cast<uint32_t>(data[off++]) << (8 * i);
    return v;
}
uint64_t getU64(const std::vector<uint8_t>& data, size_t& off) {
    if (off + 8 > data.size()) throw std::runtime_error("huffman: 数据截断(u64)");
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= static_cast<uint64_t>(data[off++]) << (8 * i);
    return v;
}

struct TreeNode {
    uint64_t weight = 0;
    uint32_t symbol = 0;
    bool leaf = false;
    int left = -1;
    int right = -1;
};

} // namespace

// 用标准 Huffman 算法构建树，然后 DFS 分配前缀码
void HuffmanEncoder::build() {
    codes_.clear();
    if (freq_.empty()) return;

    // 叶子节点
    std::vector<TreeNode> pool;
    pool.reserve(freq_.size() * 2);
    auto cmp = [](const std::pair<uint64_t, int>& a, const std::pair<uint64_t, int>& b) {
        // 最小堆：权重小优先；权重相同时符号小优先（保证确定性）
        if (a.first != b.first) return a.first > b.first;
        return a.second > b.second;
    };
    std::priority_queue<std::pair<uint64_t, int>, std::vector<std::pair<uint64_t, int>>, decltype(cmp)> pq(cmp);

    for (const auto& kv : freq_) {
        TreeNode n;
        n.weight = kv.second;
        n.symbol = kv.first;
        n.leaf = true;
        pool.push_back(n);
        pq.push({ kv.second, static_cast<int>(pool.size() - 1) });
    }

    // 单个符号：赋予 0 长度码（bitlen=0），解码端特殊处理
    if (freq_.size() == 1) {
        Code c;
        c.code = 0;
        c.bits = 0;
        codes_[freq_.begin()->first] = c;
        return;
    }

    // 合并直到单根
    while (pq.size() > 1) {
        auto a = pq.top(); pq.pop();
        auto b = pq.top(); pq.pop();
        TreeNode n;
        n.weight = a.first + b.first;
        n.left = a.second;
        n.right = b.second;
        pool.push_back(n);
        pq.push({ n.weight, static_cast<int>(pool.size() - 1) });
    }

    int root = pq.top().second;
    // DFS 分配码
    struct Frame { int node; uint32_t code; int depth; };
    std::vector<Frame> stack;
    stack.push_back({ root, 0, 0 });
    while (!stack.empty()) {
        Frame f = stack.back();
        stack.pop_back();
        const TreeNode& n = pool[f.node];
        if (n.leaf) {
            Code c;
            c.code = f.code;
            c.bits = f.depth;
            codes_[n.symbol] = c;
            continue;
        }
        if (n.right >= 0) stack.push_back({ n.right, (f.code << 1) | 1u, f.depth + 1 });
        if (n.left >= 0) stack.push_back({ n.left, (f.code << 1), f.depth + 1 });
    }
}

HuffmanEncoder::HuffmanEncoder(const std::map<uint32_t, uint64_t>& freq) : freq_(freq) {
    build();
}

HuffmanEncoder HuffmanEncoder::fromFrequencies(const std::map<uint32_t, uint64_t>& freq) {
    return HuffmanEncoder(freq);
}

bool HuffmanEncoder::getCode(uint32_t symbol, Code& out) const {
    auto it = codes_.find(symbol);
    if (it == codes_.end()) return false;
    out = it->second;
    return true;
}

// ============ 解码 ============

HuffmanDecoder::HuffmanDecoder(const std::map<uint32_t, uint64_t>& freq) {
    if (freq.empty()) throw std::runtime_error("huffman: 空频率表");
    if (freq.size() == 1) {
        singleSymbol_ = true;
        singleValue_ = freq.begin()->first;
        current_ = -1;
        return;
    }

    // 同样用优先级队列构建树
    std::vector<Node> pool;
    auto cmp = [](const std::pair<uint64_t, int>& a, const std::pair<uint64_t, int>& b) {
        if (a.first != b.first) return a.first > b.first;
        return a.second > b.second;
    };
    std::priority_queue<std::pair<uint64_t, int>, std::vector<std::pair<uint64_t, int>>, decltype(cmp)> pq(cmp);
    for (const auto& kv : freq) {
        Node n;
        n.symbol = kv.first;
        n.leaf = true;
        pool.push_back(n);
        pq.push({ kv.second, static_cast<int>(pool.size() - 1) });
    }
    while (pq.size() > 1) {
        auto a = pq.top(); pq.pop();
        auto b = pq.top(); pq.pop();
        Node n;
        n.left = a.second;
        n.right = b.second;
        pool.push_back(n);
        pq.push({ a.first + b.first, static_cast<int>(pool.size() - 1) });
    }
    nodes_ = std::move(pool);
    root_ = pq.top().second;
    current_ = root_;
}

bool HuffmanDecoder::feedBit(uint32_t bit, uint32_t& out) {
    if (singleSymbol_) {
        out = singleValue_;
        return true;
    }
    if (current_ < 0) current_ = root_;
    const Node& n = nodes_[current_];
    if (n.leaf) {
        // 上一个符号已经在上次返回前复位到根；此处不可能为叶子。
        // 若因调用方误用而出现叶子，仍安全复位。
        out = n.symbol;
        current_ = root_;
        return true;
    }
    current_ = (bit & 1u) ? n.right : n.left;
    if (current_ < 0) throw std::runtime_error("huffman: 无效码流");
    const Node& next = nodes_[current_];
    if (next.leaf) {
        out = next.symbol;
        current_ = root_;
        return true;
    }
    return false;
}

// ============ 序列化 ============

std::vector<uint8_t> serializeFrequencies(const std::map<uint32_t, uint64_t>& freq) {
    std::vector<uint8_t> buf;
    putU32(buf, static_cast<uint32_t>(freq.size()));
    for (const auto& kv : freq) {
        putU32(buf, kv.first);
        putU64(buf, kv.second);
    }
    return buf;
}

std::map<uint32_t, uint64_t> deserializeFrequencies(const std::vector<uint8_t>& data, size_t& offset) {
    uint32_t count = getU32(data, offset);
    std::map<uint32_t, uint64_t> freq;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t sym = getU32(data, offset);
        uint64_t f = getU64(data, offset);
        freq[sym] = f;
    }
    return freq;
}

} // namespace hzip
