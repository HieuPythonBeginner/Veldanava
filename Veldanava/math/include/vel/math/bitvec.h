#pragma once
// Toán đặc thù phần cứng (dùng cho Velzard):
//   - BitVec: vector bit độ rộng tùy ý, ngữ nghĩa bù hai, bọc (wrap) theo độ rộng.
//   - Fixed<I,F>: số điểm cố định Q(I.F) có dấu.
//   - crc(): CRC tổng quát (mô hình LFSR bit-serial).
//   - gf2_mul(): nhân trong trường GF(2^n) (ECC, mã hóa).

#include <algorithm>
#include <compare>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "discrete.h"

namespace vel::math {

class BitVec {
public:
    BitVec() : BitVec(1) {}

    explicit BitVec(unsigned width, std::uint64_t value = 0)
        : width_(width), words_(words_for(width), 0) {
        if (width == 0) throw std::invalid_argument("BitVec: width must be >= 1");
        words_[0] = value;
        normalize();
    }

    static BitVec from_words(unsigned width, const std::vector<std::uint64_t>& w) {
        BitVec r(width);
        for (std::size_t i = 0; i < r.words_.size() && i < w.size(); ++i) r.words_[i] = w[i];
        r.normalize();
        return r;
    }

    unsigned width() const { return width_; }

    bool bit(unsigned i) const {
        if (i >= width_) throw std::out_of_range("BitVec::bit: index out of range");
        return (words_[i / 64] >> (i % 64)) & 1;
    }

    void set_bit(unsigned i, bool v) {
        if (i >= width_) throw std::out_of_range("BitVec::set_bit: index out of range");
        std::uint64_t m = std::uint64_t{1} << (i % 64);
        if (v) {
            words_[i / 64] |= m;
        } else {
            words_[i / 64] &= ~m;
        }
    }

    // 64 bit thấp, không dấu.
    std::uint64_t to_u64() const { return words_[0]; }

    // Diễn giải có dấu (bù hai). Chỉ dùng khi width <= 64.
    std::int64_t to_i64() const {
        if (width_ > 64) throw std::logic_error("BitVec::to_i64: width > 64");
        if (width_ == 64) return static_cast<std::int64_t>(words_[0]);
        std::uint64_t v = words_[0];
        if (bit(width_ - 1)) v |= ~mask_low(width_);
        return static_cast<std::int64_t>(v);
    }

    bool is_zero() const {
        return std::all_of(words_.begin(), words_.end(), [](std::uint64_t w) { return w == 0; });
    }

    std::string to_hex() const {
        static constexpr char digits[] = "0123456789abcdef";
        std::string s;
        unsigned n = (width_ + 3) / 4;
        for (unsigned k = n; k-- > 0;) {
            unsigned nib = 0;
            for (unsigned b = 0; b < 4; ++b) {
                unsigned idx = k * 4 + b;
                if (idx < width_ && bit(idx)) nib |= 1u << b;
            }
            s.push_back(digits[nib]);
        }
        return s;
    }

    std::string to_bin() const {
        std::string s;
        for (unsigned i = width_; i-- > 0;) s.push_back(bit(i) ? '1' : '0');
        return s;
    }

    // ----- Số học (cùng độ rộng, bọc theo độ rộng) -----

    friend BitVec operator+(const BitVec& a, const BitVec& b) {
        check_same(a, b);
        return add_with_carry(a, b, false);
    }

    friend BitVec operator-(const BitVec& a, const BitVec& b) {
        check_same(a, b);
        return add_with_carry(a, ~b, true);
    }

    // Nhân, chỉ giữ width bit thấp.
    friend BitVec operator*(const BitVec& a, const BitVec& b) {
        check_same(a, b);
        BitVec r(a.width_);
        const std::size_t n = a.words_.size();
        for (std::size_t i = 0; i < n; ++i) {
            std::uint64_t carry = 0;
            for (std::size_t j = 0; i + j < n; ++j) {
                u128 cur = static_cast<u128>(r.words_[i + j]) +
                           static_cast<u128>(a.words_[i]) * b.words_[j] + carry;
                r.words_[i + j] = static_cast<std::uint64_t>(cur);
                carry = static_cast<std::uint64_t>(cur >> 64);
            }
        }
        r.normalize();
        return r;
    }

    BitVec operator~() const {
        BitVec r(width_);
        for (std::size_t i = 0; i < words_.size(); ++i) r.words_[i] = ~words_[i];
        r.normalize();
        return r;
    }

    friend BitVec operator&(const BitVec& a, const BitVec& b) {
        check_same(a, b);
        BitVec r(a.width_);
        for (std::size_t i = 0; i < a.words_.size(); ++i) r.words_[i] = a.words_[i] & b.words_[i];
        return r;
    }

    friend BitVec operator|(const BitVec& a, const BitVec& b) {
        check_same(a, b);
        BitVec r(a.width_);
        for (std::size_t i = 0; i < a.words_.size(); ++i) r.words_[i] = a.words_[i] | b.words_[i];
        return r;
    }

