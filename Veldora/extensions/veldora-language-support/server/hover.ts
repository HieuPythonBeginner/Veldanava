import {
  NodeKind,
  LetStmtNode,
  FuncDeclNode,
  IdentExprNode,
  MemberExprNode,
  CallExprNode,
  BlockNode,
  IfStmtNode,
  WhileStmtNode,
  BinaryExprNode,
  UnaryExprNode,
  StringExprNode,
  NumberExprNode,
  ExprStmtNode,
  ReturnStmtNode,
  SayStmtNode
} from "./parser.js";

interface ScopeInfo {
  variables: Map<string, { line: number; col: number }>;
  parameters: Map<string, { line: number; col: number }>;
  functions: Map<string, { params: string[]; line: number; col: number }>;
}

function createScope(): ScopeInfo {
  return { variables: new Map(), parameters: new Map(), functions: new Map() };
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
    case NodeKind.LetStmt: {
      const n = node as LetStmtNode;
      scope.variables.set(n.name, { line: n.line, col: n.col });
      if (n.value) walkExpr(n.value, scope);
      break;
    }
    case NodeKind.FuncDecl: {
      const n = node as FuncDeclNode;
      scope.functions.set(n.name, { params: n.params, line: n.line, col: n.col });
      const fnScope = createScope();
      for (const k of scope.variables.keys()) fnScope.variables.set(k, scope.variables.get(k)!);
      for (const p of n.params) fnScope.parameters.set(p, { line: n.line, col: n.col });
      if (n.body) walkBlock(n.body, fnScope);
      break;
    }
    case NodeKind.IfStmt: {
      const n = node as IfStmtNode;
      if (n.condition) walkExpr(n.condition, scope);
      if (n.thenBlock) walkBlock(n.thenBlock, scope);
      if (n.elseBlock) walkBlock(n.elseBlock, scope);
      break;
    }
    case NodeKind.WhileStmt: {
      const n = node as WhileStmtNode;
      if (n.condition) walkExpr(n.condition, scope);
      if (n.body) walkBlock(n.body, scope);
      break;
    }
    case NodeKind.ReturnStmt:
      if (node.value) walkExpr(node.value, scope);
      break;
    case NodeKind.ExprStmt:
      if (node.expression) walkExpr(node.expression, scope);
      break;
    case NodeKind.SayStmt:
      if (node.value) walkExpr(node.value, scope);
      break;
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
    case NodeKind.IdentExpr: case NodeKind.MemberExpr: case NodeKind.CallExpr:
    case NodeKind.BinaryExpr: case NodeKind.UnaryExpr: case NodeKind.NumberExpr: case NodeKind.StringExpr:
      break;
  }
}

function findHover(scope: ScopeInfo, line: number, col: number): string | null {
  for (const [name, info] of scope.variables) {
    if (info.line === line && col >= info.col && col <= info.col + name.length) {
      return `**${name}** (variable)`;
    }
  }
  for (const [name, info] of scope.parameters) {
    if (info.line === line && col >= info.col && col <= info.col + name.length) {
      return `**${name}** (parameter)`;
    }
  }
  for (const [name, info] of scope.functions) {
    if (info.line === line && col >= info.col && col <= info.col + name.length) {
      return `**${name}**(${info.params.join(", ")}) (function)`;
    }
  }
  return null;
}
