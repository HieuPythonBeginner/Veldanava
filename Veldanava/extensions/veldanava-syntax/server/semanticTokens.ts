import {
  NodeKind,
  VarDeclNode,
  ConstDeclNode,
  FuncDefNode,
  GenesisDeclNode,
  IdentifierNode,
  MemberExprNode,
  FuncCallNode,
  BlockNode,
  IfStmtNode,
  WhileStmtNode,
  ForStmtNode,
  BinaryExprNode,
  UnaryExprNode,
  ExprStmtNode,
  ReturnStmtNode,
  LiteralNode
} from "./parser.js";

type SemanticTokenType = "variable" | "parameter" | "property" | "enumMember" | "function" | "type" | "keyword" | "operator" | "inscription" | "number" | "comment" | "genus" | "composaggregate";
type SemanticTokenModifier = "readOnly" | "static" | "declaration" | "defaultLibrary" | "modification";

export interface ClassifiedToken {
  line: number;
  col: number;
  length: number;
  type: SemanticTokenType;
  modifiers: SemanticTokenModifier[];
}

interface Scope {
  variables: { name: string; line: number; col: number }[];
  parameters: { name: string; line: number; col: number }[];
  functions: { name: string; line: number; col: number }[];
  types: { name: string; line: number; col: number }[];
}

function addScope(base: Scope): Scope {
  return {
    variables: [...base.variables],
    parameters: [...base.parameters],
    functions: [...base.functions],
    types: [...base.types]
  };
}

