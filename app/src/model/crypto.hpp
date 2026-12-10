// Self-contained BLAKE2s-256 (RFC 7693), ChaCha20 block (RFC 8439), an entropy pool,
// and an unbiased dice generator. No libc RNG, no /dev/urandom.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>

namespace dice {

inline uint32_t rotr32(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
inline uint32_t rotl32(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }
inline uint32_t load32le(const uint8_t* p) {
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
inline void store32le(uint8_t* p, uint32_t v) {
    p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); p[2] = uint8_t(v >> 16); p[3] = uint8_t(v >> 24);
}

// ---------------------------------------------------------------- BLAKE2s-256
class Blake2s {
public:
    static constexpr size_t kOutLen = 32;
    using Digest = std::array<uint8_t, kOutLen>;

    Blake2s() { reset(); }

    void reset() {
        for (int i = 0; i < 8; ++i) h_[i] = kIV[i];
        h_[0] ^= 0x01010000u ^ uint32_t(kOutLen);  // no key, 32-byte digest
        t_ = 0;
        buflen_ = 0;
    }

    void update(const void* data, size_t len) {
        auto* in = static_cast<const uint8_t*>(data);
        while (len > 0) {
            if (buflen_ == 64) {  // only compress a full block once we know more data follows
                t_ += 64;
                compress(buf_, false);
                buflen_ = 0;
            }
            size_t take = 64 - buflen_;
            if (take > len) take = len;
            std::memcpy(buf_ + buflen_, in, take);
            buflen_ += take;
            in += take;
            len -= take;
        }
    }

    Digest finalize() const {
        Blake2s copy = *this;  // finalize a copy so the running state stays usable
        copy.t_ += copy.buflen_;
        std::memset(copy.buf_ + copy.buflen_, 0, 64 - copy.buflen_);
        copy.compress(copy.buf_, true);
        Digest out{};
        for (int i = 0; i < 8; ++i) store32le(out.data() + 4 * i, copy.h_[i]);
        return out;
    }

    static Digest hash(const void* data, size_t len) {
        Blake2s b;
        b.update(data, len);
        return b.finalize();
    }

private:
    static constexpr uint32_t kIV[8] = {0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A,
                                        0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19};
    static constexpr uint8_t kSigma[10][16] = {
        {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15},
        {14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3},
        {11, 8, 12, 0, 5, 2, 15, 13, 10, 14, 3, 6, 7, 1, 9, 4},
        {7, 9, 3, 1, 13, 12, 11, 14, 2, 6, 5, 10, 4, 0, 15, 8},
        {9, 0, 5, 7, 2, 4, 10, 15, 14, 1, 11, 12, 6, 8, 3, 13},
        {2, 12, 6, 10, 0, 11, 8, 3, 4, 13, 7, 5, 15, 14, 1, 9},
        {12, 5, 1, 15, 14, 13, 4, 10, 0, 7, 6, 3, 9, 2, 8, 11},
        {13, 11, 7, 14, 12, 1, 3, 9, 5, 0, 15, 4, 8, 6, 2, 10},
        {6, 15, 14, 9, 11, 3, 0, 8, 12, 2, 13, 7, 1, 4, 10, 5},
        {10, 2, 8, 4, 7, 6, 1, 5, 15, 11, 9, 14, 3, 12, 13, 0}};

    static void g(uint32_t* v, int a, int b, int c, int d, uint32_t x, uint32_t y) {
        v[a] = v[a] + v[b] + x; v[d] = rotr32(v[d] ^ v[a], 16);
        v[c] = v[c] + v[d];     v[b] = rotr32(v[b] ^ v[c], 12);
        v[a] = v[a] + v[b] + y; v[d] = rotr32(v[d] ^ v[a], 8);
        v[c] = v[c] + v[d];     v[b] = rotr32(v[b] ^ v[c], 7);
    }

    void compress(const uint8_t* block, bool last) {
        uint32_t m[16], v[16];
        for (int i = 0; i < 16; ++i) m[i] = load32le(block + 4 * i);
        for (int i = 0; i < 8; ++i) { v[i] = h_[i]; v[i + 8] = kIV[i]; }
        v[12] ^= uint32_t(t_);
        v[13] ^= uint32_t(t_ >> 32);
        if (last) v[14] = ~v[14];
        for (int r = 0; r < 10; ++r) {
            const uint8_t* s = kSigma[r];
            g(v, 0, 4, 8, 12, m[s[0]], m[s[1]]);
            g(v, 1, 5, 9, 13, m[s[2]], m[s[3]]);
            g(v, 2, 6, 10, 14, m[s[4]], m[s[5]]);
            g(v, 3, 7, 11, 15, m[s[6]], m[s[7]]);
            g(v, 0, 5, 10, 15, m[s[8]], m[s[9]]);
            g(v, 1, 6, 11, 12, m[s[10]], m[s[11]]);
            g(v, 2, 7, 8, 13, m[s[12]], m[s[13]]);
            g(v, 3, 4, 9, 14, m[s[14]], m[s[15]]);
        }
        for (int i = 0; i < 8; ++i) h_[i] ^= v[i] ^ v[i + 8];
    }

    uint32_t h_[8];
    uint64_t t_;
    uint8_t buf_[64];
    size_t buflen_;
};

// ---------------------------------------------------------------- ChaCha20 block
inline void chacha20_block(const uint8_t key[32], uint32_t counter, const uint8_t nonce[12],
                           uint8_t out[64]) {
    uint32_t s[16] = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574};
    for (int i = 0; i < 8; ++i) s[4 + i] = load32le(key + 4 * i);
    s[12] = counter;
    for (int i = 0; i < 3; ++i) s[13 + i] = load32le(nonce + 4 * i);
    uint32_t x[16];
    std::memcpy(x, s, sizeof x);
    auto qr = [&](int a, int b, int c, int d) {
        x[a] += x[b]; x[d] = rotl32(x[d] ^ x[a], 16);
        x[c] += x[d]; x[b] = rotl32(x[b] ^ x[c], 12);
        x[a] += x[b]; x[d] = rotl32(x[d] ^ x[a], 8);
        x[c] += x[d]; x[b] = rotl32(x[b] ^ x[c], 7);
    };
    for (int i = 0; i < 10; ++i) {
        qr(0, 4, 8, 12); qr(1, 5, 9, 13); qr(2, 6, 10, 14); qr(3, 7, 11, 15);
        qr(0, 5, 10, 15); qr(1, 6, 11, 12); qr(2, 7, 8, 13); qr(3, 4, 9, 14);
    }
    for (int i = 0; i < 16; ++i) store32le(out + 4 * i, x[i] + s[i]);
}

// A ChaCha20 keystream used as a deterministic generator for one roll.
class ChaChaRng {
public:
    explicit ChaChaRng(const Blake2s::Digest& seed) : key_(seed) {}

