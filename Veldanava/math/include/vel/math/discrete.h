#pragma once
// Toán rời rạc: số nguyên, modular, số nguyên tố, tổ hợp, bit, đồ thị.
// Header-only, C++20. Dùng __int128 cho phép nhân 64-bit (GCC/Clang).

#include <bit>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <queue>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace vel::math {

using u128 = unsigned __int128;

// ---------- Số nguyên ----------

template <std::integral T>
constexpr T abs_val(T a) {
    if constexpr (std::is_signed_v<T>) {
        return a < 0 ? static_cast<T>(-a) : a;
    } else {
        return a;
    }
}

template <std::integral T>
constexpr T gcd(T a, T b) {
    a = abs_val(a);
    b = abs_val(b);
    while (b != 0) {
        T t = a % b;
        a = b;
        b = t;
    }
    return a;
}

template <std::integral T>
constexpr T lcm(T a, T b) {
    if (a == 0 || b == 0) return 0;
    return abs_val(static_cast<T>(a / gcd(a, b) * b));
}

struct ExtGcd {
    std::int64_t g;  // gcd(a, b) >= 0
    std::int64_t x;  // hệ số Bezout: a*x + b*y = g
    std::int64_t y;
};

constexpr ExtGcd ext_gcd(std::int64_t a, std::int64_t b) {
    std::int64_t x0 = 1, y0 = 0, x1 = 0, y1 = 1;
    while (b != 0) {
        std::int64_t q = a / b;
        std::int64_t t = a - q * b;
        a = b;
        b = t;
        t = x0 - q * x1;
        x0 = x1;
        x1 = t;
        t = y0 - q * y1;
        y0 = y1;
        y1 = t;
    }
    if (a < 0) {
        a = -a;
        x0 = -x0;
        y0 = -y0;
    }
    return {a, x0, y0};
}

// Số dư không âm, m > 0.
constexpr std::int64_t mod(std::int64_t a, std::int64_t m) {
    if (m <= 0) throw std::invalid_argument("mod: m must be > 0");
    std::int64_t r = a % m;
    return r < 0 ? r + m : r;
}

// ---------- Số học modular (a, b đã nằm trong [0, m)) ----------

constexpr std::uint64_t mod_add(std::uint64_t a, std::uint64_t b, std::uint64_t m) {
    return static_cast<std::uint64_t>((static_cast<u128>(a) + b) % m);
}

constexpr std::uint64_t mod_sub(std::uint64_t a, std::uint64_t b, std::uint64_t m) {
    return static_cast<std::uint64_t>((static_cast<u128>(a) + m - b) % m);
}

constexpr std::uint64_t mod_mul(std::uint64_t a, std::uint64_t b, std::uint64_t m) {
    return static_cast<std::uint64_t>((static_cast<u128>(a) * b) % m);
}

constexpr std::uint64_t mod_pow(std::uint64_t base, std::uint64_t exp, std::uint64_t m) {
    if (m == 1) return 0;
    std::uint64_t result = 1;
    base %= m;
    while (exp != 0) {
        if (exp & 1) result = mod_mul(result, base, m);
        base = mod_mul(base, base, m);
        exp >>= 1;
    }
    return result;
}

// Nghịch đảo modular: a*x ≡ 1 (mod m). Trả về nullopt nếu gcd(a, m) != 1.
constexpr std::optional<std::uint64_t> mod_inv(std::int64_t a, std::int64_t m) {
    ExtGcd r = ext_gcd(mod(a, m), m);
    if (r.g != 1) return std::nullopt;
    return static_cast<std::uint64_t>(mod(r.x, m));
}

// ---------- Số nguyên tố ----------

// Miller–Rabin xác định, đúng cho mọi n < 2^64.
inline bool is_prime(std::uint64_t n) {
    if (n < 2) return false;
    constexpr std::uint64_t bases[] = {2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37};
    for (std::uint64_t p : bases) {
        if (n % p == 0) return n == p;
    }
    std::uint64_t d = n - 1;
    int s = 0;
    while ((d & 1) == 0) {
        d >>= 1;
        ++s;
    }
    for (std::uint64_t a : bases) {
        std::uint64_t x = mod_pow(a, d, n);
        if (x == 1 || x == n - 1) continue;
        bool composite = true;
        for (int r = 1; r < s; ++r) {
            x = mod_mul(x, x, n);
            if (x == n - 1) {
                composite = false;
                break;
            }
        }
        if (composite) return false;
    }
    return true;
}

