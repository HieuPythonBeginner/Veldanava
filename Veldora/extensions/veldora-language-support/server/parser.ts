import * as path from "path";
import * as fs from "fs";

export enum TokenType {
  Ident,
  Number,
  String,
  Let,
  Be,
  Add,
  Subtract,
  Multiply,
  Divide,
  Equals,
  NotEquals,
  LessThan,
  GreaterThan,
  LessOrEqual,
  GreaterOrEqual,
  And,
  Or,
  Not,
  If,
  Then,
  Else,
  End,
  While,
  Begin,
  Say,
  Func,
  Return,
  LeftParen,
  RightParen,
  Comma,
  Colon,
  Semicolon,
  Dot,
  Newline,
  Indent,
  Dedent,
  Eof,
  Error
}

export interface Token {
  type: TokenType;
  lexeme: string;
  line: number;
  col: number;
}

const KEYWORDS: Record<string, TokenType> = {
  let: TokenType.Let,
  be: TokenType.Be,
  add: TokenType.Add,
  subtract: TokenType.Subtract,
  multiply: TokenType.Multiply,
  divide: TokenType.Divide,
  equals: TokenType.Equals,
  not_equals: TokenType.NotEquals,
  less_than: TokenType.LessThan,
  greater_than: TokenType.GreaterThan,
  less_or_equal: TokenType.LessOrEqual,
  greater_or_equal: TokenType.GreaterOrEqual,
  and: TokenType.And,
  or: TokenType.Or,
  not: TokenType.Not,
  if: TokenType.If,
  then: TokenType.Then,
  else: TokenType.Else,
  end: TokenType.End,
  while: TokenType.While,
  begin: TokenType.Begin,
  say: TokenType.Say,
  func: TokenType.Func,
  return: TokenType.Return
};

function isIdentStart(c: string): boolean {
  return /[A-Za-z_]/.test(c);
}

function isIdentChar(c: string): boolean {
  return /[A-Za-z0-9_]/.test(c);
}

export function tokenize(src: string): Token[] {
  const tokens: Token[] = [];
  let i = 0;
  let line = 1;
  let col = 1;

  const makeToken = (type: TokenType, lexeme: string) => {
    tokens.push({ type, lexeme, line, col });
    col += lexeme.length;
  };

  const skipComment = () => {
    while (i < src.length && src[i] !== "\n") {
      i++;
      col++;
    }
  };

  while (i < src.length) {
    const c = src[i];

    if (/\s/.test(c)) {
      if (c === "\n") {
        tokens.push({ type: TokenType.Newline, lexeme: "\n", line, col });
        line++;
        col = 1;
      } else {
        col++;
      }
      i++;
      continue;
    }

    if (c === "#") {
      skipComment();
      continue;
    }

    if (c === '"') {
      i++;
      col++;
      let result = "";
      while (i < src.length && src[i] !== '"') {
        if (src[i] === "\\" && i + 1 < src.length) {
          i++;
          const next = src[i++];
          if (next === "n") result += "\n";
          else if (next === "t") result += "\t";
          else if (next === '"') result += '"';
          else if (next === "\\") result += "\\";
          else { result += "\\"; result += next; }
        } else {
          result += src[i++];
          col++;
        }
      }
      if (i < src.length) i++;
      tokens.push({ type: TokenType.String, lexeme: result, line: line, col: col - result.length });
      col += result.length;
      continue;
    }

    if (/\d/.test(c)) {
      let start = i;
      while (i < src.length && /\d/.test(src[i])) { i++; col++; }
      tokens.push({ type: TokenType.Number, lexeme: src.substring(start, i), line: line, col: col - (i - start) });
      continue;
    }

    if (c === "(") { makeToken(TokenType.LeftParen, "("); i++; continue; }
    if (c === ")") { makeToken(TokenType.RightParen, ")"); i++; continue; }
    if (c === ",") { makeToken(TokenType.Comma, ","); i++; continue; }
    if (c === ":") { makeToken(TokenType.Colon, ":"); i++; continue; }
    if (c === ";") { makeToken(TokenType.Semicolon, ";"); i++; continue; }
    if (c === ".") { makeToken(TokenType.Dot, "."); i++; continue; }

    if (isIdentStart(c)) {
      let start = i;
      while (i < src.length && isIdentChar(src[i])) { i++; col++; }
      const word = src.substring(start, i);
      const kw = KEYWORDS[word];
      if (kw !== undefined) {
        tokens.push({ type: kw, lexeme: word, line: line, col: col - word.length });
      } else {
        tokens.push({ type: TokenType.Ident, lexeme: word, line: line, col: col - word.length });
      }
      continue;
    }

    tokens.push({ type: TokenType.Error, lexeme: c, line: line, col: col });
    i++;
    col++;
  }

  tokens.push({ type: TokenType.Eof, lexeme: "", line: line, col: col });
  return tokens;
}

