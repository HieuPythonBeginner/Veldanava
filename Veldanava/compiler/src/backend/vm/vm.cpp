#include "vm.h"
#include <iostream>
#include <cstdlib>
#include <cstdio>
#include <unordered_set>
#include <cmath>
#include <string>
#include <stdexcept>
#include <algorithm>
#ifndef _WIN32
#include <dlfcn.h>
#endif

namespace vm {

VirtualMachine::VirtualMachine() : pc_(0), sp_(0), cmp_result_(0), next_instance_id_(1), next_array_id_(0) {
    for (int i = 0; i < kNumRegs; i++) registers_[i] = 0;
}

void VirtualMachine::set_strings(const std::vector<std::string>& pool) {
    string_pool_ = pool;
}

int VirtualMachine::add_string(const std::string& str) {
    int idx = static_cast<int>(string_pool_.size());
    string_pool_.push_back(str);
    return idx;
}

int VirtualMachine::add_memory_block(const std::vector<Value>& block) {
    int id = next_memory_block_id_++;
    memory_blocks_[id] = block;
    return id;
}

void VirtualMachine::free_memory_block(int id) {
    auto it = memory_blocks_.find(id);
    if (it == memory_blocks_.end()) {
        if (freed_block_ids_.count(id)) {
            throw std::runtime_error("runtime error: double free of heap block " + std::to_string(id));
        }
        throw std::runtime_error("runtime error: free of invalid heap handle " + std::to_string(id));
    }
    memory_blocks_.erase(it);
    freed_block_ids_.insert(id);
}

VirtualMachine::BlockState VirtualMachine::block_state(int id) const {
    if (memory_blocks_.count(id)) return BlockState::Live;
    if (freed_block_ids_.count(id)) return BlockState::Freed;
    return BlockState::Invalid;
}

std::vector<Value>* VirtualMachine::live_block(int id) {
    auto it = memory_blocks_.find(id);
    return it == memory_blocks_.end() ? nullptr : &it->second;
}

std::vector<int> VirtualMachine::live_block_ids() const {
    std::vector<int> ids;
    for (const auto& kv : memory_blocks_) ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());
    return ids;
}

int VirtualMachine::new_array(const std::vector<Value>& elems) {
    int id = next_array_id_++;
    arrays_[id] = elems;
    return id;
}

std::vector<Value>* VirtualMachine::array_data(int id) {
    auto it = arrays_.find(id);
    return it == arrays_.end() ? nullptr : &it->second;
}

Value* VirtualMachine::elem_ref_slot(Value p) {
    auto it = arrays_.find(elem_ref_array(p));
    if (it == arrays_.end()) throw std::runtime_error("runtime error: invalid array reference");
    long long idx = elem_ref_index(p);
    if (idx < 0 || idx >= static_cast<long long>(it->second.size())) {
        throw std::runtime_error("runtime error: element pointer index " + std::to_string(idx) +
                                 " out of bounds for array of length " + std::to_string(it->second.size()));
    }
    return &it->second[static_cast<std::size_t>(idx)];
}

void VirtualMachine::register_extern(const std::string& name, const std::string& return_type, int argc) {
#ifdef _WIN32
    (void)name; (void)return_type; (void)argc;
    throw std::runtime_error("extern func '" + name + "': FFI is not supported on this platform yet");
#else
    if (argc < 0 || argc > 6) {
        throw std::runtime_error("extern func '" + name + "': at most 6 parameters are supported");
    }
    void* sym = dlsym(RTLD_DEFAULT, name.c_str());
    if (!sym) {
        throw std::runtime_error("extern func '" + name + "': symbol not found in the process");
    }
    ExternFn fn;
    fn.symbol = sym;
    fn.return_type = return_type;
    fn.argc = argc;
    externs_[name] = fn;
#endif
}