    friend BitVec operator^(const BitVec& a, const BitVec& b) {
        check_same(a, b);
        BitVec r(a.width_);
        for (std::size_t i = 0; i < a.words_.size(); ++i) r.words_[i] = a.words_[i] ^ b.words_[i];
        return r;
    }

    // ----- Dịch bit -----

    BitVec shl(unsigned n) const {
        BitVec r(width_);
        if (n >= width_) return r;
        const std::size_t ws = n / 64;
        const unsigned bs = n % 64;
        for (std::size_t i = ws; i < words_.size(); ++i) {
            std::uint64_t v = words_[i - ws] << bs;
            if (bs != 0 && i - ws >= 1) v |= words_[i - ws - 1] >> (64 - bs);
            r.words_[i] = v;
        }
        r.normalize();
        return r;
    }

    BitVec lshr(unsigned n) const {
        BitVec r(width_);
        if (n >= width_) return r;
        const std::size_t ws = n / 64;
        const unsigned bs = n % 64;
        const std::size_t cnt = words_.size();
        for (std::size_t i = 0; i + ws < cnt; ++i) {
            std::uint64_t v = words_[i + ws] >> bs;
            if (bs != 0 && i + ws + 1 < cnt) v |= words_[i + ws + 1] << (64 - bs);
            r.words_[i] = v;
        }
        r.normalize();
        return r;
    }

    // Dịch số học: bit dấu được giữ lại.
    BitVec ashr(unsigned n) const {
        bool neg = bit(width_ - 1);
        if (n >= width_) {
            BitVec r(width_);
            if (neg) r = ~r;
            return r;
        }
        BitVec r = lshr(n);
        if (neg) {
            for (unsigned k = width_ - n; k < width_; ++k) r.set_bit(k, true);
        }
        return r;
    }

    // ----- So sánh -----

    friend bool operator==(const BitVec& a, const BitVec& b) {
        return a.width_ == b.width_ && a.words_ == b.words_;
    }

    // So sánh không dấu.
    static bool ult(const BitVec& a, const BitVec& b) {
        check_same(a, b);
        for (std::size_t i = a.words_.size(); i-- > 0;) {
            if (a.words_[i] != b.words_[i]) return a.words_[i] < b.words_[i];
        }
        return false;
    }

    // So sánh có dấu (bù hai).
    static bool slt(const BitVec& a, const BitVec& b) {
        check_same(a, b);
        bool sa = a.bit(a.width_ - 1);
        bool sb = b.bit(b.width_ - 1);
        if (sa != sb) return sa;
        return ult(a, b);
    }

    // ----- Cắt, ghép, mở rộng -----

    // Bit [hi:lo] (gồm cả hai đầu), kết quả có độ rộng hi-lo+1.
    BitVec slice(unsigned hi, unsigned lo) const {
        if (hi < lo || hi >= width_) throw std::out_of_range("BitVec::slice: bad range");
        return lshr(lo).trunc(hi - lo + 1);
    }

    // Ghép: hi nằm trên, lo nằm dưới. Độ rộng = tổng.
    static BitVec concat(const BitVec& hi, const BitVec& lo) {
        unsigned w = hi.width_ + lo.width_;
        return (hi.zext(w).shl(lo.width_)) | lo.zext(w);
    }

    // Giữ w bit thấp (w <= width).
    BitVec trunc(unsigned w) const {
        if (w == 0 || w > width_) throw std::invalid_argument("BitVec::trunc: bad width");
        BitVec r(w);
        for (std::size_t i = 0; i < r.words_.size(); ++i) r.words_[i] = words_[i];
        r.normalize();
        return r;
    }

    // Mở rộng không dấu (thêm 0). Nếu w < width thì cắt.
    BitVec zext(unsigned w) const {
        if (w <= width_) return trunc(w);
        BitVec r(w);
        for (std::size_t i = 0; i < words_.size(); ++i) r.words_[i] = words_[i];
        return r;
    }

    // Mở rộng có dấu (sao chép bit dấu). Nếu w < width thì cắt.
    BitVec sext(unsigned w) const {
        if (w <= width_) return trunc(w);
        BitVec r = zext(w);
        if (bit(width_ - 1)) {
            for (unsigned k = width_; k < w; ++k) r.set_bit(k, true);
        }
        return r;
    }

private:
    unsigned width_;
    std::vector<std::uint64_t> words_;

    static std::size_t words_for(unsigned w) { return (static_cast<std::size_t>(w) + 63) / 64; }

    static std::uint64_t mask_low(unsigned n) {
        return n >= 64 ? ~std::uint64_t{0} : ((std::uint64_t{1} << n) - 1);
    }

    void normalize() {
        unsigned r = width_ % 64;
        if (r != 0) words_.back() &= mask_low(r);
    }

    static void check_same(const BitVec& a, const BitVec& b) {
        if (a.width_ != b.width_) throw std::invalid_argument("BitVec: width mismatch");
    }

