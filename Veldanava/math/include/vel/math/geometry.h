#pragma once
// Hình học: 2D (định hướng, giao đoạn, đa giác, bao lồi), 3D (tia, cầu, mặt phẳng,
// hộp bao, tam giác), và ma trận biến đổi 4x4 kiểu đồ họa.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <vector>

#include "linalg.h"

namespace vel::math {

using V2 = Vec2d;
using V3 = Vec3d;
using M4 = Mat4d;

// ---------- 2D ----------

constexpr double cross2(V2 a, V2 b) { return a[0] * b[1] - a[1] * b[0]; }

// > 0: c nằm bên trái đường a→b; < 0: bên phải; = 0: thẳng hàng.
constexpr double orient(V2 a, V2 b, V2 c) { return cross2(b - a, c - a); }

// Diện tích đa giác (công thức dây giày), luôn không âm.
inline double polygon_area(const std::vector<V2>& poly) {
    if (poly.size() < 3) return 0.0;
    double s = 0.0;
    for (std::size_t i = 0; i < poly.size(); ++i) {
        s += cross2(poly[i], poly[(i + 1) % poly.size()]);
    }
    return std::abs(s) * 0.5;
}

namespace detail {
inline bool on_segment(V2 p, V2 q, V2 r) {
    return std::min(p[0], r[0]) <= q[0] && q[0] <= std::max(p[0], r[0]) &&
           std::min(p[1], r[1]) <= q[1] && q[1] <= std::max(p[1], r[1]);
}
}  // namespace detail

// Hai đoạn thẳng [p1,p2] và [q1,q2] có giao nhau không (kể cả chạm đầu mút).
inline bool segments_intersect(V2 p1, V2 p2, V2 q1, V2 q2) {
    double d1 = orient(q1, q2, p1);
    double d2 = orient(q1, q2, p2);
    double d3 = orient(p1, p2, q1);
    double d4 = orient(p1, p2, q2);
    if (((d1 > 0 && d2 < 0) || (d1 < 0 && d2 > 0)) && ((d3 > 0 && d4 < 0) || (d3 < 0 && d4 > 0))) {
        return true;
    }
    if (d1 == 0 && detail::on_segment(q1, p1, q2)) return true;
    if (d2 == 0 && detail::on_segment(q1, p2, q2)) return true;
    if (d3 == 0 && detail::on_segment(p1, q1, p2)) return true;
    if (d4 == 0 && detail::on_segment(p1, q2, p2)) return true;
    return false;
}

// Giao điểm của hai đường thẳng (không phải đoạn). nullopt nếu song song.
inline std::optional<V2> line_intersection(V2 p1, V2 p2, V2 q1, V2 q2) {
    V2 r = p2 - p1;
    V2 s = q2 - q1;
    double denom = cross2(r, s);
    if (denom == 0.0) return std::nullopt;
    double t = cross2(q1 - p1, s) / denom;
    return p1 + r * t;
}

// Điểm p nằm trong (hoặc trên cạnh) tam giác abc, bất kể hướng.
inline bool point_in_triangle(V2 p, V2 a, V2 b, V2 c) {
    double d1 = orient(a, b, p);
    double d2 = orient(b, c, p);
    double d3 = orient(c, a, p);
    bool has_neg = d1 < 0 || d2 < 0 || d3 < 0;
    bool has_pos = d1 > 0 || d2 > 0 || d3 > 0;
    return !(has_neg && has_pos);
}

// Bao lồi (thuật toán monotone chain), ngược chiều kim đồng hồ, bỏ điểm thẳng hàng.
inline std::vector<V2> convex_hull(std::vector<V2> pts) {
    std::sort(pts.begin(), pts.end(), [](const V2& a, const V2& b) {
        return a[0] != b[0] ? a[0] < b[0] : a[1] < b[1];
    });
    pts.erase(std::unique(pts.begin(), pts.end()), pts.end());
    const std::size_t n = pts.size();
    if (n < 3) return pts;
    std::vector<V2> h(2 * n);
    std::size_t k = 0;
    for (std::size_t i = 0; i < n; ++i) {
        while (k >= 2 && orient(h[k - 2], h[k - 1], pts[i]) <= 0) --k;
        h[k++] = pts[i];
    }
    for (std::size_t i = n - 1, t = k + 1; i > 0; --i) {
        while (k >= t && orient(h[k - 2], h[k - 1], pts[i - 1]) <= 0) --k;
        h[k++] = pts[i - 1];
    }
    h.resize(k - 1);
    return h;
}

// ---------- 3D ----------

struct Ray {
    V3 origin;
    V3 dir;  // không nhất thiết chuẩn hóa
};

struct Sphere {
    V3 center;
    double radius;
};

// Mặt phẳng: dot(n, x) = d
struct Plane {
    V3 normal;
    double d;
};

struct AABB {
    V3 lo;
    V3 hi;
};

struct Triangle {
    V3 a, b, c;
};

inline constexpr double kEps = 1e-12;

// Khoảng t >= 0 gần nhất tới cầu, nếu tia cắt cầu.
inline std::optional<double> ray_sphere(const Ray& r, const Sphere& s) {
    V3 oc = r.origin - s.center;
    double a = dot(r.dir, r.dir);
    double hb = dot(oc, r.dir);
    double c = dot(oc, oc) - s.radius * s.radius;
    double disc = hb * hb - a * c;
    if (disc < 0) return std::nullopt;
    double sq = std::sqrt(disc);
    double t1 = (-hb - sq) / a;
    double t2 = (-hb + sq) / a;
    if (t1 >= 0) return t1;
    if (t2 >= 0) return t2;
    return std::nullopt;
}

inline std::optional<double> ray_plane(const Ray& r, const Plane& p) {
    double denom = dot(p.normal, r.dir);
    if (std::abs(denom) < kEps) return std::nullopt;
    double t = (p.d - dot(p.normal, r.origin)) / denom;
    if (t < 0) return std::nullopt;
    return t;
}

// Möller–Trumbore.
inline std::optional<double> ray_triangle(const Ray& r, const Triangle& tri) {
    V3 e1 = tri.b - tri.a;
    V3 e2 = tri.c - tri.a;
    V3 p = cross(r.dir, e2);
    double det = dot(e1, p);
    if (std::abs(det) < kEps) return std::nullopt;
    double inv = 1.0 / det;
    V3 s = r.origin - tri.a;
    double u = dot(s, p) * inv;
    if (u < 0 || u > 1) return std::nullopt;
    V3 q = cross(s, e1);
    double v = dot(r.dir, q) * inv;
    if (v < 0 || u + v > 1) return std::nullopt;
    double t = dot(e2, q) * inv;
    if (t < 0) return std::nullopt;
    return t;
}

// Phương pháp slab. Trả về t vào hộp (hoặc ra khỏi hộp nếu tia bắt đầu bên trong).
inline std::optional<double> ray_aabb(const Ray& r, const AABB& box) {
    double tmin = -std::numeric_limits<double>::infinity();
    double tmax = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < 3; ++i) {
        if (std::abs(r.dir[i]) < kEps) {
            if (r.origin[i] < box.lo[i] || r.origin[i] > box.hi[i]) return std::nullopt;
        } else {
            double t1 = (box.lo[i] - r.origin[i]) / r.dir[i];
            double t2 = (box.hi[i] - r.origin[i]) / r.dir[i];
            if (t1 > t2) std::swap(t1, t2);
            tmin = std::max(tmin, t1);
            tmax = std::min(tmax, t2);
            if (tmin > tmax) return std::nullopt;
        }
    }
    if (tmax < 0) return std::nullopt;
    return tmin >= 0 ? tmin : tmax;
}

