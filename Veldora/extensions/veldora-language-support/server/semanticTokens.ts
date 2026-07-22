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
  ReturnStmtNode
} from "./parser.js";

type SemanticTokenType = "variable" | "parameter" | "property" | "enumMember" | "function";
type SemanticTokenModifier = "readOnly" | "static" | "declaration" | "defaultLibrary";

export interface ClassifiedToken {
  line: number;
  col: number;
  length: number;
  type: SemanticTokenType;
  modifiers: SemanticTokenModifier[];
}

interface Scope {
  variables: string[];
  parameters: string[];
  functions: string[];
}

function addScope(base: Scope): Scope {
  return { variables: [...base.variables], parameters: [...base.parameters], functions: [...base.functions] };
}

export function classifyProgram(ast: { statements: any[]; }): ClassifiedToken[] {
  const tokens: ClassifiedToken[] = [];
  const globalScope: Scope = { variables: [], parameters: [], functions: [] };

  const walkBlock = (node: BlockNode, scope: Scope, captured: boolean) => {
    for (const stmt of node.statements) {
      walkStmt(stmt, scope, captured);
    }
  };

  const walkStmt = (node: any, scope: Scope, captured: boolean) => {
    switch (node.kind) {
      case NodeKind.LetStmt: {
        const stmt = node as LetStmtNode;
        scope.variables.push(stmt.name);
        tokens.push({
          line: stmt.line,
          col: stmt.col,
          length: stmt.name.length,
          type: "variable",
          modifiers: captured ? ["defaultLibrary"] : []
        });
        if (stmt.value) walkExpr(stmt.value, scope, captured);
        break;
      }
      case NodeKind.SayStmt:
        if (node.value) walkExpr(node.value, scope, captured);
        break;
      case NodeKind.ExprStmt:
        if (node.expression) walkExpr(node.expression, scope, captured);
        break;
      case NodeKind.IfStmt: {
        const s = node as IfStmtNode;
        if (s.condition) walkExpr(s.condition, scope, captured);
        walkBlock(s.thenBlock, scope, captured);
        if (s.elseBlock) walkBlock(s.elseBlock, scope, captured);
        break;
      }
      case NodeKind.WhileStmt: {
        const s = node as WhileStmtNode;
        if (s.condition) walkExpr(s.condition, scope, captured);
        walkBlock(s.body, scope, captured);
        break;
      }
      case NodeKind.FuncDecl: {
        const fn = node as FuncDeclNode;
        tokens.push({
          line: fn.line,
          col: fn.col,
          length: fn.name.length,
          type: "function",
          modifiers: []
        });
        scope.functions.push(fn.name);
        const fnScope = addScope(scope);
        fnScope.parameters.push(...fn.params);
        const bodyScope = addScope(fnScope);
        if ((fn as any).body) walkBlock((fn as any).body, bodyScope, true);
        break;
      }
      case NodeKind.ReturnStmt:
        if (node.value) walkExpr(node.value, scope, captured);
        break;
      case NodeKind.Block:
        walkBlock(node as BlockNode, scope, captured);
        break;
    }
  };

  const walkExpr = (node: any, scope: Scope, captured: boolean) => {
    switch (node.kind) {
      case NodeKind.IdentExpr:
        if (scope.parameters.includes(node.name)) {
          tokens.push({ line: node.line, col: node.col, length: node.name.length, type: "parameter", modifiers: [] });
        } else if (scope.variables.includes(node.name)) {
          tokens.push({ line: node.line, col: node.col, length: node.name.length, type: "variable", modifiers: captured ? ["defaultLibrary"] : [] });
        } else if (scope.functions.includes(node.name)) {
          tokens.push({ line: node.line, col: node.col, length: node.name.length, type: "variable", modifiers: [] });
        } else {
          tokens.push({ line: node.line, col: node.col, length: node.name.length, type: "variable", modifiers: captured ? ["defaultLibrary"] : [] });
        }
        break;
      case NodeKind.MemberExpr: {
        const mem = node as MemberExprNode;
        walkExpr(mem.object, scope, captured);
        tokens.push({ line: mem.property.line, col: mem.property.col, length: mem.property.name.length, type: "property", modifiers: [] });
        break;
      }
      case NodeKind.CallExpr: {
        const call = node as CallExprNode;
        tokens.push({ line: call.line, col: call.col, length: call.callee.length, type: "variable", modifiers: [] });
        for (const arg of call.args ?? []) walkExpr(arg, scope, captured);
        break;
      }
      case NodeKind.BinaryExpr:
        if (node.left) walkExpr(node.left, scope, captured);
        if (node.right) walkExpr(node.right, scope, captured);
        break;
      case NodeKind.UnaryExpr:
        if (node.operand) walkExpr(node.operand, scope, captured);
        break;
      case NodeKind.StringExpr:
      case NodeKind.NumberExpr:
        break;
    }
  };

  for (const stmt of ast.statements) {
    walkStmt(stmt, globalScope, false);
  }

  return tokens;
}