Value VirtualMachine::call_extern(const ExternFn& fn, int argc, const Value* argv) {
#ifdef _WIN32
    (void)fn; (void)argc; (void)argv;
    throw std::runtime_error("runtime error: extern functions are not supported on this platform");
#else
    // C ABI x86-64/SysV: tham số nguyên đi qua thanh ghi, gọi qua con trỏ hàm 6 đối số.
    // Đối số thiếu được điền 0; hàm C với ít tham số hơn vẫn nhận đúng giá trị.
    long a[6] = {0, 0, 0, 0, 0, 0};
    for (int i = 0; i < argc && i < 6; i++) a[i] = static_cast<long>(argv[i].n);
    using CFn = long (*)(long, long, long, long, long, long);
    long r = reinterpret_cast<CFn>(fn.symbol)(a[0], a[1], a[2], a[3], a[4], a[5]);
    return static_cast<Value>(static_cast<int>(r));  // FFI: giữ ngữ nghĩa i32 như trước
#endif
}

const std::vector<Value>& VirtualMachine::get_memory_block(int id) const {
    static const std::vector<Value> empty;
    auto it = memory_blocks_.find(id);
    return it != memory_blocks_.end() ? it->second : empty;
}

void VirtualMachine::mark_dragonoid(int reg_idx, const std::string& name) {
    if (reg_idx >= 0 && reg_idx < kNumRegs) {
        dragonoid_registers_[name] = reg_idx;
        dragonoid_reg_to_value_[reg_idx] = registers_[reg_idx];
        dragonoid_reg_set_.insert(reg_idx);
    }
}

void VirtualMachine::initialize_heaven() {
    for (int i = 0; i < kNumRegs; i++) {
        if (dragonoid_reg_set_.find(i) == dragonoid_reg_set_.end()) {
            registers_[i] = 0;
        }
    }
    arrays_.clear();
    object_classes_.clear();
    object_fields_.clear();
    memory_blocks_.clear();
    freed_block_ids_.clear();
    variables_.clear();
    sp_ = 0;
    cmp_result_ = 0;
    call_stack_.clear();
    reg_stack_.clear();
}

void VirtualMachine::load(const std::vector<Instruction>& bytecode) {
    memory_ = bytecode;
}

void VirtualMachine::register_function(const std::string& name, NativeFunc func, int argc) {
    function_table_[name] = {func, argc};
    function_names_[next_instance_id_++] = name;
}

VirtualMachine::NativeFunc VirtualMachine::get_function(const std::string& name, int& argc) const {
    auto it = function_table_.find(name);
    if (it != function_table_.end()) {
        argc = it->second.second;
        return it->second.first;
    }
    argc = 0;
    return nullptr;
}

void VirtualMachine::register_class(const std::string& name, int field_count) {
    class_table_[name] = field_count;
    class_fields_[name] = {};
    class_layout_[name] = std::vector<std::string>(field_count);
}

void VirtualMachine::set_class_field(const std::string& class_name, const std::string& field_name, Value value) {
    auto class_it = class_fields_.find(class_name);
    if (class_it != class_fields_.end()) {
        class_it->second[field_name] = value;
    }
}

Value VirtualMachine::get_class_field(const std::string& class_name, const std::string& field_name) const {
    auto class_it = class_fields_.find(class_name);
    if (class_it != class_fields_.end()) {
        auto field_it = class_it->second.find(field_name);
        if (field_it != class_it->second.end()) {
            return field_it->second;
        }
    }
    return 0;
}

void VirtualMachine::register_sanction(const std::string& type, const std::string& name) {
    if (type == "operator") {
        sanctioned_operators_["baseline"].insert(name);
    } else if (type == "invoke") {
        sanctioned_funcs_["baseline"].insert(name);
    }
}

bool VirtualMachine::is_sanctioned(const std::string& type, const std::string& name) const {
    if (type == "operator") {
        auto it = sanctioned_operators_.find("baseline");
        if (it != sanctioned_operators_.end()) {
            return it->second.find(name) != it->second.end();
        }
    } else if (type == "invoke") {
        auto it = sanctioned_funcs_.find("baseline");
        if (it != sanctioned_funcs_.end()) {
            return it->second.find(name) != it->second.end();
        }
    }
    return false;
}

