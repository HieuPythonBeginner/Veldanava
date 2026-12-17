#pragma once
// Native builtins dùng chung cho trình biên dịch (veldanc):
//   - heap:   malloc / free / mem_get / mem_set / mem_len (khối có trạng thái)
//   - enum:   Option<T> / Result<T,E> (some, none, ok, err, is_*, unwrap*)
#include "vm.h"

namespace vm {

void register_runtime_natives(VirtualMachine& machine);

}  // namespace vm