export enum NodeKind {
  Program,
  LetStmt,
  SayStmt,
  IfStmt,
  WhileStmt,
  FuncDecl,
  ReturnStmt,
  ExprStmt,
  BinaryExpr,
  UnaryExpr,
  CallExpr,
  IdentExpr,
  NumberExpr,
  StringExpr,
  Block,
  MemberExpr
}

export interface Node {
  kind: NodeKind;
  line: number;
  col: number;
}

export interface ExprNode extends Node {
  kind: NodeKind.BinaryExpr | NodeKind.UnaryExpr | NodeKind.CallExpr | NodeKind.IdentExpr | NodeKind.NumberExpr | NodeKind.StringExpr | NodeKind.MemberExpr;
}

export interface StmtNode extends Node {
  kind: NodeKind.LetStmt | NodeKind.SayStmt | NodeKind.IfStmt | NodeKind.WhileStmt | NodeKind.FuncDecl | NodeKind.ReturnStmt | NodeKind.ExprStmt | NodeKind.Block | NodeKind.Program;
}

export interface ProgramNode extends StmtNode {
  kind: NodeKind.Program;
  statements: StmtNode[];
}

export interface BlockNode extends StmtNode {
  kind: NodeKind.Block;
  statements: StmtNode[];
}

export interface LetStmtNode extends StmtNode {
  kind: NodeKind.LetStmt;
  name: string;
  value: ExprNode | null;
}

export interface SayStmtNode extends StmtNode {
  kind: NodeKind.SayStmt;
  value: ExprNode | null;
}

export interface IfStmtNode extends StmtNode {
  kind: NodeKind.IfStmt;
  condition: ExprNode | null;
  thenBlock: BlockNode;
  elseBlock: BlockNode | null;
}

export interface WhileStmtNode extends StmtNode {
  kind: NodeKind.WhileStmt;
  condition: ExprNode | null;
  body: BlockNode;
}

export interface FuncDeclNode extends StmtNode {
  kind: NodeKind.FuncDecl;
  name: string;
  params: string[];
  body: BlockNode;
}

export interface ExprStmtNode extends StmtNode {
  kind: NodeKind.ExprStmt;
  expression: ExprNode | null;
}

export interface ReturnStmtNode extends StmtNode {
  kind: NodeKind.ReturnStmt;
  value: ExprNode | null;
}

export interface BinaryExprNode extends ExprNode {
  kind: NodeKind.BinaryExpr;
  op: string;
  left: ExprNode;
  right: ExprNode;
}

export interface UnaryExprNode extends ExprNode {
  kind: NodeKind.UnaryExpr;
  op: string;
  operand: ExprNode;
}

export interface CallExprNode extends ExprNode {
  kind: NodeKind.CallExpr;
  callee: string;
  args: ExprNode[];
}

export interface IdentExprNode extends ExprNode {
  kind: NodeKind.IdentExpr;
  name: string;
}

export interface NumberExprNode extends ExprNode {
  kind: NodeKind.NumberExpr;
  value: number;
}

export interface StringExprNode extends ExprNode {
  kind: NodeKind.StringExpr;
  value: string;
}

export interface MemberExprNode extends ExprNode {
  kind: NodeKind.MemberExpr;
  object: ExprNode;
  property: IdentExprNode;
}

class Parser {
  private pos = 0;
  constructor(private tokens: Token[]) {}

  peek(): Token { return this.tokens[this.pos] ?? this.tokens[this.tokens.length - 1]; }
  advance(): Token { return this.tokens[this.pos++]; }
  check(type: TokenType): boolean { return this.peek().type === type; }
  match(type: TokenType): boolean { if (this.check(type)) { this.pos++; return true; } return false; }
  expect(type: TokenType, msg: string): Token {
    if (this.check(type)) return this.advance();
    throw new Error(`${msg} at ${this.peek().line}:${this.peek().col}`);
  }

