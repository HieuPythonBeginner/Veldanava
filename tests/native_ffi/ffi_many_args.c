/* Thư viện phụ cho tests/native_ffi/ffi_many_args.veldanava: nạp bằng LD_PRELOAD (native_test.py).
   Trọng số i (1-based) để lộ lỗi thứ tự hoặc vị trí tham số, đặc biệt tham số thứ 7 trở đi nằm trên stack. */
long long ffi_sum7(long long a, long long b, long long c, long long d, long long e, long long f, long long g) {
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g;
}

long long ffi_sum10(long long a, long long b, long long c, long long d, long long e,
                    long long f, long long g, long long h, long long i, long long j) {
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j;
}

long long ffi_mix9(int a, long long b, long long c, long long d, long long e, long long f,
                   long long g, int h, long long i) {
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i;
}