// Số học chỉ dành cho giá trị Int. Tham chiếu (chuỗi/con trỏ) không được dùng làm số.
static long long num(const Value& v) {
    if (v.tag != Tag::Int) throw std::runtime_error("runtime error: phép số học trên giá trị không phải số");
    return v.n;
}

// So sánh có thứ tự: cùng tag thì so n; khác tag thì so tag (để kết quả xác định).
static int cmp_values(const Value& a, const Value& b) {
    if (a.tag != b.tag) return a.tag < b.tag ? -1 : 1;
    return a.n < b.n ? -1 : (a.n == b.n ? 0 : 1);
}

void VirtualMachine::run(int max_instructions) {
    static const bool vel_trace_ = std::getenv("VEL_TRACE") != nullptr;
    int instructions_executed = 0;
    while (pc_ < memory_.size() && instructions_executed < max_instructions) {        Instruction& instr = memory_[pc_++];
        if (vel_trace_) {
            std::fprintf(stderr, "pc=%d op=%d a=(%d,%d,%d) r1=%d r16=%d r17=%d r22=%d r25=%d\n",
                         pc_-1, (int)instr.opcode, instr.arg1, instr.arg2, instr.arg3,
                         registers_[1].n, registers_[16].n, registers_[17].n, registers_[22].n, registers_[25].n);
        }
        instructions_executed++;
        switch (instr.opcode) {
            case Opcode::NOP: break;
            case Opcode::MOV:
                registers_[instr.arg1] = registers_[instr.arg2];
                break;
            case Opcode::IMM:
                registers_[instr.arg1] = instr.arg2;
                break;
            case Opcode::SIMM:
                registers_[instr.arg1] = make_string_ref(instr.arg2);
                break;
            case Opcode::ADD: {
                Value l = registers_[instr.arg2];
                Value r = registers_[instr.arg3];
                // ptr ± số: dịch con trỏ phần tử theo số phần tử.
                if (is_elem_ref(l) || is_elem_ref(r)) {
                    Value p = is_elem_ref(l) ? l : r;
                    Value k = is_elem_ref(l) ? r : l;
                    if (is_elem_ref(k)) throw std::runtime_error("runtime error: cộng hai con trỏ");
                    registers_[instr.arg1] = make_elem_ref(elem_ref_array(p), elem_ref_index(p) + num(k));
                    break;
                }
                int left_ref = string_ref_index(l, string_pool_.size());
                int right_ref = string_ref_index(r, string_pool_.size());
                if (left_ref >= 0 || right_ref >= 0) {
                    // Nối chuỗi: toán hạng số được đổi sang chữ số.
                    std::string result;
                    result += left_ref >= 0 ? string_pool_[left_ref] : std::to_string(num(l));
                    result += right_ref >= 0 ? string_pool_[right_ref] : std::to_string(num(r));
                    registers_[instr.arg1] = make_string_ref(add_string(result));
                } else {
                    registers_[instr.arg1] = fin(instr, static_cast<long long>(static_cast<unsigned long long>(num(l)) + static_cast<unsigned long long>(num(r))));
                }
                break;
            }
            case Opcode::SUB: {
                Value a = registers_[instr.arg2], b = registers_[instr.arg3];
                if (is_elem_ref(a) && is_elem_ref(b)) {
                    // p - q với cùng mảng: khoảng cách theo số phần tử.
                    if (elem_ref_array(a) != elem_ref_array(b)) {
                        throw std::runtime_error("runtime error: hiệu hai con trỏ thuộc hai mảng khác nhau");
                    }
                    registers_[instr.arg1] = wrap_i32(elem_ref_index(a) - elem_ref_index(b));
                } else if (is_elem_ref(a)) {
                    registers_[instr.arg1] = make_elem_ref(elem_ref_array(a), elem_ref_index(a) - num(b));
                } else {
                    registers_[instr.arg1] = fin(instr, static_cast<long long>(static_cast<unsigned long long>(num(a)) - static_cast<unsigned long long>(num(b))));
                }
                break;
            }
            case Opcode::IMM64:
                registers_[instr.arg1] = static_cast<long long>(instr.arg2) * 4294967296LL + static_cast<long long>(static_cast<unsigned int>(instr.arg3));
                break;
            case Opcode::MUL:
                registers_[instr.arg1] = fin(instr, static_cast<long long>(static_cast<unsigned long long>(num(registers_[instr.arg2])) * static_cast<unsigned long long>(num(registers_[instr.arg3]))));
                break;
            case Opcode::CMP:
                if (instr.uns && instr.wide) {
                    // So sánh u64: 64 bit không dấu.
                    unsigned long long ua64 = static_cast<unsigned long long>(num(registers_[instr.arg1]));
                    unsigned long long ub64 = static_cast<unsigned long long>(num(registers_[instr.arg2]));
                    cmp_result_ = ua64 < ub64 ? -1 : (ua64 > ub64 ? 1 : 0);
                } else if (instr.uns) {
                    // So sánh không dấu: cả hai vế đã mask về 32 bit (luôn không âm).
                    cmp_result_ = cmp_values(Value(num(registers_[instr.arg1]) & 0xFFFFFFFFLL),
                                             Value(num(registers_[instr.arg2]) & 0xFFFFFFFFLL));
                } else {
                    cmp_result_ = cmp_values(registers_[instr.arg1], registers_[instr.arg2]);
                }
                break;
                        case Opcode::JMP:
                pc_ = instr.arg2;
                break;
            case Opcode::JEQ:
                if (cmp_result_ == 0) pc_ = instr.arg2;
                break;
            case Opcode::JNE:
                if (cmp_result_ != 0) pc_ = instr.arg2;
                break;
            case Opcode::JLT:
                if (cmp_result_ < 0) pc_ = instr.arg2;
                break;
            case Opcode::JGT:
                if (cmp_result_ > 0) pc_ = instr.arg2;
                break;
            case Opcode::JLE:
                if (cmp_result_ <= 0) pc_ = instr.arg2;
                break;
            case Opcode::JGE:
                if (cmp_result_ >= 0) pc_ = instr.arg2;
                break;
            case Opcode::DIV: {
                if (instr.uns) {
                    unsigned long long ud = static_cast<unsigned long long>(num(registers_[instr.arg3])) & (instr.wide ? ~0ULL : 0xFFFFFFFFULL);
                    if (ud == 0) throw std::runtime_error("runtime error: division by zero");
                    unsigned long long ua = static_cast<unsigned long long>(num(registers_[instr.arg2])) & (instr.wide ? ~0ULL : 0xFFFFFFFFULL);
                    registers_[instr.arg1] = static_cast<long long>(ua / ud);
                    break;
                }
                // FIX: đọc GIÁ TRỊ từ register arg3, không phải số hiệu register.
                long long divisor = num(registers_[instr.arg3]);
                if (divisor == 0) throw std::runtime_error("runtime error: division by zero");
                if (divisor != 0)
                    registers_[instr.arg1] = fin(instr, divisor == -1
                        ? static_cast<long long>(0ULL - static_cast<unsigned long long>(num(registers_[instr.arg2])))
                        : num(registers_[instr.arg2]) / divisor);
                break;
            }
             case Opcode::MOD: {
                 if (instr.uns) {
                     unsigned long long ud = static_cast<unsigned long long>(num(registers_[instr.arg3])) & (instr.wide ? ~0ULL : 0xFFFFFFFFULL);
                     if (ud == 0) throw std::runtime_error("runtime error: division by zero");
                     unsigned long long ua = static_cast<unsigned long long>(num(registers_[instr.arg2])) & (instr.wide ? ~0ULL : 0xFFFFFFFFULL);
                     registers_[instr.arg1] = static_cast<long long>(ua % ud);
                     break;
                 }
                 long long divisor = num(registers_[instr.arg3]);
                 if (divisor == 0) throw std::runtime_error("runtime error: division by zero");
                 if (divisor != 0)
                     registers_[instr.arg1] = fin(instr, divisor == -1 ? 0 : num(registers_[instr.arg2]) % divisor);
                 break;
             }
             case Opcode::BITAND:
                 registers_[instr.arg1] = fin(instr, num(registers_[instr.arg2]) & num(registers_[instr.arg3]));
                 break;
             case Opcode::BITOR:
                 registers_[instr.arg1] = fin(instr, num(registers_[instr.arg2]) | num(registers_[instr.arg3]));
                 break;
             case Opcode::BITXOR:
                 registers_[instr.arg1] = fin(instr, num(registers_[instr.arg2]) ^ num(registers_[instr.arg3]));
                 break;
             case Opcode::BITNOT:
                 registers_[instr.arg1] = fin(instr, ~num(registers_[instr.arg2]));
                 break;
             case Opcode::SHL:
                 registers_[instr.arg1] = fin(instr, static_cast<long long>(static_cast<unsigned long long>(num(registers_[instr.arg2])) << (num(registers_[instr.arg3]) & (instr.wide ? 63 : 31))));
                 break;
             case Opcode::SHR:
                 if (instr.uns) {
                     unsigned long long ua = static_cast<unsigned long long>(num(registers_[instr.arg2])) & (instr.wide ? ~0ULL : 0xFFFFFFFFULL);
                     registers_[instr.arg1] = static_cast<long long>(ua >> (num(registers_[instr.arg3]) & (instr.wide ? 63 : 31)));
                     break;
                 }
                 registers_[instr.arg1] = fin(instr, num(registers_[instr.arg2]) >> (num(registers_[instr.arg3]) & (instr.wide ? 63 : 31)));
                 break;
             case Opcode::PRINT:
                if (instr.arg2 == 0) {
                    const Value val = registers_[instr.arg1];
                    int str_idx = string_ref_index(val, string_pool_.size());
                    if (str_idx >= 0) {
                        std::cout << string_pool_[str_idx] << "\n";
                    } else {
                        std::cout << val.n << "\n";
                    }
                } else {
                    std::cout << "\n";
                }
                break;
                          case Opcode::CALL: {
                // CALL mới: call-stack thật thay cho inline sub-interpreter.
                // (Sub-interpreter cũ không hỗ trợ CALL lồng nhau — hàm gọi
                // print/hàm khác từ trong thân hàm bị bỏ qua âm thầm.)
                int return_reg = instr.arg1;
                int target = instr.arg2;
                int argc = instr.arg3;

                if (target < 0) {
                    // Native (tham chiếu chuỗi): gọi ngay, kết quả ghi vào return_reg.
                    Value result = 0;
                    // Đích native mã hóa trong instruction: -1 - chỉ số string pool (target < 0).
                    int func_idx = -1 - target;
                    if (func_idx >= 0 && func_idx < (int)string_pool_.size()) {
                        std::string func_name = string_pool_[func_idx];
                        int func_argc = 0;
                        std::vector<Value> args(argc);
                        for (int i = 0; i < argc && i < kNumRegs - 1; i++) {
                            args[i] = registers_[i + 1];
                        }
                        auto ext = externs_.find(func_name);
                        if (ext != externs_.end()) {
                            result = call_extern(ext->second, argc, args.data());
                        } else {
                            auto func = get_function(func_name, func_argc);
                            if (func) {
                                result = func(this, argc, args.data());
                            }
                        }
                    }
                    if (return_reg >= 0 && return_reg < kNumRegs) {
                        registers_[return_reg] = result;
                    }
                } else {
                    // User function: window đã được SNAPSHOT chụp trước khi
                    // args được xếp vào param register (xem codegen). Ở đây
                    // chỉ đẩy frame và nhảy.
                    call_stack_.push_back({pc_, return_reg});
                    pc_ = target;
                }
                break;
            }
            case Opcode::PUSH:
                variables_[std::to_string(sp_)] = registers_[instr.arg1];
                sp_++;
                break;
            case Opcode::POP:
                if (sp_ > 0) {
                    sp_--;
                    registers_[instr.arg1] = variables_[std::to_string(sp_)];
                    variables_.erase(std::to_string(sp_));
                }
                break;
            case Opcode::RET:
                if (!call_stack_.empty()) {
                    auto frame = call_stack_.back();
                    call_stack_.pop_back();
                    Value retval = registers_[0];
                    // Phục hồi register window của caller.
                    if (reg_stack_.size() >= (size_t)kNumRegs) {
                        size_t base = reg_stack_.size() - kNumRegs;
                        for (int i = 0; i < kGlobalBase; i++) {
                            registers_[i] = reg_stack_[base + i];
                        }
                        reg_stack_.resize(base);
                    }
                    if (frame.second >= 0 && frame.second < kNumRegs) {
                        registers_[frame.second] = retval;
                    }
                    pc_ = frame.first;
                } else {
                    pc_ = memory_.size();
                }
                break;
            case Opcode::HLT:
                halt_value_ = registers_[0];
                pc_ = memory_.size();
                break;
            case Opcode::SNAPSHOT:
                // Chụp register window TRƯỚC khi xếp args cho user-call —
                // 保证 param của activation hiện tại không bị mất khi
                // recursive call ghi đè lên param register của chính nó.
                reg_stack_.insert(reg_stack_.end(), registers_, registers_ + kNumRegs);
                break;
            case Opcode::MARK_DRAGONOID: {
                int reg = instr.arg1;
                if (reg >= 0 && reg < kNumRegs) {
                    dragonoid_reg_to_value_[reg] = registers_[reg];
                    dragonoid_reg_set_.insert(reg);
                }
                break;
            }
            case Opcode::INIT_HEAVEN: {
                initialize_heaven();
                std::cout << "[Initialize_Heaven] Runtime reset complete (dragonoid values preserved)\n";
                pc_ = memory_.size();
                break;
            }
            case Opcode::LOAD: {
                Value p = registers_[instr.arg1];
                // Con trỏ phần tử đọc từ mảng; con trỏ thanh ghi (&x) đọc từ thanh ghi.
                if (is_elem_ref(p)) {
                    registers_[instr.arg2] = *elem_ref_slot(p);
                } else if (is_reg_ref(p)) {
                    if (p.n < 0 || p.n >= kNumRegs) throw std::runtime_error("runtime error: con trỏ thanh ghi ngoài phạm vi");
                    registers_[instr.arg2] = registers_[static_cast<int>(p.n)];
                } else {
                    throw std::runtime_error("runtime error: đọc qua giá trị không phải con trỏ");
                }
                break;
            }
            case Opcode::STORE: {
                Value p = registers_[instr.arg1];
                if (is_elem_ref(p)) {
                    *elem_ref_slot(p) = registers_[instr.arg2];
                } else if (is_reg_ref(p)) {
                    if (p.n < 0 || p.n >= kNumRegs) throw std::runtime_error("runtime error: con trỏ thanh ghi ngoài phạm vi");
                    registers_[static_cast<int>(p.n)] = registers_[instr.arg2];
                } else {
                    throw std::runtime_error("runtime error: ghi qua giá trị không phải con trỏ");
                }
                break;
            }
            case Opcode::REFREG:
                registers_[instr.arg1] = Value(Tag::Reg, instr.arg2);
                break;
                        case Opcode::ELEMPTR: {
                int array_id = static_cast<int>(registers_[instr.arg2].n);
                long long index = num(registers_[instr.arg3]);
                auto it = arrays_.find(array_id);
                if (it == arrays_.end()) throw std::runtime_error("runtime error: invalid array reference");
                if (index < 0 || index >= static_cast<long long>(it->second.size())) {
                    throw std::runtime_error("runtime error: index " + std::to_string(index) +
                                             " out of bounds for array of length " + std::to_string(it->second.size()));
                }
                registers_[instr.arg1] = make_elem_ref(array_id, index);
                break;
            }
                        case Opcode::ARR_NEW: {
                int array_id = next_array_id_++;
                // arg2 là THANH GHI chứa độ dài (codegen: emit ARR_NEW, dst, size_reg).
                int size = static_cast<int>(registers_[instr.arg2].n);
                if (size < 0) throw std::runtime_error("runtime error: negative array length " + std::to_string(size));
                std::vector<Value> elems(size, 0);
                arrays_[array_id] = elems;
                if (instr.arg1 >= 0 && instr.arg1 < kNumRegs) {
                    registers_[instr.arg1] = array_id;
                }
                break;
            }
            case Opcode::ARR_GET: {
                int array_id = static_cast<int>(registers_[instr.arg1].n);
                int index = static_cast<int>(registers_[instr.arg2].n);
                int dest_reg = instr.arg3;
                Value value = 0;
                auto it = arrays_.find(array_id);
                if (it == arrays_.end()) throw std::runtime_error("runtime error: invalid array reference");
                if (index < 0 || index >= (int)it->second.size()) {
                    throw std::runtime_error("runtime error: index " + std::to_string(index) +
                                             " out of bounds for array of length " + std::to_string(it->second.size()));
                }
                value = it->second[index];
                if (dest_reg >= 0 && dest_reg < kNumRegs) {
                    registers_[dest_reg] = value;
                }
                break;
            }
            case Opcode::ARR_SET: {
                int array_id = static_cast<int>(registers_[instr.arg1].n);
                int index = static_cast<int>(registers_[instr.arg2].n);
                Value value = registers_[instr.arg3];
                auto it = arrays_.find(array_id);
                if (it == arrays_.end()) throw std::runtime_error("runtime error: invalid array reference");
                if (index < 0 || index >= (int)it->second.size()) {
                    throw std::runtime_error("runtime error: index " + std::to_string(index) +
                                             " out of bounds for array of length " + std::to_string(it->second.size()));
                }
                it->second[index] = value;
                break;
            }
            case Opcode::ARR_LEN: {
                int array_id = static_cast<int>(registers_[instr.arg1].n);
                int dest_reg = instr.arg3;
                auto it = arrays_.find(array_id);
                if (it == arrays_.end()) throw std::runtime_error("runtime error: invalid array reference");
                int len = (int)it->second.size();
                if (dest_reg >= 0 && dest_reg < kNumRegs) {
                    registers_[dest_reg] = len;
                }
                break;
            }
            case Opcode::NEW: {
                // class_idx là tham chiếu chuỗi: đổi ra chỉ số pool.
                // arg2 là chỉ số trong string pool (codegen emit trực tiếp).
                int class_idx = instr.arg2;
                int dest_reg = instr.arg1;
                if (class_idx >= 0 && class_idx < (int)string_pool_.size()) {
                    std::string class_name = string_pool_[class_idx];
                    int instance_id = next_instance_id_++;
                    object_classes_[instance_id] = class_name;
                    object_fields_[instance_id] = {};
                    int field_count = instr.arg3;
                    for (int i = 0; i < field_count; i++) {
                        object_fields_[instance_id][i] = 0;
                    }
                    if (dest_reg >= 0 && dest_reg < kNumRegs) {
                        registers_[dest_reg] = instance_id;
                    }
                }
                break;
            }
            case Opcode::SETFIELD: {
                int instance_id = static_cast<int>(registers_[instr.arg1].n);
                int field_idx = instr.arg2;
                Value value = registers_[instr.arg3];
                object_fields_[instance_id][field_idx] = value;
                break;
            }
            case Opcode::GETFIELD: {
                int instance_id = static_cast<int>(registers_[instr.arg1].n);
                int field_idx = instr.arg2;
                int dest_reg = instr.arg3;
                Value value = 0;
                auto object_it = object_fields_.find(instance_id);
                if (object_it != object_fields_.end()) {
                    auto field_it = object_it->second.find(field_idx);
                    if (field_it != object_it->second.end()) {
                        value = field_it->second;
                    }
                }
                if (dest_reg >= 0 && dest_reg < kNumRegs) {
                    registers_[dest_reg] = value;
                }
                break;
            }
            case Opcode::SANCTION_CHECK: {
                int check_type = instr.arg1;
                int name_idx = instr.arg2;
                if (name_idx >= 0 && name_idx < (int)string_pool_.size()) {
                    std::string name = string_pool_[name_idx];
                    bool sanctioned = false;
                    if (check_type == 0) {
                        sanctioned = is_sanctioned("operator", name);
                    } else if (check_type == 1) {
                        sanctioned = is_sanctioned("invoke", name);
                    }
                    if (!sanctioned) {
                        std::string type_str = (check_type == 0) ? "operator" : "call";
                        std::cerr << "VM Sanction denied: " << type_str << " '" << name
                                  << "' not found in Sanction block\n";
                    }
                }
                break;
            }
            case Opcode::SQRT: {
                int src = instr.arg2;
                int dst = instr.arg1;
                registers_[dst] = (int)std::sqrt((double)registers_[src].n);
                break;
            }
            case Opcode::ABS: {
                int src = instr.arg2;
                int dst = instr.arg1;
                registers_[dst] = std::llabs(registers_[src].n);
                break;
            }
            case Opcode::FLOOR: {
                int src = instr.arg2;
                int dst = instr.arg1;
                registers_[dst] = (int)std::floor((double)registers_[src].n);
                break;
            }
            case Opcode::CEIL: {
                int src = instr.arg2;
                int dst = instr.arg1;
                registers_[dst] = (int)std::ceil((double)registers_[src].n);
                break;
            }
            case Opcode::POW: {
                int base = instr.arg2;
                int exp = instr.arg3;
                int dst = instr.arg1;
                registers_[dst] = (int)std::pow((double)registers_[base].n, (double)registers_[exp].n);
                break;
            }
            case Opcode::SIN: {
                int src = instr.arg2;
                int dst = instr.arg1;
                registers_[dst] = (int)std::sin((double)registers_[src].n);
                break;
            }
            case Opcode::COS: {
                int src = instr.arg2;
                int dst = instr.arg1;
                registers_[dst] = (int)std::cos((double)registers_[src].n);
                break;
            }
            case Opcode::TAN: {
                int src = instr.arg2;
                int dst = instr.arg1;
                registers_[dst] = (int)std::tan((double)registers_[src].n);
                break;
            }
            default:
                break;
        }
    }
    last_instruction_count_ = instructions_executed;
    if (instructions_executed >= max_instructions && pc_ < memory_.size()) {
        // Vòng lặp vô hạn bị cắt do giới hạn lệnh — đừng im lặng nữa.
        std::cerr << "[VM WARNING] instruction limit (" << max_instructions
                  << ") reached before program end — possible infinite loop\n";
    }
    if (pc_ < memory_.size() && instructions_executed >= max_instructions) {
        throw std::runtime_error("runtime error: execution limit of " + std::to_string(max_instructions) +
                                 " instructions exceeded (infinite loop?)");
    }
}

void VirtualMachine::print_registers() const {
    for (int i = 0; i < kNumRegs; i++) {
        std::cout << "R" << i << " = " << registers_[i].n << "\n";
    }
}

}
