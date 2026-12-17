// Kiểm thử nền toán dùng chung (discrete, linalg, geometry, bitvec).
// Build: cmake target vel_math_tests. Trả về 0 nếu mọi kiểm tra đúng.

#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>

#include "vel/math/all.h"

using namespace vel::math;

static int g_fail = 0;
static int g_pass = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (cond) {                                                              \
            ++g_pass;                                                            \
        } else {                                                                 \
            ++g_fail;                                                            \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
        }                                                                        \
    } while (0)

static bool near(double a, double b, double eps = 1e-9) { return std::fabs(a - b) <= eps; }

static void test_discrete() {
    std::printf("[discrete]\n");
    CHECK(gcd(12, 18) == 6);
    CHECK(gcd(-12, 18) == 6);
    CHECK(lcm(4, 6) == 12);
    CHECK(lcm(0, 5) == 0);

    ExtGcd e = ext_gcd(240, 46);
    CHECK(e.g == 2);
    CHECK(240 * e.x + 46 * e.y == e.g);

    CHECK(mod(-7, 5) == 3);
    CHECK(mod_inv(3, 11).value() == 4);  // 3*4 = 12 = 1 (mod 11)
    CHECK(!mod_inv(2, 4).has_value());   // gcd = 2
    CHECK(mod_pow(2, 10, 1000) == 24);
    CHECK(mod_pow(7, 0, 13) == 1);
    CHECK(mod_mul(0xFFFFFFFFFFFFFFFFULL, 0xFFFFFFFFFFFFFFFFULL, 1000000007ULL) ==
          ((static_cast<u128>(0xFFFFFFFFFFFFFFFFULL) * 0xFFFFFFFFFFFFFFFFULL) % 1000000007ULL));

    CHECK(is_prime(2));
    CHECK(!is_prime(1));
    CHECK(!is_prime(561));                 // Carmichael
    CHECK(is_prime((1ULL << 61) - 1));     // Mersenne prime
    CHECK(!is_prime((1ULL << 61) + 1));
    CHECK(primes_upto(30).size() == 10);
    CHECK(primes_upto(1).empty());

    CHECK(factorial(20) == 2432902008176640000ULL);
    CHECK(binomial(5, 2) == 10);
    CHECK(binomial(50, 25) == 126410606437752ULL);
    CHECK(binomial(3, 5) == 0);
    bool overflow_thrown = false;
    try {
        (void)factorial(21);
    } catch (const std::overflow_error&) {
        overflow_thrown = true;
    }
    CHECK(overflow_thrown);

    CHECK(isqrt(99) == 9);
    CHECK(isqrt(100) == 10);
    CHECK(isqrt(0xFFFFFFFFFFFFFFFFULL) == 4294967295ULL);

    bool gray_ok = true;
    for (std::uint64_t x = 0; x < 1000; ++x) {
        gray_ok = gray_ok && gray_decode(gray_encode(x)) == x;
    }
    CHECK(gray_ok);
    CHECK(gray_encode(2) == 3);
    CHECK(bit_reverse(0b0011, 4) == 0b1100);

    // Đồ thị
    std::vector<Edge> dag = {{0, 1}, {0, 2}, {1, 3}, {2, 3}};
    auto order = topo_sort(4, dag);
    CHECK(order.has_value());
    if (order) {
        auto pos = [&](std::size_t v) {
            for (std::size_t i = 0; i < order->size(); ++i)
                if ((*order)[i] == v) return i;
            return order->size();
        };
        CHECK(pos(0) < pos(1) && pos(0) < pos(2) && pos(1) < pos(3) && pos(2) < pos(3));
    }
    std::vector<Edge> cyc = {{0, 1}, {1, 2}, {2, 0}};
    CHECK(!topo_sort(3, cyc).has_value());  // vòng lặp tổ hợp sẽ bị phát hiện như vậy

    auto dist = bfs_distance(4, dag, 0);
    CHECK(dist[0] == 0 && dist[1] == 1 && dist[3] == 2);
    auto dist2 = bfs_distance(4, dag, 3);
    CHECK(dist2[0] == -1);
}

