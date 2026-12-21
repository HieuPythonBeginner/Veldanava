#pragma once
#include "vm/instruction.h"
#include <map>
#include <set>
#include <string>
#include <vector>
#include "ast/ast.h"
#include <vector>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <set>
#include <map>

namespace codegen {

class CodeGenerator {
public:
    std::vector<vm::Instruction> generate(ast::ProgramNode* program);
    const std::vector<std::string>& get_string_pool() const { return string_pool_; }
    const std::vector<std::string>& get_dragonoid_names() const { return dragonoid_var_names_; }
    const std::vector<int>& get_dragonoid_regs() const { return dragonoid_var_regs_; }

    int emit(vm::Opcode op, int a1 = 0, int a2 = 0, int a3 = 0);
    int emit_jmp(vm::Opcode op, int target);
    void patch(int pos, int target);
    int current_pos() const;

private:
    std::vector<vm::Instruction> instructions_;
    // Độ rộng số nguyên (i64 so với i32), theo thanh ghi biến.
    std::set<int> wide_regs_;     // biến kiểu i64: số học không cắt 32 bit
    std::set<int> narrow_regs_;   // biến kiểu i32: không nhận giá trị i64
    std::set<int> wide_arr_regs_; // biến mảng i64[]: phần tử là i64
    std::set<int> uns_regs_;      // biến kiểu origin_unsigned32 (0..2^32-1) hoặc origin_unsigned64
    std::set<int> uns64_regs_;    // biến kiểu origin_unsigned64 (cũng nằm trong uns_regs_ và wide_regs_)
    std::map<std::string, std::string> func_ret_type_;
    std::map<std::string, std::vector<std::string>> func_param_types_;
    int wide_ctx_ = 0;            // >0: đang sinh biểu thức i64 (literal ngoài dải i32 được phép)
    int uns_ctx_ = 0;             // >0: đang sinh biểu thức không dấu (u32, hoặc u64 kèm wide_ctx_)
    int uns64_ctx_ = 0;           // >0: đang sinh biểu thức u64 (literal tới 2^64-1 được phép)
    bool count_lit_ = true;       // false: is_wide bỏ qua literal (dùng để nhận diện u32 khi có literal lớn)
    bool cur_ret_uns_ = false;
    bool cur_ret_u64_ = false;
    bool is_unsigned(ast::Node* n);
    bool is_u64(ast::Node* n);
    bool has_i64(ast::Node* n);
    bool is_wide_nolit(ast::Node* n);
    bool is_uns_op(ast::BinaryExprNode* b);
    void mark_uns_consumers(size_t from, bool wide);
    bool cur_ret_wide_ = false;
    bool cur_ret_narrow_ = false;
    bool is_wide(ast::Node* n);
    int next_reg_;
    // High-water mark của các register biến đang sống trong frame hiện tại.
    // Mỗi statement phát scratch register từ đây trở lên — không bao giờ đè biến.
    int var_high_water_;
    // Frame register của hàm kế tiếp (mỗi hàm một vùng register riêng).
    int frame_base_;
    int next_array_id_;
    // Thanh ghi của biến `ref` đang sống: đọc biến = đọc giá trị gốc (auto-deref).
    std::unordered_set<int> ref_regs_;
    std::unordered_map<std::string, int> function_table_;
    // Danh sách register tham số của từng hàm (ghi lúc generate hàm đó).
    std::unordered_map<std::string, std::vector<int>> function_param_regs_;
    // Tập các tên hàm do người dùng/module định nghĩa (không phải native).
    std::unordered_set<std::string> known_user_functions_;

    std::unordered_map<std::string, int> var_regs_;
    std::vector<std::unordered_map<std::string, int>> var_scope_stack_;

    std::vector<int> break_patches_;
    std::vector<int> continue_patches_;
    int loop_depth_ = 0;
    int switch_depth_ = 0;  // break trong switch thoát switch; continue vẫn đi tới vòng lặp
    std::vector<std::string> string_pool_;
    std::unordered_map<std::string, int> string_indices_;
    std::unordered_set<std::string> incorporated_modules_;
    std::unordered_map<std::string, std::vector<std::string>> incorporated_selective_;
    std::unordered_set<std::string> class_names_;
    std::unordered_map<std::string, std::vector<std::pair<std::string, std::string>>> class_fields_;
    std::unordered_map<std::string, std::unordered_map<std::string, int>> field_indices_;
    std::vector<std::string> dragonoid_var_names_;
    std::vector<int> dragonoid_var_regs_;

    int add_string(const std::string& s);
    void incorporate_module(const std::string& module);
    bool is_module_function_available(const std::string& name) const;

    void gen_stmt(ast::Node* node);
    int gen_expr(ast::Node* node);
    int gen_lvalue_address(ast::Node* node);
    int gen_pointer_value(ast::Node* node);
    int emit_condition_jump(ast::Node* node);

    void push_scope();
    void pop_scope();
    int declare_var(const std::string& name);
    bool declaring_global_ = false;
    int global_next_ = 0;
    std::unordered_map<std::string, int> globals_by_name_;  // tên -> thanh ghi toàn cục
    int get_var_reg(const std::string& name);
    int get_local_var_reg(const std::string& name);
    // Thanh ghi biến con trỏ -> độ sâu phạm vi sâu nhất của bộ nhớ cục bộ nó có thể trỏ tới.
    std::map<int, int> stack_ptr_regs_;
    // Thanh ghi biến cục bộ -> độ sâu phạm vi nơi khai báo (toàn cục: 0).
    std::map<int, int> reg_depth_;
    int addr_depth(ast::Node* operand);
    int local_addr_depth(ast::Node* n);
    int gen_compound_read(ast::Node* left, int& obj_reg, int& index_reg);

    void collect_class_decl(ast::GenesisDeclNode* decl);
    void generate_function(ast::Node* node);
    std::string method_key(const std::string& class_name, const std::string& method_name) const;
};

std::vector<vm::Instruction> generate_code(ast::ProgramNode* program);

}