  parseProgram(): ProgramNode {
    const node: ProgramNode = {
      kind: NodeKind.Program,
      line: 1,
      col: 1,
      statements: []
    };
    while (!this.check(TokenType.Eof)) {
      if (this.check(TokenType.Newline) || this.check(TokenType.Semicolon)) { this.advance(); continue; }
      node.statements.push(this.statement());
      if (this.check(TokenType.Newline) || this.check(TokenType.Semicolon)) this.advance();
    }
    return node;
  }

  parseBlock(): BlockNode {
    const node: BlockNode = {
      kind: NodeKind.Block,
      line: this.peek().line,
      col: this.peek().col,
      statements: []
    };
    while (!this.check(TokenType.End) && !this.check(TokenType.Else) && !this.check(TokenType.Eof)) {
      if (this.check(TokenType.Newline) || this.check(TokenType.Semicolon)) { this.advance(); continue; }
      node.statements.push(this.statement());
      if (this.check(TokenType.Newline) || this.check(TokenType.Semicolon)) this.advance();
    }
    return node;
  }

  statement(): StmtNode {
    if (this.match(TokenType.Let)) {
      if (!this.check(TokenType.Ident)) throw new Error("Expected variable name after 'let'");
      const name = this.advance();
      const expectBe = this.match(TokenType.Equals) || this.match(TokenType.Be);
      if (!expectBe) throw new Error("Expected 'equals' or 'be' in let statement");
      const value = this.expression();
      const stmt: LetStmtNode = {
        kind: NodeKind.LetStmt,
        line: name.line,
        col: name.col,
        name: name.lexeme,
        value
      };
      return stmt;
    }

    if (this.match(TokenType.Say)) {
      const val = this.expression();
      const stmt: SayStmtNode = {
        kind: NodeKind.SayStmt,
        line: val.line,
        col: val.col,
        value: val
      };
      return stmt;
    }

    if (this.match(TokenType.If)) {
      const condition = this.parseEquality();
      this.expect(TokenType.Then, "Expected 'then' after condition");
      const thenBlock = this.parseBlock();
      const stmt: IfStmtNode = {
        kind: NodeKind.IfStmt,
        line: condition.line,
        col: condition.col,
        condition,
        thenBlock,
        elseBlock: null
      };
      if (this.match(TokenType.Else)) stmt.elseBlock = this.parseBlock();
      this.expect(TokenType.End, "Expected 'end' to close if block");
      return stmt;
    }

    if (this.match(TokenType.While)) {
      const condition = this.parseEquality();
      this.expect(TokenType.Then, "Expected 'then' after while condition");
      const body = this.parseBlock();
      const stmt: WhileStmtNode = {
        kind: NodeKind.WhileStmt,
        line: condition.line,
        col: condition.col,
        condition,
        body
      };
      this.expect(TokenType.End, "Expected 'end' to close while block");
      return stmt;
    }

    if (this.match(TokenType.Func)) {
      if (!this.check(TokenType.Ident)) throw new Error("Expected function name after 'func'");
      const name = this.advance();
      const decl: FuncDeclNode = {
        kind: NodeKind.FuncDecl,
        line: name.line,
        col: name.col,
        name: name.lexeme,
        params: [],
        body: { kind: NodeKind.Block, line: 0, col: 0, statements: [] }
      };
      if (this.match(TokenType.LeftParen)) {
        while (!this.check(TokenType.RightParen) && !this.check(TokenType.Eof)) {
          if (!this.check(TokenType.Ident)) throw new Error("Expected parameter name");
          decl.params.push(this.advance().lexeme);
          if (!this.match(TokenType.Comma)) break;
        }
        this.expect(TokenType.RightParen, "Expected ')' after parameters");
      }
      decl.body = this.parseBlock();
      this.expect(TokenType.End, "Expected 'end' to close func block");
      return decl;
    }

    if (this.match(TokenType.Return)) {
      const stmt: ReturnStmtNode = {
        kind: NodeKind.ReturnStmt,
        line: this.peek().line,
        col: this.peek().col,
        value: this.expression()
      };
      return stmt;
    }

    const expr = this.expression();
    return { kind: NodeKind.ExprStmt, line: expr.line, col: expr.col, expression: expr } as ExprStmtNode;
  }

  expression(): ExprNode { return this.parseEquality(); }

  parseEquality(): ExprNode {
    let left = this.parseComparison();
    while (this.match(TokenType.Equals) || this.match(TokenType.NotEquals)) {
      const op = this.tokens[this.pos - 1];
      const right = this.parseComparison();
      left = {
        kind: NodeKind.BinaryExpr,
        line: op.line,
        col: op.col,
        op: op.lexeme,
        left,
        right
      } as BinaryExprNode;
    }
    return left;
  }

