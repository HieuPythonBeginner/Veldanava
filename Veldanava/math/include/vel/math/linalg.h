#pragma once
// Đại số tuyến tính: vector, ma trận cố định kích thước, định thức, nghịch đảo, giải hệ.

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <limits>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace vel::math {

template <typename T, std::size_t N>
struct Vec {
    static_assert(N >= 1, "Vec needs at least one component");
    std::array<T, N> v{};

    static constexpr std::size_t size() { return N; }
    constexpr T& operator[](std::size_t i) { return v[i]; }
    constexpr const T& operator[](std::size_t i) const { return v[i]; }

    friend constexpr Vec operator+(Vec a, const Vec& b) {
        for (std::size_t i = 0; i < N; ++i) a.v[i] += b.v[i];
        return a;
    }
    friend constexpr Vec operator-(Vec a, const Vec& b) {
        for (std::size_t i = 0; i < N; ++i) a.v[i] -= b.v[i];
        return a;
    }
    friend constexpr Vec operator-(Vec a) {
        for (std::size_t i = 0; i < N; ++i) a.v[i] = -a.v[i];
        return a;
    }
    friend constexpr Vec operator*(Vec a, T s) {
        for (std::size_t i = 0; i < N; ++i) a.v[i] *= s;
        return a;
    }
    friend constexpr Vec operator*(T s, Vec a) { return a * s; }
    friend constexpr Vec operator/(Vec a, T s) {
        for (std::size_t i = 0; i < N; ++i) a.v[i] /= s;
        return a;
    }
    friend constexpr bool operator==(const Vec& a, const Vec& b) = default;
};

template <typename T, std::size_t N>
constexpr T dot(const Vec<T, N>& a, const Vec<T, N>& b) {
    T s{};
    for (std::size_t i = 0; i < N; ++i) s += a[i] * b[i];
    return s;
}

template <typename T>
constexpr Vec<T, 3> cross(const Vec<T, 3>& a, const Vec<T, 3>& b) {
    return Vec<T, 3>{{a[1] * b[2] - a[2] * b[1],
                      a[2] * b[0] - a[0] * b[2],
                      a[0] * b[1] - a[1] * b[0]}};
}

template <typename T, std::size_t N>
constexpr T norm2(const Vec<T, N>& a) {
    return dot(a, a);
}

template <std::floating_point T, std::size_t N>
T norm(const Vec<T, N>& a) {
    return std::sqrt(norm2(a));
}

template <std::floating_point T, std::size_t N>
Vec<T, N> normalize(const Vec<T, N>& a) {
    T n = norm(a);
    if (n == T{0}) throw std::domain_error("normalize: zero-length vector");
    return a / n;
}

// Ma trận R x C, lưu theo hàng.
template <typename T, std::size_t R, std::size_t C>
struct Mat {
    static_assert(R >= 1 && C >= 1, "Mat needs non-zero dimensions");
    std::array<std::array<T, C>, R> a{};

    static constexpr std::size_t rows() { return R; }
    static constexpr std::size_t cols() { return C; }

    constexpr T& operator()(std::size_t r, std::size_t c) { return a[r][c]; }
    constexpr const T& operator()(std::size_t r, std::size_t c) const { return a[r][c]; }

    static constexpr Mat identity()
        requires(R == C)
    {
        Mat m{};
        for (std::size_t i = 0; i < R; ++i) m.a[i][i] = T{1};
        return m;
    }

    friend constexpr Mat operator+(Mat x, const Mat& y) {
        for (std::size_t i = 0; i < R; ++i)
            for (std::size_t j = 0; j < C; ++j) x.a[i][j] += y.a[i][j];
        return x;
    }
    friend constexpr Mat operator-(Mat x, const Mat& y) {
        for (std::size_t i = 0; i < R; ++i)
            for (std::size_t j = 0; j < C; ++j) x.a[i][j] -= y.a[i][j];
        return x;
    }
    friend constexpr Mat operator*(Mat x, T s) {
        for (std::size_t i = 0; i < R; ++i)
            for (std::size_t j = 0; j < C; ++j) x.a[i][j] *= s;
        return x;
    }
    friend constexpr Mat operator*(T s, Mat x) { return x * s; }
    friend constexpr bool operator==(const Mat& x, const Mat& y) = default;
};

// Nhân ma trận: (R x K) * (K x C) -> (R x C).
template <typename T, std::size_t R, std::size_t K, std::size_t C>
constexpr Mat<T, R, C> operator*(const Mat<T, R, K>& x, const Mat<T, K, C>& y) {
    Mat<T, R, C> r{};
    for (std::size_t i = 0; i < R; ++i)
        for (std::size_t j = 0; j < C; ++j) {
            T s{};
            for (std::size_t k = 0; k < K; ++k) s += x(i, k) * y(k, j);
            r(i, j) = s;
        }
    return r;
}

// Ma trận nhân vector cột: (R x C) * (C) -> (R).
template <typename T, std::size_t R, std::size_t C>
constexpr Vec<T, R> operator*(const Mat<T, R, C>& m, const Vec<T, C>& v) {
    Vec<T, R> r{};
    for (std::size_t i = 0; i < R; ++i) {
        T s{};
        for (std::size_t j = 0; j < C; ++j) s += m(i, j) * v[j];
        r[i] = s;
    }
    return r;
}

template <typename T, std::size_t R, std::size_t C>
constexpr Mat<T, C, R> transpose(const Mat<T, R, C>& m) {
    Mat<T, C, R> r{};
    for (std::size_t i = 0; i < R; ++i)
        for (std::size_t j = 0; j < C; ++j) r(j, i) = m(i, j);
    return r;
}

// Định thức ma trận vuông.
// - Kiểu nguyên: thuật toán Bareiss, kết quả chính xác, không sai số làm tròn.
// - Kiểu thực: khử Gauss với chọn trụ cột lớn nhất.
template <typename T, std::size_t N>
T determinant(Mat<T, N, N> m) {
    if constexpr (std::is_integral_v<T>) {
        T sign = 1;
        T prev = 1;
        for (std::size_t k = 0; k + 1 < N; ++k) {
            if (m(k, k) == 0) {
                std::size_t swap_row = k + 1;
                while (swap_row < N && m(swap_row, k) == 0) ++swap_row;
                if (swap_row == N) return 0;
                for (std::size_t j = 0; j < N; ++j) std::swap(m(k, j), m(swap_row, j));
                sign = -sign;
            }
            for (std::size_t i = k + 1; i < N; ++i)
                for (std::size_t j = k + 1; j < N; ++j)
                    m(i, j) = (m(i, j) * m(k, k) - m(i, k) * m(k, j)) / prev;
            prev = m(k, k);
        }
        return sign * m(N - 1, N - 1);
    } else {
        T det = 1;
        for (std::size_t k = 0; k < N; ++k) {
            std::size_t p = k;
            for (std::size_t i = k + 1; i < N; ++i)
                if (std::abs(m(i, k)) > std::abs(m(p, k))) p = i;
            if (m(p, k) == T{0}) return T{0};
            if (p != k) {
                for (std::size_t j = 0; j < N; ++j) std::swap(m(k, j), m(p, j));
                det = -det;
            }
            det *= m(k, k);
            for (std::size_t i = k + 1; i < N; ++i) {
                T f = m(i, k) / m(k, k);
                for (std::size_t j = k; j < N; ++j) m(i, j) -= f * m(k, j);
            }
        }
        return det;
    }
}

// Nghịch đảo bằng Gauss–Jordan. Trả về nullopt nếu ma trận suy biến (gần như).
template <std::floating_point T, std::size_t N>
std::optional<Mat<T, N, N>> inverse(Mat<T, N, N> m) {
    Mat<T, N, N> inv = Mat<T, N, N>::identity();
    const T tol = std::numeric_limits<T>::epsilon() * static_cast<T>(100);
    for (std::size_t k = 0; k < N; ++k) {
        std::size_t p = k;
        for (std::size_t i = k + 1; i < N; ++i)
            if (std::abs(m(i, k)) > std::abs(m(p, k))) p = i;
        if (std::abs(m(p, k)) <= tol) return std::nullopt;
        if (p != k) {
            for (std::size_t j = 0; j < N; ++j) {
                std::swap(m(k, j), m(p, j));
                std::swap(inv(k, j), inv(p, j));
            }
        }
        T d = m(k, k);
        for (std::size_t j = 0; j < N; ++j) {
            m(k, j) /= d;
            inv(k, j) /= d;
        }
        for (std::size_t i = 0; i < N; ++i) {
            if (i == k) continue;
            T f = m(i, k);
            for (std::size_t j = 0; j < N; ++j) {
                m(i, j) -= f * m(k, j);
                inv(i, j) -= f * inv(k, j);
            }
        }
    }
    return inv;
}

// Giải A x = b. Trả về nullopt nếu A suy biến.
template <std::floating_point T, std::size_t N>
std::optional<Vec<T, N>> solve(const Mat<T, N, N>& A, const Vec<T, N>& b) {
    auto inv = inverse(A);
    if (!inv) return std::nullopt;
    return *inv * b;
}

using Vec2d = Vec<double, 2>;
using Vec3d = Vec<double, 3>;
using Vec4d = Vec<double, 4>;
using Mat3d = Mat<double, 3, 3>;
using Mat4d = Mat<double, 4, 4>;

}  // namespace vel::math
