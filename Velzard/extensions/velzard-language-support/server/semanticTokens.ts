import {
  NodeKind,
  VarDeclNode,
  FreezeDeclNode,
  AbsoluteDeclNode,
  FrostStmtNode,
  FuncDefNode,
  CrystalDeclNode,
  IdentifierNode,
  MemberExprNode,
  FuncCallNode,
  BlockNode,
  IfStmtNode,
  WhileStmtNode,
  ForStmtNode,
  BinaryExprNode,
  UnaryExprNode,
  ArrayLitNode,
  IndexExprNode,
  LiteralNode,
  ReturnStmtNode,
  ExprStmtNode
} from "./parser.js";

type SemanticTokenType = "variable" | "parameter" | "property" | "enumMember" | "function" | "type" | "keyword" | "operator" | "string" | "number" | "comment" | "class" | "struct";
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
  return { variables: [...base.variables], parameters: [...base.parameters], functions: [...base.functions], types: [...base.types] };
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
      case NodeKind.FreezeDecl: {
        const stmt = node as FreezeDeclNode;
        scope.variables.push({ name: stmt.name, line: stmt.line, col: stmt.col });
        tokens.push({ line: stmt.line, col: stmt.col, length: stmt.name.length, type: "variable", modifiers: ["readOnly", "static"] });
        if (stmt.initializer) walkExpr(stmt.initializer, scope);
        break;
      }
      case NodeKind.AbsoluteDecl: {
        const stmt = node as AbsoluteDeclNode;
        scope.variables.push({ name: stmt.name, line: stmt.line, col: stmt.col });
        tokens.push({ line: stmt.line, col: stmt.col, length: stmt.name.length, type: "variable", modifiers: ["readOnly", "static"] });
        if (stmt.initializer) walkExpr(stmt.initializer, scope);
        break;
      }
      case NodeKind.FrostStmt: {
        const stmt = node as FrostStmtNode;
        scope.variables.push({ name: stmt.name, line: stmt.line, col: stmt.col });
        tokens.push({ line: stmt.line, col: stmt.col, length: stmt.name.length, type: "variable", modifiers: ["modification"] });
        if (stmt.initializer) walkExpr(stmt.initializer, scope);
        break;
      }
      case NodeKind.FuncDef: {
        const fn = node as FuncDefNode;
        scope.functions.push({ name: fn.name, line: fn.line, col: fn.col });
        tokens.push({ line: fn.line, col: fn.col, length: fn.name.length, type: "function", modifiers: [] });
        const fnScope = addScope(scope);
        for (const p of fn.params) {
          fnScope.parameters.push({ name: p.name, line: fn.line, col: fn.col });
          tokens.push({ line: fn.line, col: fn.col + fn.name.length + 1, length: p.name.length, type: "parameter", modifiers: [] });
        }
        if (fn.body) walkBlock(fn.body, fnScope);
        break;
      }
      case NodeKind.CrystalDecl: {
        const decl = node as CrystalDeclNode;
        scope.types.push({ name: decl.name, line: decl.line, col: decl.col });
        tokens.push({ line: decl.line, col: decl.col, length: decl.name.length, type: "class", modifiers: [] });
        if (decl.body) walkBlock(decl.body, scope);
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
        if (s.iterable) walkExpr(s.iterable, scope);
        if (s.body) walkBlock(s.body, fnScope);
        break;
      }
      case NodeKind.ReturnStmt:
        if (node.value) walkExpr(node.value, scope);
        break;
      case NodeKind.ExprStmt:
      case NodeKind.PreserveStmt:
      case NodeKind.SuspendStmt:
      case NodeKind.FixationStmt:
      case NodeKind.ThawStmt:
        if (node.expression) walkExpr(node.expression, scope);
        if (node.name) tokens.push({ line: node.line, col: node.col, length: node.name.length, type: "variable", modifiers: [] });
        break;
      case NodeKind.StillBlock:
      case NodeKind.EternalBlock: {
        const s = node as any;
        if (s.body) walkBlock(s.body, scope);
        break;
      }
      case NodeKind.Block:
        walkBlock(node as BlockNode, scope);
        break;
    }
  };

  const walkExpr = (node: any, scope: Scope) => {
    switch (node.kind) {
      case NodeKind.Identifier:
        if (scope.parameters.find(p => p.name === node.name)) {
          tokens.push({ line: node.line, col: node.col, length: node.name.length, type: "parameter", modifiers: [] });
        } else if (scope.variables.find(v => v.name === node.name)) {
          tokens.push({ line: node.line, col: node.col, length: node.name.length, type: "variable", modifiers: [] });
        } else if (scope.functions.find(f => f.name === node.name)) {
          tokens.push({ line: node.line, col: node.col, length: node.name.length, type: "function", modifiers: [] });
        } else if (scope.types.find(t => t.name === node.name)) {
          tokens.push({ line: node.line, col: node.col, length: node.name.length, type: "type", modifiers: [] });
        } else {
          tokens.push({ line: node.line, col: node.col, length: node.name.length, type: "variable", modifiers: ["defaultLibrary"] });
        }
        break;
      case NodeKind.MemberExpr: {
        const mem = node as MemberExprNode;
        if (mem.object) walkExpr(mem.object, scope);
        tokens.push({ line: mem.line, col: mem.col, length: mem.field.length, type: "property", modifiers: [] });
        break;
      }
      case NodeKind.FuncCall: {
        const call = node as FuncCallNode;
        tokens.push({ line: call.line, col: call.col, length: call.callee.length, type: "function", modifiers: [] });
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
      case NodeKind.Literal:
        if (node.literal_type === "string" || node.literal_type === "char") tokens.push({ line: node.line, col: node.col, length: node.value.length, type: "string", modifiers: [] });
        else if (node.literal_type === "int" || node.literal_type === "float") tokens.push({ line: node.line, col: node.col, length: node.value.length, type: "number", modifiers: [] });
        else if (node.literal_type === "bool") tokens.push({ line: node.line, col: node.col, length: node.value.length, type: "keyword", modifiers: [] });
        break;
      case NodeKind.ArrayLit:
        for (const e of node.elements ?? []) walkExpr(e, scope);
        break;
      case NodeKind.IndexExpr:
        if (node.object) walkExpr(node.object, scope);
        if (node.index) walkExpr(node.index, scope);
        break;
    }
  };

  for (const stmt of ast.statements) {
    walkStmt(stmt, globalScope);
  }

  return tokens;
}