export function classifyProgram(ast: { statements: any[]; }): ClassifiedToken[] {
  const tokens: ClassifiedToken[] = [];
  const globalScope: Scope = { variables: [], parameters: [], functions: [], types: [] };

  const walkBlock = (node: BlockNode, scope: Scope) => {
    for (const stmt of node.statements) {
      walkStmt(stmt, scope);
    }
  };

  const walkStmt = (node: any, scope: Scope) => {
    switch (node.kind) {
      case NodeKind.VarDecl: {
        const stmt = node as VarDeclNode;
        scope.variables.push({ name: stmt.name, line: stmt.line, col: stmt.col });
        tokens.push({ line: stmt.line, col: stmt.col, length: stmt.name.length, type: "variable", modifiers: stmt.is_mutable ? ["modification"] : ["readOnly"] });
        if (stmt.initializer) walkExpr(stmt.initializer, scope);
        break;
      }
      case NodeKind.ConstDecl: {
        const stmt = node as ConstDeclNode;
        scope.variables.push({ name: stmt.name, line: stmt.line, col: stmt.col });
        tokens.push({ line: stmt.line, col: stmt.col, length: stmt.name.length, type: "variable", modifiers: ["readOnly", "static"] });
        if (stmt.initializer) walkExpr(stmt.initializer, scope);
        break;
      }
      case NodeKind.GenesisDecl: {
        const decl = node as GenesisDeclNode;
        if (decl.inner_kind === "invoke") {
          scope.functions.push({ name: decl.name, line: decl.line, col: decl.col });
          tokens.push({ line: decl.line, col: decl.col, length: decl.name.length, type: "function", modifiers: [] });
          const fnScope = addScope(scope);
          for (const p of decl.params) {
            fnScope.parameters.push({ name: p.name, line: decl.line, col: decl.col });
            tokens.push({ line: decl.line, col: decl.col + decl.name.length + 1, length: p.name.length, type: "parameter", modifiers: [] });
          }
          if (decl.body) walkBlock(decl.body, fnScope);
        } else if (decl.inner_kind === "genus" || decl.inner_kind === "composaggregate") {
          scope.types.push({ name: decl.name, line: decl.line, col: decl.col });
          tokens.push({ line: decl.line, col: decl.col, length: decl.name.length, type: decl.inner_kind === "genus" ? "genus" : "composaggregate", modifiers: [] });
          if (decl.body) {
            for (const s of decl.body.statements || []) {
              if (s.kind === NodeKind.VarDecl || s.kind === NodeKind.ConstDecl) {
                const mn = s as any;
                tokens.push({ line: mn.line, col: mn.col, length: mn.name.length, type: "property", modifiers: [] });
              }
            }
            walkBlock(decl.body, scope);
          }
        }
        break;
      }
      case NodeKind.FuncDef: {
        const decl = node as FuncDefNode;
        scope.functions.push({ name: decl.name, line: decl.line, col: decl.col });
        tokens.push({ line: decl.line, col: decl.col, length: decl.name.length, type: "function", modifiers: [] });
        const fnScope = addScope(scope);
        for (const p of decl.params) {
          fnScope.parameters.push({ name: p.name, line: decl.line, col: decl.col });
          tokens.push({ line: decl.line, col: decl.col + decl.name.length + 1, length: p.name.length, type: "parameter", modifiers: [] });
        }
        if (decl.body) walkBlock(decl.body, fnScope);
        break;
      }
      case NodeKind.IfStmt: {
        const s = node as IfStmtNode;
        if (s.condition) walkExpr(s.condition, scope);
        if (s.then_block) walkBlock(s.then_block, scope);
        for (const e of s.elifs) { if (e.condition) walkExpr(e.condition, scope); if (e.block) walkBlock(e.block, scope); }
        if (s.else_block) walkBlock(s.else_block, scope);
        break;
      }
      case NodeKind.WhileStmt: {
        const s = node as WhileStmtNode;
        if (s.condition) walkExpr(s.condition, scope);
        if (s.body) walkBlock(s.body, scope);
        break;
      }
      case NodeKind.ForStmt: {
        const s = node as ForStmtNode;
        const fnScope = addScope(scope);
        fnScope.variables.push({ name: s.iterator, line: s.line, col: s.col });
        if (s.bound) walkExpr(s.bound, scope);
        if (s.body) walkBlock(s.body, fnScope);
        break;
      }
      case NodeKind.ReturnStmt:
        if (node.value) walkExpr(node.value, scope);
        break;
      case NodeKind.ExprStmt:
        if (node.expression) walkExpr(node.expression, scope);
        break;
      case NodeKind.SanctionBlock:
      case NodeKind.IncorporateStmt:
        break;
      case NodeKind.Block:
        walkBlock(node as BlockNode, scope);
        break;
    }
  };

  const walkExpr = (node: any, scope: Scope) => {
    switch (node.kind) {
      case NodeKind.Identifier: {
        const n = node as IdentifierNode;
        const param = scope.parameters.find(p => p.name === n.name);
        const var_ = scope.variables.find(v => v.name === n.name);
        const fn = scope.functions.find(f => f.name === n.name);
        const ty = scope.types.find(t => t.name === n.name);
        if (param) tokens.push({ line: n.line, col: n.col, length: n.name.length, type: "parameter", modifiers: [] });
        else if (var_) tokens.push({ line: n.line, col: n.col, length: n.name.length, type: "variable", modifiers: [] });
        else if (fn) tokens.push({ line: n.line, col: n.col, length: n.name.length, type: "function", modifiers: [] });
        else if (ty) tokens.push({ line: n.line, col: n.col, length: n.name.length, type: n.name.length <= 2 ? "type" : "genus", modifiers: [] });
        else tokens.push({ line: n.line, col: n.col, length: n.name.length, type: "variable", modifiers: ["defaultLibrary"] });
        break;
      }
      case NodeKind.MemberExpr: {
        const mem = node as MemberExprNode;
        if (mem.object) walkExpr(mem.object, scope);
        tokens.push({ line: mem.line, col: mem.col, length: mem.field.length, type: "property", modifiers: [] });
        break;
      }
      case NodeKind.FuncCall: {
        const call = node as FuncCallNode;
        tokens.push({ line: call.line, col: call.col, length: call.callee.length, type: call.callee ? "function" : "variable", modifiers: [] });
        for (const arg of call.args ?? []) walkExpr(arg, scope);
        break;
      }
      case NodeKind.BinaryExpr:
        if (node.left) walkExpr(node.left, scope);
        if (node.right) walkExpr(node.right, scope);
        break;
      case NodeKind.UnaryExpr:
        if (node.operand) walkExpr(node.operand, scope);
        break;
      case NodeKind.AddressOfExpr:
      case NodeKind.DerefExpr:
        if (node.operand) walkExpr(node.operand, scope);
        break;
      case NodeKind.IndexExpr:
        if (node.object) walkExpr(node.object, scope);
        if (node.index) walkExpr(node.index, scope);
        break;
      case NodeKind.Literal:
        if (node.literal_type === "inscription" || node.literal_type === "rune") tokens.push({ line: node.line, col: node.col, length: node.value.length, type: "inscription", modifiers: [] });
        else if (node.literal_type === "int" || node.literal_type === "float") tokens.push({ line: node.line, col: node.col, length: node.value.length, type: "number", modifiers: [] });
        else if (node.literal_type === "judgment") tokens.push({ line: node.line, col: node.col, length: node.value.length, type: "keyword", modifiers: [] });
        break;
    }
  };

  for (const stmt of ast.statements) {
    walkStmt(stmt, globalScope);
  }

  return tokens;
}