    static BitVec add_with_carry(const BitVec& a, const BitVec& b, bool cin) {
        BitVec r(a.width_);
        u128 carry = cin ? 1 : 0;
        for (std::size_t i = 0; i < r.words_.size(); ++i) {
            u128 s = static_cast<u128>(a.words_[i]) + b.words_[i] + carry;
            r.words_[i] = static_cast<std::uint64_t>(s);
            carry = s >> 64;
        }
        r.normalize();
        return r;
    }
};

// ---------- Số điểm cố định Q(I.F), có dấu ----------
// Tổng độ rộng = I + F bit (gồm bit dấu trong I). Giá trị = raw / 2^F.
// + và - bọc theo độ rộng; saturating_add bão hòa; * làm tròn về gần nhất.

template <unsigned I, unsigned F>
struct Fixed {
    static_assert(I + F >= 1 && I + F <= 63, "Fixed: total width must be in [1, 63]");
    static constexpr unsigned width = I + F;

    std::int64_t raw = 0;

    static constexpr std::int64_t max_raw() { return (std::int64_t{1} << (width - 1)) - 1; }
    static constexpr std::int64_t min_raw() { return -(std::int64_t{1} << (width - 1)); }

    // Lấy width bit thấp của v rồi mở rộng dấu.
    static constexpr Fixed from_wide(__int128 v) {
        const u128 m = (static_cast<u128>(1) << width) - 1;
        u128 x = static_cast<u128>(v) & m;
        if ((x >> (width - 1)) & 1) x |= ~m;
        Fixed f;
        f.raw = static_cast<std::int64_t>(static_cast<std::uint64_t>(x));
        return f;
    }

    // Làm tròn về gần nhất, bão hòa khi ngoài miền.
    static Fixed from_double(double x) {
        double scaled = std::round(x * std::ldexp(1.0, static_cast<int>(F)));
        Fixed f;
        if (scaled >= static_cast<double>(max_raw())) {
            f.raw = max_raw();
        } else if (scaled <= static_cast<double>(min_raw())) {
            f.raw = min_raw();
        } else {
            f.raw = static_cast<std::int64_t>(scaled);
        }
        return f;
    }

    double to_double() const { return std::ldexp(static_cast<double>(raw), -static_cast<int>(F)); }

    constexpr Fixed operator+(Fixed o) const { return from_wide(static_cast<__int128>(raw) + o.raw); }
    constexpr Fixed operator-(Fixed o) const { return from_wide(static_cast<__int128>(raw) - o.raw); }

    constexpr Fixed operator*(Fixed o) const {
        __int128 p = static_cast<__int128>(raw) * o.raw;
        if constexpr (F > 0) {
            p = (p + (static_cast<__int128>(1) << (F - 1))) >> F;
        }
        return from_wide(p);
    }

    Fixed saturating_add(Fixed o) const {
        __int128 s = static_cast<__int128>(raw) + o.raw;
        Fixed f;
        if (s > max_raw()) {
            f.raw = max_raw();
        } else if (s < min_raw()) {
            f.raw = min_raw();
        } else {
            f.raw = static_cast<std::int64_t>(s);
        }
        return f;
    }

    friend constexpr auto operator<=>(const Fixed&, const Fixed&) = default;
};

// ---------- CRC tổng quát (mô hình Rocksoft) ----------
// width: 8..64; poly: không gồm bit cao; refin/refout: đảo bit đầu vào/đầu ra.

inline std::uint64_t crc(const std::vector<std::uint8_t>& data, unsigned width, std::uint64_t poly,
                         std::uint64_t init, bool refin, bool refout, std::uint64_t xorout) {
    if (width < 8 || width > 64) throw std::invalid_argument("crc: width must be in [8, 64]");
    const std::uint64_t mask = width == 64 ? ~std::uint64_t{0} : ((std::uint64_t{1} << width) - 1);
    std::uint64_t c = init & mask;
    for (std::uint8_t byte : data) {
        std::uint64_t b = refin ? bit_reverse(byte, 8) : byte;
        c ^= b << (width - 8);
        for (int k = 0; k < 8; ++k) {
            if ((c >> (width - 1)) & 1) {
                c = ((c << 1) ^ poly) & mask;
            } else {
                c = (c << 1) & mask;
            }
        }
    }
    if (refout) c = bit_reverse(c, width);
    return (c ^ xorout) & mask;
}

// ---------- Nhân trong GF(2^n) ----------
// poly gồm cả số hạng x^n (ví dụ AES: 0x11B với n = 8). n <= 62.

inline std::uint64_t gf2_mul(std::uint64_t a, std::uint64_t b, std::uint64_t poly, unsigned n) {
    if (n == 0 || n > 62) throw std::invalid_argument("gf2_mul: n must be in [1, 62]");
    const std::uint64_t hi = std::uint64_t{1} << n;
    a &= hi - 1;
    b &= hi - 1;
    std::uint64_t r = 0;
    while (b != 0) {
        if (b & 1) r ^= a;
        b >>= 1;
        a <<= 1;
        if (a & hi) a ^= poly;
    }
    return r;
}

}  // namespace vel::math
