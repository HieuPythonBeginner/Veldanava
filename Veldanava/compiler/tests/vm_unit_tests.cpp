// Unit test cho runtime VM: Initialize_Heaven, heap có trạng thái, Option/Result, FFI.
// Không phụ thuộc framework ngoài. Thoát 0 khi mọi kiểm tra đạt.
#include <limits>
#include "backend/vm/vm.h"
#include "backend/vm/natives.h"

#include <cstdio>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

using vm::Instruction;
using vm::Opcode;
using vm::VirtualMachine;

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (cond) {                                                              \
            g_pass++;                                                            \
        } else {                                                                 \
            g_fail++;                                                            \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                        \
    } while (0)

// Gọi native đã đăng ký theo tên.
static int call(VirtualMachine& m, const std::string& name, const std::vector<vm::Value>& args) {
    int argc = 0;
    auto fn = m.get_function(name, argc);
    if (!fn) throw std::runtime_error("native not registered: " + name);
    return fn(&m, static_cast<int>(args.size()), args.data());
}

// Kiểm tra lời gọi ném runtime_error có chứa `needle`.
static bool throws_with(const std::function<void()>& f, const std::string& needle) {
    try {
        f();
    } catch (const std::runtime_error& e) {
        return std::string(e.what()).find(needle) != std::string::npos;
    }
    return false;
}

static void test_initialize_heaven() {
    VirtualMachine m;
    m.set_register(3, 42);
    m.mark_dragonoid(3, "lives");   // @dragonoid: phải được giữ lại
    m.set_register(5, 7);           // biến thường: phải về 0
    int blk = m.add_memory_block({1, 2, 3});
    int arr = m.new_array({9, 9});
    m.initialize_heaven();
    CHECK(m.get_register(3) == 42);
    CHECK(m.get_register(5) == 0);
    CHECK(m.array_data(arr) == nullptr);
    CHECK(m.block_state(blk) == VirtualMachine::BlockState::Invalid);
    CHECK(m.live_block_count() == 0);
}

static void test_heap() {
    VirtualMachine m;
    vm::register_runtime_natives(m);
    int h = call(m, "malloc", {4});
    CHECK(h > 0);
    CHECK(call(m, "mem_len", {h}) == 4);
    call(m, "mem_set", {h, 1, 9});
    CHECK(call(m, "mem_get", {h, 1}) == 9);
    CHECK(call(m, "mem_get", {h, 0}) == 0);  // malloc zero-initializes
    CHECK(throws_with([&] { call(m, "mem_get", {h, 4}); }, "out of bounds"));
    CHECK(throws_with([&] { call(m, "mem_set", {h, -1, 1}); }, "out of bounds"));
    call(m, "free", {h});
    CHECK(m.block_state(h) == VirtualMachine::BlockState::Freed);
    CHECK(throws_with([&] { call(m, "free", {h}); }, "double free"));
    CHECK(throws_with([&] { call(m, "mem_get", {h, 0}); }, "use after free"));
    CHECK(throws_with([&] { call(m, "free", {12345}); }, "invalid heap handle"));
    CHECK(throws_with([&] { call(m, "malloc", {0}); }, "non-positive"));
}

static void test_option_result() {
    VirtualMachine m;
    vm::register_runtime_natives(m);
    int s = call(m, "some", {5});
    CHECK(call(m, "is_some", {s}) == 1);
    CHECK(call(m, "is_none", {s}) == 0);
    CHECK(call(m, "unwrap", {s}) == 5);
    CHECK(call(m, "unwrap_or", {s, 99}) == 5);

    int n = call(m, "none", {});
    CHECK(call(m, "is_none", {n}) == 1);
    CHECK(call(m, "unwrap_or", {n, 99}) == 99);
    CHECK(throws_with([&] { call(m, "unwrap", {n}); }, "unwrap() called on None"));

    int ok = call(m, "ok", {7});
    CHECK(call(m, "is_ok", {ok}) == 1);
    CHECK(call(m, "unwrap_ok", {ok}) == 7);
    CHECK(throws_with([&] { call(m, "unwrap_err", {ok}); }, "unwrap_err() called on Ok"));

    int er = call(m, "err", {3});
    CHECK(call(m, "is_err", {er}) == 1);
    CHECK(call(m, "unwrap_err", {er}) == 3);
    CHECK(throws_with([&] { call(m, "unwrap_ok", {er}); }, "unwrap_ok() called on Err(3)"));
    CHECK(throws_with([&] { call(m, "is_some", {12345}); }, "not an Option/Result"));
}

