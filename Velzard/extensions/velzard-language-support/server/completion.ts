import {
  NodeKind,
  BlockNode,
  VarDeclNode,
  FreezeDeclNode,
  AbsoluteDeclNode,
  FrostStmtNode,
  FuncDefNode,
  CrystalDeclNode,
  IdentifierNode,
  MemberExprNode,
  FuncCallNode,
  IfStmtNode,
  WhileStmtNode,
  ForStmtNode,
  BinaryExprNode,
  UnaryExprNode,
  ArrayLitNode,
  IndexExprNode,
  LiteralNode,
  ExprStmtNode,
  ReturnStmtNode
} from "./parser.js";

interface ScopeInfo {
  variables: Map<string, { line: number; col: number }>;
  parameters: Map<string, { line: number; col: number }>;
  functions: Map<string, { line: number; col: number }>;
  types: Map<string, { line: number; col: number }>;
}

function createScope(): ScopeInfo {
  return { variables: new Map(), parameters: new Map(), functions: new Map(), types: new Map() };
}

export function getCompletions(ast: any, line: number, col: number, trigger?: string): string[] {
  const globalScope = createScope();
  analyzeProgram(ast, globalScope);
  const items: string[] = [];
  for (const name of globalScope.variables.keys()) items.push(name);
  for (const name of globalScope.parameters.keys()) items.push(name);
  for (const name of globalScope.functions.keys()) items.push(name);
  for (const name of globalScope.types.keys()) items.push(name);
  return items;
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
      scope.variables.set(n.name, { line: n.line, col: n.col });
      if (n.initializer) walkExpr(n.initializer, scope);
      break;
    }
    case NodeKind.FreezeDecl: {
      const n = node as FreezeDeclNode;
      scope.variables.set(n.name, { line: n.line, col: n.col });
      if (n.initializer) walkExpr(n.initializer, scope);
      break;
    }
    case NodeKind.AbsoluteDecl: {
      const n = node as AbsoluteDeclNode;
      scope.variables.set(n.name, { line: n.line, col: n.col });
      if (n.initializer) walkExpr(n.initializer, scope);
      break;
    }
    case NodeKind.FrostStmt: {
      const n = node as FrostStmtNode;
      scope.variables.set(n.name, { line: n.line, col: n.col });
      if (n.initializer) walkExpr(n.initializer, scope);
      break;
    }
    case NodeKind.FuncDef: {
      const n = node as FuncDefNode;
      scope.functions.set(n.name, { line: n.line, col: n.col });
      const fnScope = createScope();
      for (const k of scope.variables.keys()) fnScope.variables.set(k, scope.variables.get(k)!);
      for (const p of n.params) fnScope.parameters.set(p.name, { line: n.line, col: n.col });
      if (n.body) walkBlock(n.body, fnScope);
      break;
    }
    case NodeKind.CrystalDecl: {
      const n = node as CrystalDeclNode;
      scope.types.set(n.name, { line: n.line, col: n.col });
      if (n.body) walkBlock(n.body, scope);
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
      fnScope.variables.set(n.iterator, { line: n.line, col: n.col });
      if (n.iterable) walkExpr(n.iterable, scope);
      if (n.body) walkBlock(n.body, fnScope);
      break;
    }
    case NodeKind.ReturnStmt:
      if (node.value) walkExpr(node.value, scope);
      break;
    case NodeKind.ExprStmt:
      if (node.expression) walkExpr(node.expression, scope);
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
}

function walkBlock(node: BlockNode, scope: ScopeInfo) {
  for (const stmt of node.statements) walkStmt(stmt, scope);
}

function walkExpr(node: any, scope: ScopeInfo) {
  switch (node.kind) {
    case NodeKind.Identifier: case NodeKind.MemberExpr: case NodeKind.FuncCall:
    case NodeKind.BinaryExpr: case NodeKind.UnaryExpr: case NodeKind.ArrayLit: case NodeKind.IndexExpr:
    case NodeKind.Literal:
      break;
  }
}