static void test_linalg() {
    std::printf("[linalg]\n");
    Vec3d a{{1, 0, 0}}, b{{0, 1, 0}};
    CHECK(cross(a, b) == (Vec3d{{0, 0, 1}}));
    CHECK(dot(Vec3d{{1, 2, 3}}, Vec3d{{4, 5, 6}}) == 32.0);
    CHECK(near(norm(Vec3d{{3, 4, 0}}), 5.0));
    CHECK(near(normalize(Vec3d{{0, 0, 2}})[2], 1.0));

    Mat<int, 2, 2> A{{{{1, 2}, {3, 4}}}};
    CHECK(determinant(A) == -2);
    Mat<double, 2, 2> Ad{{{{1, 2}, {3, 4}}}};
    CHECK(near(determinant(Ad), -2.0));

    Mat<int, 3, 3> B{{{{2, 0, 1}, {1, 3, 2}, {1, 1, 2}}}};
    CHECK(determinant(B) == 6);
    Mat<int, 2, 2> P{{{{0, 1}, {1, 0}}}};  // cần đổi hàng (pivot 0)
    CHECK(determinant(P) == -1);

    Mat<double, 2, 2> M{{{{4, 7}, {2, 6}}}};
    auto inv = inverse(M);
    CHECK(inv.has_value());
    if (inv) {
        CHECK(near((*inv)(0, 0), 0.6));
        CHECK(near((*inv)(0, 1), -0.7));
        CHECK(near((*inv)(1, 0), -0.2));
        CHECK(near((*inv)(1, 1), 0.4));
        Mat<double, 2, 2> I = M * (*inv);
        CHECK(near(I(0, 0), 1) && near(I(1, 1), 1) && near(I(0, 1), 0) && near(I(1, 0), 0));
    }
    Mat<double, 2, 2> S{{{{1, 2}, {2, 4}}}};
    CHECK(!inverse(S).has_value());

    Mat<double, 2, 2> Sys{{{{2, 1}, {1, 3}}}};
    auto x = solve(Sys, Vec2d{{3, 5}});
    CHECK(x.has_value());
    if (x) {
        CHECK(near((*x)[0], 0.8));
        CHECK(near((*x)[1], 1.4));
    }

    Mat<int, 2, 3> R{{{{1, 2, 3}, {4, 5, 6}}}};
    Mat<int, 3, 2> Rt = transpose(R);
    CHECK(Rt(2, 1) == 6);
    Mat<int, 3, 3> I3 = Mat<int, 3, 3>::identity();
    using M3i = Mat<int, 3, 3>;
    M3i nine{{{{1, 2, 3}, {4, 5, 6}, {7, 8, 9}}}};
    CHECK((I3 * nine) == nine);
    CHECK((Mat<int, 2, 2>{{{{1, 0}, {0, 1}}}} * Vec<int, 2>{{5, 7}}) == (Vec<int, 2>{{5, 7}}));
}