// Chạy bytecode thật: gọi hàm C `labs` qua cơ chế extern.
static void test_extern_call() {
#ifndef _WIN32
    VirtualMachine m;
    m.set_strings({"labs"});
    m.register_extern("labs", "i32", 1);
    CHECK(m.has_extern("labs"));
    // r1 = -5 ; r2 = labs(r1)   (target = tham chiếu chuỗi tới string_pool[0] = "labs")
    m.load({Instruction(Opcode::IMM, 1, -5, 0),
            Instruction(Opcode::CALL, 2, -1 - 0, 1)  /* native: đích = -1 - chỉ số pool */});
    m.run(100);
    CHECK(m.get_register(2) == 5);

    // Hàm không tồn tại trong tiến trình: báo lỗi rõ, không gọi bừa.
    CHECK(throws_with([&] { m.register_extern("no_such_symbol_xyz", "i32", 0); }, "symbol not found"));
    // Quá 6 tham số: từ chối.
    CHECK(throws_with([&] { m.register_extern("labs", "i32", 7); }, "at most 6"));
#endif
}

// Tham chiếu chuỗi không được nhầm với số nguyên thường (kể cả 1000).
// Mỗi đoạn lệnh dùng VM riêng: load() không đặt lại pc_.
static void test_string_refs() {
    std::vector<std::string> pool = {"ab", "cd"};
    CHECK(vm::string_ref_index(1000, pool.size()) == -1);
    CHECK(vm::string_ref_index(1001, pool.size()) == -1);
    CHECK(vm::string_ref_index(-1, pool.size()) == -1);
    // INT_MIN là số nguyên thường, không còn trùng với tham chiếu chuỗi (bug cũ: print print).
    CHECK(vm::string_ref_index(std::numeric_limits<int>::min(), pool.size()) == -1);
    {
        VirtualMachine m;
        m.set_strings(pool);
        m.load({Instruction(Opcode::IMM, 1, std::numeric_limits<int>::min(), 0),
                Instruction(Opcode::IMM, 2, 1, 0), Instruction(Opcode::SUB, 3, 1, 2),
                Instruction(Opcode::IMM, 4, std::numeric_limits<int>::max(), 0),
                Instruction(Opcode::ADD, 5, 4, 2)});
        m.run(20);
        CHECK(m.get_register(1) == std::numeric_limits<int>::min());
        CHECK(m.get_register(3) == std::numeric_limits<int>::max());  // INT_MIN - 1 wrap i32
        CHECK(m.get_register(5) == std::numeric_limits<int>::min());  // INT_MAX + 1 wrap i32
    }
    CHECK(vm::string_ref_index(vm::make_string_ref(1), pool.size()) == 1);
    CHECK(vm::string_ref_index(vm::make_string_ref(2), pool.size()) == -1);

    {
        // print(1000) in số 1000 (không phải chuỗi thứ 0 của pool).
        VirtualMachine m;
        m.set_strings(pool);
        m.load({Instruction(Opcode::IMM, 1, 1000, 0), Instruction(Opcode::PRINT, 1, 0, 0)});
        m.run(10);
    }
    {
        // "ab" + 5 = "ab5", lưu ở chỉ số 2 của pool.
        VirtualMachine m;
        m.set_strings(pool);
        m.load({Instruction(Opcode::SIMM, 1, 0, 0),
                Instruction(Opcode::IMM, 2, 5, 0),
                Instruction(Opcode::ADD, 3, 1, 2)});
        m.run(10);
        vm::Value ref = m.get_register(3);
        CHECK(vm::string_ref_index(ref, m.get_string_pool().size()) == 2);
        CHECK(m.get_string_pool()[2] == "ab5");
    }
    {
        // 1000 + 1 vẫn là số học thường.
        VirtualMachine m;
        m.load({Instruction(Opcode::IMM, 1, 1000, 0), Instruction(Opcode::IMM, 2, 1, 0),
                Instruction(Opcode::ADD, 3, 1, 2)});
        m.run(10);
        CHECK(m.get_register(3) == 1001);
    }
}

int main() {
    test_string_refs();
    test_initialize_heaven();
    test_heap();
    test_option_result();
    test_extern_call();
    std::printf("vm_unit_tests: pass=%d fail=%d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
