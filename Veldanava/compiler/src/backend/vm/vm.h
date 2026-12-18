#pragma once
#include "instruction.h"
#include <vector>
#include <utility>
#include <unordered_map>
#include <unordered_set>
#include <string>
#include <functional>

namespace vm {

class VirtualMachine {
public:
    using NativeFunc = Value(*)(VirtualMachine* vm, int argc, const Value* argv);

    static constexpr int kNumRegs = 128;
    // Biến toàn cục (top-level) nằm trong 16 thanh ghi cuối. RET không khôi phục vùng này,
    // nên thay đổi trong hàm được thấy ở mọi nơi.
    static constexpr int kMaxGlobals = 16;
    static constexpr int kGlobalBase = kNumRegs - kMaxGlobals;

    VirtualMachine();

    void load(const std::vector<Instruction>& bytecode);
    void set_strings(const std::vector<std::string>& pool);
    int add_string(const std::string& str);
    void run(int max_instructions = 10000);

    void register_function(const std::string& name, NativeFunc func, int argc);
    NativeFunc get_function(const std::string& name, int& argc) const;

    void register_class(const std::string& name, int field_count);
    void set_class_field(const std::string& class_name, const std::string& field_name, Value value);
    Value get_class_field(const std::string& class_name, const std::string& field_name) const;

    void register_sanction(const std::string& type, const std::string& name);
    bool is_sanctioned(const std::string& type, const std::string& name) const;

    void print_registers() const;

    Value get_register(int idx) const { return registers_[idx]; }
    void set_register(int idx, Value val) { registers_[idx] = val; }
    const std::vector<std::string>& get_string_pool() const { return string_pool_; }
    const std::unordered_map<std::string, int>& get_function_call_counts() const { return function_call_counts_; }
    void increment_call_count(const std::string& name) { function_call_counts_[name]++; }

    const std::vector<Instruction>& get_memory() const { return memory_; }
    int get_last_instruction_count() const { return last_instruction_count_; }
    void set_last_instruction_count(int v) { last_instruction_count_ = v; }

    int add_memory_block(const std::vector<Value>& block);
    void free_memory_block(int id);
    const std::vector<Value>& get_memory_block(int id) const;

    void mark_dragonoid(int reg_idx, const std::string& name);
    void initialize_heaven();

    // Heap (malloc/free). Khối có trạng thái: sống, đã giải phóng, hoặc không tồn tại.
    enum class BlockState { Live, Freed, Invalid };
    BlockState block_state(int id) const;
    std::vector<Value>* live_block(int id);
    size_t live_block_count() const { return memory_blocks_.size(); }
    std::vector<int> live_block_ids() const;

    // Mảng nội bộ (Option/Result cũng là mảng 2 phần tử [tag, value]).
    int new_array(const std::vector<Value>& elems);
    std::vector<Value>* array_data(int id);
    // Giá trị r0 lúc HLT: với `main -> origin_integer32` đây là mã thoát của chương trình.
    Value halt_value() const { return halt_value_; }
    // true nếu chương trình đã kết thúc (HLT hoặc RET ở mức trên cùng); false nếu hết ngân sách lệnh.
    bool halted() const { return pc_ >= memory_.size(); }
    // Đối số dòng lệnh của chương trình (veldanc <file> -- <args...>), cho argc()/argv(i).
    void set_program_args(const std::vector<std::string>& args) { program_args_ = args; }
    const std::vector<std::string>& program_args() const { return program_args_; }
    // Ô nhớ mà con trỏ phần tử p trỏ tới (kiểm tra mảng còn sống và chỉ số trong biên).
    Value* elem_ref_slot(Value p);

    // FFI: hàm `extern` được tra cứu bằng dlsym khi đăng ký; gọi theo C ABI nguyên.
    void register_extern(const std::string& name, const std::string& return_type, int argc);
    bool has_extern(const std::string& name) const { return externs_.count(name) != 0; }

private:
    std::vector<Instruction> memory_;
    std::vector<std::string> string_pool_;
    std::unordered_map<std::string, Value> variables_;
    Value registers_[kNumRegs];
    int pc_;
    int sp_;
    int cmp_result_;
    int next_instance_id_;
    std::unordered_map<std::string, std::pair<NativeFunc, int>> function_table_;
    std::unordered_map<int, std::string> function_names_;
    std::unordered_map<std::string, int> class_table_;
    std::unordered_map<std::string, std::unordered_map<std::string, Value>> class_fields_;
    std::unordered_map<std::string, std::vector<std::string>> class_layout_;
    std::unordered_map<std::string, std::unordered_map<std::string, int>> class_field_indices_;
    std::unordered_map<int, std::string> object_classes_;
    std::unordered_map<int, std::unordered_map<int, Value>> object_fields_;
    std::unordered_map<std::string, std::unordered_set<std::string>> sanctioned_operators_;
    std::unordered_map<std::string, std::unordered_set<std::string>> sanctioned_funcs_;
    std::unordered_map<int, std::vector<Value>> arrays_;
    int next_array_id_;
    std::unordered_map<std::string, int> function_call_counts_;
    int last_instruction_count_ = 0;
    Value halt_value_ = 0;
    std::vector<std::string> program_args_;
    // Call stack cho opcode CALL/RET: cặp (return_pc, return_reg).
    std::vector<std::pair<int, int>> call_stack_;
    // Snapshot register window cho từng activation — hỗ trợ đệ quy:
    // param/locals của mỗi lần gọi không đè lên lần gọi ngoài.
    std::vector<Value> reg_stack_;
    std::unordered_map<int, std::vector<Value>> memory_blocks_;
    int next_memory_block_id_ = 1;
    std::unordered_map<std::string, int> dragonoid_registers_;
    std::unordered_map<int, Value> dragonoid_reg_to_value_;
    std::unordered_set<int> dragonoid_reg_set_;
    bool skip_dragonoid_init_ = false;
    std::unordered_set<int> freed_block_ids_;

    struct ExternFn {
        void* symbol = nullptr;
        std::string return_type;
        int argc = 0;
    };
    std::unordered_map<std::string, ExternFn> externs_;
    Value call_extern(const ExternFn& fn, int argc, const Value* argv);
};

}