// Sàng Eratosthenes: mọi số nguyên tố <= n.
inline std::vector<std::uint32_t> primes_upto(std::uint32_t n) {
    std::vector<std::uint32_t> out;
    if (n < 2) return out;
    std::vector<bool> composite(static_cast<std::size_t>(n) + 1, false);
    for (std::uint64_t i = 2; i <= n; ++i) {
        if (composite[i]) continue;
        out.push_back(static_cast<std::uint32_t>(i));
        for (std::uint64_t j = i * i; j <= n; j += i) composite[j] = true;
    }
    return out;
}

// ---------- Tổ hợp ----------

inline std::uint64_t checked_u64(u128 v, const char* what) {
    if (v > std::numeric_limits<std::uint64_t>::max()) throw std::overflow_error(what);
    return static_cast<std::uint64_t>(v);
}

inline std::uint64_t factorial(unsigned n) {
    u128 r = 1;
    for (unsigned i = 2; i <= n; ++i) {
        r = checked_u64(r * i, "factorial overflow");
    }
    return static_cast<std::uint64_t>(r);
}

inline std::uint64_t binomial(unsigned n, unsigned k) {
    if (k > n) return 0;
    if (k > n - k) k = n - k;
    u128 r = 1;
    for (unsigned i = 1; i <= k; ++i) {
        // r * (n-k+i) luôn chia hết cho i (C(n-k+i, i) là số nguyên).
        r = r * (n - k + i) / i;
        checked_u64(r, "binomial overflow");
    }
    return static_cast<std::uint64_t>(r);
}

// ---------- Căn nguyên, bit ----------

inline std::uint64_t isqrt(std::uint64_t n) {
    auto r = static_cast<std::uint64_t>(std::sqrt(static_cast<long double>(n)));
    while (static_cast<u128>(r) * r > n) --r;
    while (static_cast<u128>(r + 1) * (r + 1) <= n) ++r;
    return r;
}

constexpr std::uint64_t gray_encode(std::uint64_t x) { return x ^ (x >> 1); }

constexpr std::uint64_t gray_decode(std::uint64_t g) {
    std::uint64_t x = g;
    for (unsigned s = 1; s < 64; s <<= 1) x ^= x >> s;
    return x;
}

// Đảo thứ tự `width` bit thấp của x.
constexpr std::uint64_t bit_reverse(std::uint64_t x, unsigned width) {
    std::uint64_t r = 0;
    for (unsigned i = 0; i < width; ++i) {
        r = (r << 1) | ((x >> i) & 1);
    }
    return r;
}

// ---------- Đồ thị (dùng cho thứ tự netlist, phát hiện vòng lặp tổ hợp, DAG tác vụ) ----------

struct Edge {
    std::size_t from;
    std::size_t to;
};

// Sắp xếp topo (Kahn). Trả về nullopt nếu có chu trình.
inline std::optional<std::vector<std::size_t>> topo_sort(std::size_t n, const std::vector<Edge>& edges) {
    std::vector<std::vector<std::size_t>> adj(n);
    std::vector<std::size_t> indeg(n, 0);
    for (const Edge& e : edges) {
        if (e.from >= n || e.to >= n) throw std::out_of_range("topo_sort: vertex out of range");
        adj[e.from].push_back(e.to);
        ++indeg[e.to];
    }
    std::queue<std::size_t> q;
    for (std::size_t v = 0; v < n; ++v) {
        if (indeg[v] == 0) q.push(v);
    }
    std::vector<std::size_t> order;
    order.reserve(n);
    while (!q.empty()) {
        std::size_t u = q.front();
        q.pop();
        order.push_back(u);
        for (std::size_t v : adj[u]) {
            if (--indeg[v] == 0) q.push(v);
        }
    }
    if (order.size() != n) return std::nullopt;
    return order;
}

// Khoảng cách BFS (số cạnh) từ src trong đồ thị có hướng; -1 nếu không tới được.
inline std::vector<long long> bfs_distance(std::size_t n, const std::vector<Edge>& edges, std::size_t src) {
    std::vector<std::vector<std::size_t>> adj(n);
    for (const Edge& e : edges) {
        if (e.from >= n || e.to >= n) throw std::out_of_range("bfs_distance: vertex out of range");
        adj[e.from].push_back(e.to);
    }
    std::vector<long long> dist(n, -1);
    if (src >= n) throw std::out_of_range("bfs_distance: src out of range");
    std::queue<std::size_t> q;
    dist[src] = 0;
    q.push(src);
    while (!q.empty()) {
        std::size_t u = q.front();
        q.pop();
        for (std::size_t v : adj[u]) {
            if (dist[v] < 0) {
                dist[v] = dist[u] + 1;
                q.push(v);
            }
        }
    }
    return dist;
}

}  // namespace vel::math