static void test_geometry() {
    std::printf("[geometry]\n");
    CHECK(orient({0, 0}, {1, 0}, {0, 1}) > 0);
    CHECK(orient({0, 0}, {1, 0}, {0, -1}) < 0);
    CHECK(orient({0, 0}, {1, 1}, {2, 2}) == 0);

    CHECK(segments_intersect({0, 0}, {2, 2}, {0, 2}, {2, 0}));
    CHECK(!segments_intersect({0, 0}, {1, 0}, {0, 1}, {1, 1}));   // song song
    CHECK(segments_intersect({0, 0}, {1, 0}, {1, 0}, {2, 0}));    // chạm đầu mút
    CHECK(!segments_intersect({0, 0}, {1, 0}, {2, 0}, {3, 0}));   // thẳng hàng, không chồng

    auto p = line_intersection({0, 0}, {2, 2}, {0, 2}, {2, 0});
    CHECK(p.has_value() && near((*p)[0], 1) && near((*p)[1], 1));
    CHECK(!line_intersection({0, 0}, {1, 0}, {0, 1}, {1, 1}).has_value());

    std::vector<V2> sq = {{0, 0}, {2, 0}, {2, 2}, {0, 2}};
    CHECK(near(polygon_area(sq), 4.0));
    CHECK(point_in_triangle({0.5, 0.5}, {0, 0}, {2, 0}, {0, 2}));
    CHECK(!point_in_triangle({2, 2}, {0, 0}, {2, 0}, {0, 2}));

    std::vector<V2> pts = {{0, 0}, {2, 0}, {2, 2}, {0, 2}, {1, 1}, {1, 0}};
    auto hull = convex_hull(pts);
    CHECK(hull.size() == 4);
    CHECK(near(polygon_area(hull), 4.0));

    Ray r{{0, 0, -5}, {0, 0, 1}};
    auto ts = ray_sphere(r, Sphere{{0, 0, 0}, 1});
    CHECK(ts.has_value() && near(*ts, 4.0));
    CHECK(!ray_sphere(Ray{{0, 5, -5}, {0, 0, 1}}, Sphere{{0, 0, 0}, 1}).has_value());

    Triangle tri{{-1, -1, 0}, {1, -1, 0}, {0, 1, 0}};
    auto tt = ray_triangle(Ray{{0, 0, -1}, {0, 0, 1}}, tri);
    CHECK(tt.has_value() && near(*tt, 1.0));
    CHECK(!ray_triangle(Ray{{5, 5, -1}, {0, 0, 1}}, tri).has_value());

    auto tp = ray_plane(Ray{{0, 0, -2}, {0, 0, 1}}, Plane{{0, 0, 1}, 0});
    CHECK(tp.has_value() && near(*tp, 2.0));
    CHECK(!ray_plane(Ray{{0, 0, -2}, {0, 0, -1}}, Plane{{0, 0, 1}, 0}).has_value());

    AABB box{{0, 0, 0}, {1, 1, 1}};
    auto tb = ray_aabb(Ray{{-1, 0.5, 0.5}, {1, 0, 0}}, box);
    CHECK(tb.has_value() && near(*tb, 1.0));
    auto tin = ray_aabb(Ray{{0.5, 0.5, 0.5}, {1, 0, 0}}, box);  // bắt đầu bên trong
    CHECK(tin.has_value() && near(*tin, 0.5));
    CHECK(!ray_aabb(Ray{{-1, 5, 0.5}, {1, 0, 0}}, box).has_value());
}

static void test_transforms() {
    std::printf("[transforms]\n");
    V3 q = transform_point(translate({1, 2, 3}), {1, 1, 1});
    CHECK(near(q[0], 2) && near(q[1], 3) && near(q[2], 4));

    V3 r = transform_point(rotate_z(std::numbers::pi / 2), {1, 0, 0});
    CHECK(near(r[0], 0, 1e-12) && near(r[1], 1, 1e-12));

    V3 s = transform_dir(translate({5, 5, 5}), {1, 0, 0});  // hướng không bị tịnh tiến
    CHECK(near(s[0], 1) && near(s[1], 0) && near(s[3 - 1], 0));

    M4 view = look_at({0, 0, 5}, {0, 0, 0}, {0, 1, 0});
    V3 v = transform_point(view, {0, 0, 0});
    CHECK(near(v[0], 0) && near(v[1], 0) && near(v[2], -5));

    M4 proj = perspective(std::numbers::pi / 2, 1.0, 1.0, 100.0);
    V3 n = transform_point(proj, {0, 0, -1});  // mặt near
    CHECK(near(n[2], -1, 1e-9));
    V3 f = transform_point(proj, {0, 0, -100});  // mặt far
    CHECK(near(f[2], 1, 1e-9));

    V3 sc = transform_point(scale({2, 3, 4}), {1, 1, 1});
    CHECK(near(sc[0], 2) && near(sc[1], 3) && near(sc[2], 4));
    M4 rx = rotate_x(0.3), ry = rotate_y(0.3);
    CHECK(near(determinant(Mat3d{{{{rx(0, 0), rx(0, 1), rx(0, 2)}, {rx(1, 0), rx(1, 1), rx(1, 2)}, {rx(2, 0), rx(2, 1), rx(2, 2)}}}}), 1.0, 1e-9));
    (void)ry;
}