  parseComparison(): ExprNode {
    let left = this.parseTerm();
    while ([TokenType.LessThan, TokenType.GreaterThan, TokenType.LessOrEqual, TokenType.GreaterOrEqual].some(t => this.check(t))) {
      const op = this.advance();
      const right = this.parseTerm();
      left = {
        kind: NodeKind.BinaryExpr,
        line: op.line,
        col: op.col,
        op: op.lexeme,
        left,
        right
      } as BinaryExprNode;
    }
    return left;
  }

  parseTerm(): ExprNode {
    let left = this.parseFactor();
    while (this.match(TokenType.Add) || this.match(TokenType.Subtract)) {
      const op = this.tokens[this.pos - 1];
      const right = this.parseFactor();
      left = {
        kind: NodeKind.BinaryExpr,
        line: op.line,
        col: op.col,
        op: op.lexeme,
        left,
        right
      } as BinaryExprNode;
    }
    return left;
  }

  parseFactor(): ExprNode {
    let left = this.parseUnary();
    while (this.match(TokenType.Multiply) || this.match(TokenType.Divide)) {
      const op = this.tokens[this.pos - 1];
      const right = this.parseUnary();
      left = {
        kind: NodeKind.BinaryExpr,
        line: op.line,
        col: op.col,
        op: op.lexeme,
        left,
        right
      } as BinaryExprNode;
    }
    return left;
  }

  parseUnary(): ExprNode {
    if ([TokenType.Add, TokenType.Subtract, TokenType.Not].some(t => this.check(t))) {
      const op = this.advance();
      const operand = this.parseUnary();
      return {
        kind: NodeKind.UnaryExpr,
        line: op.line,
        col: op.col,
        op: op.lexeme,
        operand
      } as UnaryExprNode;
    }
    return this.parsePostfix();
  }

  parsePostfix(): ExprNode {
    let expr = this.primary();
    while (true) {
      if (this.match(TokenType.Dot)) {
        const dot = this.tokens[this.pos - 1];
        if (!this.check(TokenType.Ident)) throw new Error("Expected property name after '.'");
        const prop = this.advance();
        const propNode: IdentExprNode = { kind: NodeKind.IdentExpr, line: prop.line, col: prop.col, name: prop.lexeme };
        expr = {
          kind: NodeKind.MemberExpr,
          line: expr.line,
          col: expr.col,
          object: expr,
          property: propNode
        } as MemberExprNode;
      } else if (this.match(TokenType.LeftParen)) {
        const paren = this.tokens[this.pos - 1];
        const args: ExprNode[] = [];
        if (!this.check(TokenType.RightParen)) {
          args.push(this.expression());
          while (this.match(TokenType.Comma)) {
            if (this.check(TokenType.RightParen)) break;
            args.push(this.expression());
          }
        }
        this.expect(TokenType.RightParen, "Expected ')' after call args");
        const callee = (expr as IdentExprNode).kind === NodeKind.IdentExpr ? (expr as IdentExprNode).name : "";
        expr = {
          kind: NodeKind.CallExpr,
          line: expr.line,
          col: expr.col,
          callee,
          args
        } as CallExprNode;
      } else {
        break;
      }
    }
    return expr;
  }

  primary(): ExprNode {
    if (this.match(TokenType.Number)) {
      const t = this.tokens[this.pos - 1];
      return { kind: NodeKind.NumberExpr, line: t.line, col: t.col, value: Number.parseInt(t.lexeme, 10) } as NumberExprNode;
    }
    if (this.match(TokenType.String)) {
      const t = this.tokens[this.pos - 1];
      return { kind: NodeKind.StringExpr, line: t.line, col: t.col, value: t.lexeme } as StringExprNode;
    }
    if (this.match(TokenType.Ident)) {
      const name = this.tokens[this.pos - 1];
      return { kind: NodeKind.IdentExpr, line: name.line, col: name.col, name: name.lexeme } as IdentExprNode;
    }
    if (this.match(TokenType.LeftParen)) {
      const expr = this.expression();
      this.expect(TokenType.RightParen, "Expected ')' after expression");
      return expr;
    }
    const t = this.peek();
    throw new Error(`Unexpected token in expression: ${t.lexeme} at ${t.line}:${t.col}`);
  }
}

export { Parser };

export function parseSource(src: string): ProgramNode {
  const tokens = tokenize(src);
  const parser = new Parser(tokens);
  return parser.parseProgram();
}
