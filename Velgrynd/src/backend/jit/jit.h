#pragma once
#include <vector>
#include <string>
#include "ast/ast.h"

namespace jit {

std::vector<int> compile(ast::ProgramNode* program);

}