static void test_bitvec() {
    std::printf("[bitvec]\n");
    BitVec a(8, 250), b(8, 10);
    CHECK((a + b) == BitVec(8, 4));          // 250 + 10 bọc về 4
    CHECK((BitVec(8, 5) - BitVec(8, 10)) == BitVec(8, 251));
    CHECK((BitVec(8, 20) * BitVec(8, 20)) == BitVec(8, 144));  // 400 mod 256
    CHECK((~BitVec(4, 0b0101)) == BitVec(4, 0b1010));

    CHECK(BitVec(8, 1).shl(7) == BitVec(8, 128));
    CHECK(BitVec(8, 1).shl(8) == BitVec(8, 0));
    CHECK(BitVec(8, 128).lshr(3) == BitVec(8, 16));
    CHECK(BitVec(8, 0x80).ashr(2) == BitVec(8, 0xE0));
    CHECK(BitVec(8, 0x80).ashr(9) == BitVec(8, 0xFF));

    CHECK(BitVec::slt(BitVec(8, 0x80), BitVec(8, 1)));   // -128 < 1
    CHECK(!BitVec::ult(BitVec(8, 0x80), BitVec(8, 1)));  // 128 > 1 không dấu
    CHECK(BitVec(8, 0xFF).to_i64() == -1);

    CHECK(BitVec(8, 0xAB).slice(7, 4) == BitVec(4, 0xA));
    CHECK(BitVec(8, 0xAB).slice(3, 0) == BitVec(4, 0xB));
    CHECK(BitVec::concat(BitVec(4, 0xA), BitVec(4, 0xB)) == BitVec(8, 0xAB));
    CHECK(BitVec(8, 0x80).sext(16) == BitVec(16, 0xFF80));
    CHECK(BitVec(8, 0x80).zext(16) == BitVec(16, 0x0080));
    CHECK(BitVec(16, 0xABCD).trunc(8) == BitVec(8, 0xCD));
    CHECK(BitVec(12, 0xABC).to_hex() == "abc");
    CHECK(BitVec(5, 0b10110).to_bin() == "10110");

    // Độ rộng vượt 64 bit: cộng có nhớ qua ranh giới word.
    BitVec all_ones = BitVec::from_words(100, {~std::uint64_t{0}, (std::uint64_t{1} << 36) - 1});
    CHECK((all_ones + BitVec(100, 1)).is_zero());
    CHECK((BitVec(100, 1) - BitVec(100, 2)) == all_ones);
    BitVec big = BitVec(100, std::uint64_t{1} << 63) * BitVec(100, 2);  // 2^64
    CHECK(big.bit(64) && !big.bit(63));
    CHECK(BitVec(100, 1).shl(99).bit(99));
    CHECK(BitVec(100, 1).shl(99).lshr(99) == BitVec(100, 1));
    CHECK(BitVec(100, 0).sext(120).width() == 120);

    bool width_mismatch = false;
    try {
        (void)(BitVec(8, 1) + BitVec(4, 1));
    } catch (const std::invalid_argument&) {
        width_mismatch = true;
    }
    CHECK(width_mismatch);
}

static void test_hardware_math() {
    std::printf("[hardware]\n");
    using Q44 = Fixed<4, 4>;  // 8 bit, Q4.4
    Q44 a = Q44::from_double(1.5), b = Q44::from_double(2.25);
    CHECK(a.raw == 24);
    CHECK(near(a.to_double(), 1.5));
    CHECK(near((a * b).to_double(), 3.375));
    CHECK(near((Q44::from_double(7.9375) + Q44::from_double(1.0)).to_double(), -7.0625));  // bọc
    CHECK(Q44::from_double(100.0).raw == 127);                                           // bão hòa
    CHECK(Q44::from_double(-100.0).raw == -128);
    CHECK(Q44::from_double(7.9375).saturating_add(Q44::from_double(1.0)).raw == 127);
    CHECK(a < b);

    // CRC: giá trị kiểm tra chuẩn của "123456789"
    std::vector<std::uint8_t> msg = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    CHECK(crc(msg, 32, 0x04C11DB7, 0xFFFFFFFF, true, true, 0xFFFFFFFF) == 0xCBF43926ULL);  // CRC-32
    CHECK(crc(msg, 16, 0x1021, 0xFFFF, false, false, 0) == 0x29B1ULL);                    // CRC-16/CCITT-FALSE

    // GF(2^8) với đa thức AES 0x11B: ví dụ FIPS-197, 0x57 * 0x83 = 0xC1
    CHECK(gf2_mul(0x57, 0x83, 0x11B, 8) == 0xC1);
    CHECK(gf2_mul(0x01, 0xAB, 0x11B, 8) == 0xAB);
}

int main() {
    test_discrete();
    test_linalg();
    test_geometry();
    test_transforms();
    test_bitvec();
    test_hardware_math();
    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
