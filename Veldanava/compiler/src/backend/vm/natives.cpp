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
    tag = (*data)[0].n;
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
    m.register_function("genesis_memory", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: malloc expects a size");
        int size = argv[0].n;
        if (size <= 0) throw std::runtime_error("runtime error: malloc of non-positive size " + std::to_string(size));
        return v->add_memory_block(std::vector<Value>(static_cast<size_t>(size), 0));
    }, 1);

    m.register_function("manifest", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: free expects a handle");
        v->free_memory_block(argv[0].n);
        return 0;
    }, 1);

    m.register_function("spatial_measure", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: mem_len expects a handle");
        return heap_size_or_throw(v, argv[0].n, "spatial_measure");
    }, 1);

    m.register_function("akashic_read", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 2) throw std::runtime_error("runtime error: mem_get expects (handle, index)");
        int size = heap_size_or_throw(v, argv[0].n, "akashic_read");
        int index = argv[1].n;
        if (index < 0 || index >= size) {
            throw std::runtime_error("runtime error: mem_get index " + std::to_string(index) +
                                     " out of bounds for heap block of size " + std::to_string(size));
        }
        return (*v->live_block(argv[0].n))[static_cast<size_t>(index)];
    }, 2);

    m.register_function("akashic_write", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 3) throw std::runtime_error("runtime error: mem_set expects (handle, index, value)");
        int size = heap_size_or_throw(v, argv[0].n, "akashic_write");
        int index = argv[1].n;
        if (index < 0 || index >= size) {
            throw std::runtime_error("runtime error: mem_set index " + std::to_string(index) +
                                     " out of bounds for heap block of size " + std::to_string(size));
        }
        (*v->live_block(argv[0].n))[static_cast<size_t>(index)] = argv[2];
        return 0;
    }, 3);

    // ---- Option<T> ---------------------------------------------------------
    m.register_function("existent", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: some expects a value");
        return make_tagged(v, kTagSome, argv[0].n);
    }, 1);

    m.register_function("void", [](VirtualMachine* v, int, const Value*) -> Value {
        return make_tagged(v, kTagNone, 0);
    }, 0);

    m.register_function("has_essence", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: is_some expects an Option");
        int tag = 0; Value value = 0;
        read_tagged(v, argv[0].n, "has_essence", tag, value);
        return tag == kTagSome ? 1 : 0;
    }, 1);

    m.register_function("is_void", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: is_none expects an Option");
        int tag = 0; Value value = 0;
        read_tagged(v, argv[0].n, "is_void", tag, value);
        return tag == kTagNone ? 1 : 0;
    }, 1);

    m.register_function("unseal", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: unwrap expects an Option");
        int tag = 0; Value value = 0;
        read_tagged(v, argv[0].n, "unseal", tag, value);
        if (tag != kTagSome) throw std::runtime_error("runtime error: unwrap() called on None");
        return value;
    }, 1);

    m.register_function("fallback_extract", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 2) throw std::runtime_error("runtime error: unwrap_or expects (Option, default)");
        int tag = 0; Value value = 0;
        read_tagged(v, argv[0].n, "fallback_extract", tag, value);
        return tag == kTagSome ? value : argv[1].n;
    }, 2);

    // ---- Result<T,E> -------------------------------------------------------
    m.register_function("fulfilled", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: ok expects a value");
        return make_tagged(v, kTagOk, argv[0].n);
    }, 1);

    m.register_function("breached", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: err expects a value");
        return make_tagged(v, kTagErr, argv[0].n);
    }, 1);

    m.register_function("is_sanctioned", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: is_ok expects a Result");
        int tag = 0; Value value = 0;
        read_tagged(v, argv[0].n, "is_sanctioned", tag, value);
        return tag == kTagOk ? 1 : 0;
    }, 1);

    m.register_function("is_breached", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: is_err expects a Result");
        int tag = 0; Value value = 0;
        read_tagged(v, argv[0].n, "is_breached", tag, value);
        return tag == kTagErr ? 1 : 0;
    }, 1);

    m.register_function("unseal_virtue", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: unwrap_ok expects a Result");
        int tag = 0; Value value = 0;
        read_tagged(v, argv[0].n, "unseal_virtue", tag, value);
        if (tag != kTagOk) {
            throw std::runtime_error("runtime error: unwrap_ok() called on Err(" + std::to_string(value.n) + ")");
        }
        return value;
    }, 1);

    m.register_function("unseal_error", [](VirtualMachine* v, int argc, const Value* argv) -> Value {
        if (argc < 1) throw std::runtime_error("runtime error: unwrap_err expects a Result");
        int tag = 0; Value value = 0;
        read_tagged(v, argv[0].n, "unseal_error", tag, value);
        if (tag != kTagErr) throw std::runtime_error("runtime error: unwrap_err() called on Ok");
        return value;
    }, 1);
}

}  // namespace vm
