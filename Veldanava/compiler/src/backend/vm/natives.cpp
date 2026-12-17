#include "natives.h"
#include <stdexcept>
#include <string>

namespace vm {

namespace {

// Option/Result: mảng 2 phần tử [tag, value].
// Option: tag 1 = Some, 0 = None (value không dùng).
// Result: tag 1 = Ok(value), 0 = Err(value).
constexpr int kTagSome = 1;
constexpr int kTagNone = 0;
constexpr int kTagOk = 1;
constexpr int kTagErr = 0;

int make_tagged(VirtualMachine* v, int tag, Value value) {
    return v->new_array({tag, value});
}

// Lấy (tag, value) từ một giá trị enum; báo lỗi nếu id không hợp lệ.
void read_tagged(VirtualMachine* v, int id, const char* who, int& tag, Value& value) {
    std::vector<Value>* data = v->array_data(id);
    if (!data || data->size() != 2) {
        throw std::runtime_error(std::string("runtime error: ") + who + ": value is not an Option/Result");
    }
    tag = (*data)[0];
    value = (*data)[1];
}

int heap_size_or_throw(VirtualMachine* v, int handle, const char* who) {
    std::vector<Value>* block = v->live_block(handle);
    if (!block) {
        if (v->block_state(handle) == VirtualMachine::BlockState::Freed) {
            throw std::runtime_error(std::string("runtime error: ") + who + ": use after free of heap block " +
                                     std::to_string(handle));
        }
        throw std::runtime_error(std::string("runtime error: ") + who + ": invalid heap handle " +
                                 std::to_string(handle));
    }
    return static_cast<int>(block->size());
}

}  // namespace

void register_runtime_natives(VirtualMachine& m) {
    // ---- heap --------------------------------------------------------------
    m.register_function("malloc", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: malloc expects a size");
        int size = argv[0];
        if (size <= 0) throw std::runtime_error("runtime error: malloc of non-positive size " + std::to_string(size));
        return v->add_memory_block(std::vector<Value>(static_cast<size_t>(size), 0));
    }, 1);

    m.register_function("free", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: free expects a handle");
        v->free_memory_block(argv[0]);
        return 0;
    }, 1);

    m.register_function("mem_len", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: mem_len expects a handle");
        return heap_size_or_throw(v, argv[0], "mem_len");
    }, 1);

    m.register_function("mem_get", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 2) throw std::runtime_error("runtime error: mem_get expects (handle, index)");
        int size = heap_size_or_throw(v, argv[0], "mem_get");
        int index = argv[1];
        if (index < 0 || index >= size) {
            throw std::runtime_error("runtime error: mem_get index " + std::to_string(index) +
                                     " out of bounds for heap block of size " + std::to_string(size));
        }
        return (*v->live_block(argv[0]))[static_cast<size_t>(index)];
    }, 2);

    m.register_function("mem_set", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 3) throw std::runtime_error("runtime error: mem_set expects (handle, index, value)");
        int size = heap_size_or_throw(v, argv[0], "mem_set");
        int index = argv[1];
        if (index < 0 || index >= size) {
            throw std::runtime_error("runtime error: mem_set index " + std::to_string(index) +
                                     " out of bounds for heap block of size " + std::to_string(size));
        }
        (*v->live_block(argv[0]))[static_cast<size_t>(index)] = argv[2];
        return 0;
    }, 3);

    // ---- Option<T> ---------------------------------------------------------
    m.register_function("some", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: some expects a value");
        return make_tagged(v, kTagSome, argv[0]);
    }, 1);

    m.register_function("none", [](VirtualMachine* v, int, const Value*) -> Value {
        return make_tagged(v, kTagNone, 0);
    }, 0);

    m.register_function("is_some", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: is_some expects an Option");
        int tag = 0; Value value = 0;
        read_tagged(v, argv[0], "is_some", tag, value);
        return tag == kTagSome ? 1 : 0;
    }, 1);

    m.register_function("is_none", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: is_none expects an Option");
        int tag = 0; Value value = 0;
        read_tagged(v, argv[0], "is_none", tag, value);
        return tag == kTagNone ? 1 : 0;
    }, 1);

    m.register_function("unwrap", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: unwrap expects an Option");
        int tag = 0; Value value = 0;
        read_tagged(v, argv[0], "unwrap", tag, value);
        if (tag != kTagSome) throw std::runtime_error("runtime error: unwrap() called on None");
        return value;
    }, 1);

    m.register_function("unwrap_or", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 2) throw std::runtime_error("runtime error: unwrap_or expects (Option, default)");
        int tag = 0; Value value = 0;
        read_tagged(v, argv[0], "unwrap_or", tag, value);
        return tag == kTagSome ? value : argv[1];
    }, 2);

    // ---- Result<T,E> -------------------------------------------------------
    m.register_function("ok", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: ok expects a value");
        return make_tagged(v, kTagOk, argv[0]);
    }, 1);

    m.register_function("err", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: err expects a value");
        return make_tagged(v, kTagErr, argv[0]);
    }, 1);

    m.register_function("is_ok", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: is_ok expects a Result");
        int tag = 0; Value value = 0;
        read_tagged(v, argv[0], "is_ok", tag, value);
        return tag == kTagOk ? 1 : 0;
    }, 1);

    m.register_function("is_err", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: is_err expects a Result");
        int tag = 0; Value value = 0;
        read_tagged(v, argv[0], "is_err", tag, value);
        return tag == kTagErr ? 1 : 0;
    }, 1);

    m.register_function("unwrap_ok", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: unwrap_ok expects a Result");
        int tag = 0; Value value = 0;
        read_tagged(v, argv[0], "unwrap_ok", tag, value);
        if (tag != kTagOk) {
            throw std::runtime_error("runtime error: unwrap_ok() called on Err(" + std::to_string(value) + ")");
        }
        return value;
    }, 1);

    m.register_function("unwrap_err", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: unwrap_err expects a Result");
        int tag = 0; Value value = 0;
        read_tagged(v, argv[0], "unwrap_err", tag, value);
        if (tag != kTagErr) throw std::runtime_error("runtime error: unwrap_err() called on Ok");
        return value;
    }, 1);
}

}  // namespace vm