// ---------- Ma trận biến đổi 4x4 (kiểu đồ họa, cột vector, OpenGL) ----------

inline M4 translate(V3 t) {
    M4 m = M4::identity();
    m(0, 3) = t[0];
    m(1, 3) = t[1];
    m(2, 3) = t[2];
    return m;
}

inline M4 scale(V3 s) {
    M4 m = M4::identity();
    m(0, 0) = s[0];
    m(1, 1) = s[1];
    m(2, 2) = s[2];
    return m;
}

inline M4 rotate_x(double rad) {
    M4 m = M4::identity();
    double c = std::cos(rad), s = std::sin(rad);
    m(1, 1) = c;
    m(1, 2) = -s;
    m(2, 1) = s;
    m(2, 2) = c;
    return m;
}

inline M4 rotate_y(double rad) {
    M4 m = M4::identity();
    double c = std::cos(rad), s = std::sin(rad);
    m(0, 0) = c;
    m(0, 2) = s;
    m(2, 0) = -s;
    m(2, 2) = c;
    return m;
}

inline M4 rotate_z(double rad) {
    M4 m = M4::identity();
    double c = std::cos(rad), s = std::sin(rad);
    m(0, 0) = c;
    m(0, 1) = -s;
    m(1, 0) = s;
    m(1, 1) = c;
    return m;
}

// Ma trận nhìn (camera). Trục: x=phải, y=lên, z hướng về phía người nhìn.
inline M4 look_at(V3 eye, V3 target, V3 up) {
    V3 f = normalize(target - eye);
    V3 s = normalize(cross(f, up));
    V3 u = cross(s, f);
    M4 m = M4::identity();
    for (std::size_t j = 0; j < 3; ++j) {
        m(0, j) = s[j];
        m(1, j) = u[j];
        m(2, j) = -f[j];
    }
    m(0, 3) = -dot(s, eye);
    m(1, 3) = -dot(u, eye);
    m(2, 3) = dot(f, eye);
    return m;
}

// Phép chiếu phối cảnh OpenGL (NDC z trong [-1, 1]). fovy tính bằng radian.
inline M4 perspective(double fovy, double aspect, double znear, double zfar) {
    M4 m{};
    double f = 1.0 / std::tan(fovy / 2.0);
    m(0, 0) = f / aspect;
    m(1, 1) = f;
    m(2, 2) = (zfar + znear) / (znear - zfar);
    m(2, 3) = 2.0 * zfar * znear / (znear - zfar);
    m(3, 2) = -1.0;
    return m;
}

// Biến đổi điểm (w=1), có chia phối cảnh.
inline V3 transform_point(const M4& m, V3 p) {
    Vec4d h = m * Vec4d{{p[0], p[1], p[2], 1.0}};
    if (h[3] != 0.0) return V3{{h[0] / h[3], h[1] / h[3], h[2] / h[3]}};
    return V3{{h[0], h[1], h[2]}};
}

// Biến đổi hướng (w=0), bỏ qua tịnh tiến.
inline V3 transform_dir(const M4& m, V3 d) {
    Vec4d h = m * Vec4d{{d[0], d[1], d[2], 0.0}};
    return V3{{h[0], h[1], h[2]}};
}

}  // namespace vel::math
