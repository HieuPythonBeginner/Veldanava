import {
  NodeKind,
  IdentifierNode,
  FuncDefNode,
  GenesisDeclNode,
  VarDeclNode,
  ConstDeclNode,
  MemberExprNode,
  FuncCallNode,
  BlockNode,
  IfStmtNode,
  WhileStmtNode,
  ForStmtNode,
  BinaryExprNode,
  UnaryExprNode,
  AddressOfExprNode,
  DerefExprNode,
  ArrayLitNode,
  IndexExprNode,
  LiteralNode,
  ReturnStmtNode,
  SanctionBlockNode
} from "./parser.js";

interface ScopeInfo {
  variables: Map<string, { type: string | null; line: number; col: number; is_mutable?: boolean }>;
  parameters: Map<string, { type: string | null; line: number; col: number }>;
  functions: Map<string, { params: { name: string; type: string | null }[]; return_type: string | null; line: number; col: number }>;
  types: Map<string, { kind: string; line: number; col: number }>;
}

function createScope(): ScopeInfo {
  return { variables: new Map(), parameters: new Map(), functions: new Map(), types: new Map() };
}

function mergeScope(base: ScopeInfo, extra: ScopeInfo): ScopeInfo {
  const result = createScope();
  for (const [k, v] of base.variables) result.variables.set(k, v);
  for (const [k, v] of extra.variables) result.variables.set(k, v);
  for (const [k, v] of base.parameters) result.parameters.set(k, v);
  for (const [k, v] of extra.parameters) result.parameters.set(k, v);
  for (const [k, v] of base.functions) result.functions.set(k, v);
  for (const [k, v] of extra.functions) result.functions.set(k, v);
  for (const [k, v] of base.types) result.types.set(k, v);
  for (const [k, v] of extra.types) result.types.set(k, v);
  return result;
}

export function getHover(ast: any, line: number, col: number): string | null {
  const globalScope = createScope();
  const topScope = analyzeProgram(ast, globalScope);
  return findHover(topScope, line, col);
}

function analyzeProgram(ast: any, scope: ScopeInfo): ScopeInfo {
  for (const stmt of ast.statements) {
    walkStmt(stmt, scope);
  }
  return scope;
}

function walkStmt(node: any, scope: ScopeInfo) {
  switch (node.kind) {
    case NodeKind.VarDecl: {
      const n = node as VarDeclNode;
      scope.variables.set(n.name, { type: n.type, line: n.line, col: n.col, is_mutable: n.is_mutable });
      if (n.initializer) walkExpr(n.initializer, scope);
      break;
    }
    case NodeKind.ConstDecl: {
      const n = node as ConstDeclNode;
      scope.variables.set(n.name, { type: n.type, line: n.line, col: n.col, is_mutable: false });
      if (n.initializer) walkExpr(n.initializer, scope);
      break;
    }
    case NodeKind.FuncDef: {
      const n = node as FuncDefNode;
      scope.functions.set(n.name, { params: n.params, return_type: n.return_type, line: n.line, col: n.col });
      const fnScope = createScope();
      for (const k of scope.variables.keys()) fnScope.variables.set(k, scope.variables.get(k)!);
      for (const p of n.params) fnScope.parameters.set(p.name, { type: p.type, line: n.line, col: n.col });
      if (n.body) walkBlock(n.body, fnScope);
      break;
    }
    case NodeKind.GenesisDecl: {
      const n = node as GenesisDeclNode;
      if (n.inner_kind === "invoke") {
        scope.functions.set(n.name, { params: n.params, return_type: n.return_type, line: n.line, col: n.col });
        const fnScope = createScope();
        for (const k of scope.variables.keys()) fnScope.variables.set(k, scope.variables.get(k)!);
        for (const p of n.params) fnScope.parameters.set(p.name, { type: p.type, line: n.line, col: n.col });
        if (n.body) walkBlock(n.body, fnScope);
      } else if (n.inner_kind === "genus" || n.inner_kind === "composaggregate") {
        scope.types.set(n.name, { kind: n.inner_kind, line: n.line, col: n.col });
        if (n.body) {
          for (const s of n.body.statements || []) walkStmt(s, scope);
        }
      }
      break;
    }
    case NodeKind.IfStmt: {
      const n = node as IfStmtNode;
      if (n.condition) walkExpr(n.condition, scope);
      if (n.then_block) walkBlock(n.then_block, scope);
      for (const e of n.elifs) { if (e.condition) walkExpr(e.condition, scope); if (e.block) walkBlock(e.block, scope); }
      if (n.else_block) walkBlock(n.else_block, scope);
      break;
    }
    case NodeKind.WhileStmt: {
      const n = node as WhileStmtNode;
      if (n.condition) walkExpr(n.condition, scope);
      if (n.body) walkBlock(n.body, scope);
      break;
    }
    case NodeKind.ForStmt: {
      const n = node as ForStmtNode;
      const fnScope = createScope();
      for (const k of scope.variables.keys()) fnScope.variables.set(k, scope.variables.get(k)!);
      fnScope.variables.set(n.iterator, { type: null, line: n.line, col: n.col });
      if (n.bound) walkExpr(n.bound, scope);
      if (n.body) walkBlock(n.body, fnScope);
      break;
    }
    case NodeKind.ReturnStmt:
      if (node.value) walkExpr(node.value, scope);
      break;
    case NodeKind.ExprStmt:
      if (node.expression) walkExpr(node.expression, scope);
      break;
    case NodeKind.Block:
      walkBlock(node as BlockNode, scope);
      break;
  }
}

function walkBlock(node: BlockNode, scope: ScopeInfo) {
  for (const stmt of node.statements) {
    walkStmt(stmt, scope);
  }
}

function walkExpr(node: any, scope: ScopeInfo) {
  switch (node.kind) {
    case NodeKind.Identifier:
    case NodeKind.MemberExpr:
    case NodeKind.FuncCall:
    case NodeKind.BinaryExpr:
    case NodeKind.UnaryExpr:
    case NodeKind.AddressOfExpr:
    case NodeKind.DerefExpr:
    case NodeKind.IndexExpr:
    case NodeKind.Literal:
      break;
  }
}

function findHover(scope: ScopeInfo, line: number, col: number): string | null {
  for (const [name, info] of scope.variables) {
    if (info.line === line && col >= info.col && col <= info.col + name.length) {
      return `**${name}**` + (info.type ? `: \`${info.type}\`` : "") + (info.is_mutable !== undefined ? (info.is_mutable ? " (mutable)" : " (immutable)") : "");
    }
  }
  for (const [name, info] of scope.parameters) {
    if (info.line === line && col >= info.col && col <= info.col + name.length) {
      return `**${name}**` + (info.type ? `: \`${info.type}\`` : "") + " (parameter)";
    }
  }
  for (const [name, info] of scope.functions) {
    if (info.line === line && col >= info.col && col <= info.col + name.length) {
      const params = info.params.map(p => p.name + (p.type ? `: ${p.type}` : "")).join(", ");
      return `**${name}**(${params})` + (info.return_type ? ` -> \\\`${info.return_type}\\\`` : "");
    }
  }
  for (const [name, info] of scope.types) {
    if (info.line === line && col >= info.col && col <= info.col + name.length) {
      return `**${name}** ${info.kind}`;
    }
  }
  return null;
}
