import {
  NodeKind,
  BlockNode,
  LetStmtNode,
  FuncDeclNode,
  IdentExprNode,
  MemberExprNode,
  CallExprNode,
  IfStmtNode,
  WhileStmtNode,
  BinaryExprNode,
  UnaryExprNode,
  ExprStmtNode,
  ReturnStmtNode,
  SayStmtNode
} from "./parser.js";

interface ScopeInfo {
  variables: Map<string, { line: number; col: number }>;
  parameters: Map<string, { line: number; col: number }>;
  functions: Map<string, { line: number; col: number }>;
}

function createScope(): ScopeInfo {
  return { variables: new Map(), parameters: new Map(), functions: new Map() };
}

export function getCompletions(ast: any, line: number, col: number, trigger?: string): string[] {
  const globalScope = createScope();
  analyzeProgram(ast, globalScope);
  const items: string[] = [];
  for (const name of globalScope.variables.keys()) items.push(name);
  for (const name of globalScope.parameters.keys()) items.push(name);
  for (const name of globalScope.functions.keys()) items.push(name);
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
    case NodeKind.LetStmt: {
      const n = node as LetStmtNode;
      scope.variables.set(n.name, { line: n.line, col: n.col });
      if (n.value) walkExpr(n.value, scope);
      break;
    }
    case NodeKind.FuncDecl: {
      const n = node as FuncDeclNode;
      scope.functions.set(n.name, { line: n.line, col: n.col });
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