    uint32_t next_u32() {
        if (pos_ >= 64) refill();
        uint32_t v = load32le(buf_ + pos_);
        pos_ += 4;
        return v;
    }

    // Uniform integer in [1, sides] by rejection sampling: no modulo bias.
    uint32_t roll(uint32_t sides) {
        const uint64_t range = 1ull << 32;
        const uint64_t limit = range - (range % sides);  // largest multiple of sides <= 2^32
        uint64_t r;
        do {
            r = next_u32();
        } while (r >= limit);
        return uint32_t(r % sides) + 1;
    }

private:
    void refill() {
        const uint8_t nonce[12] = {};
        chacha20_block(key_.data(), counter_++, nonce, buf_);
        pos_ = 0;
    }
    Blake2s::Digest key_;
    uint32_t counter_ = 0;
    uint8_t buf_[64];
    size_t pos_ = 64;
};

// ---------------------------------------------------------------- Entropy pool
// Every sample is hashed in with a source tag. draw() finalizes a copy into a 32-byte seed,
// then ratchets that seed back into the pool so consecutive draws never repeat.
class EntropyPool {
public:
    enum Source : uint8_t { kClock = 1, kKey, kBattery, kRtc, kThermal, kImu, kRatchet };

    void add(Source src, const void* data, size_t len) {
        uint8_t hdr[2] = {uint8_t(src), uint8_t(len > 255 ? 255 : len)};
        hasher_.update(hdr, sizeof hdr);
        hasher_.update(data, len);
        counts_[src]++;
        bytes_[src] += len;
    }

    Blake2s::Digest draw() {
        const char tag[] = "dice-roll";
        hasher_.update(tag, sizeof tag);
        hasher_.update(&draws_, sizeof draws_);
        auto seed = hasher_.finalize();
        auto ratchet = Blake2s::hash(seed.data(), seed.size());
        add(kRatchet, ratchet.data(), ratchet.size());
        ++draws_;
        return seed;
    }

    // Per-source sample counts since the last call (for the "what fed this roll" readout).
    std::map<Source, uint64_t> take_counts() {
        auto c = counts_;
        counts_.clear();
        return c;
    }
    uint64_t total_bytes() const {
        uint64_t t = 0;
        for (auto& kv : bytes_) t += kv.second;
        return t;
    }

    static const char* name(Source s) {
        switch (s) {
            case kClock: return "clock";
            case kKey: return "keys";
            case kBattery: return "battery";
            case kRtc: return "rtc";
            case kThermal: return "thermal";
            case kImu: return "imu";
            case kRatchet: return "ratchet";
        }
        return "?";
    }

private:
    Blake2s hasher_;
    uint64_t draws_ = 0;
    std::map<Source, uint64_t> counts_;
    std::map<Source, uint64_t> bytes_;
};

inline std::string hex(const uint8_t* p, size_t n) {
    static const char* d = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i) { s += d[p[i] >> 4]; s += d[p[i] & 15]; }
    return s;
}

}  // namespace dice
