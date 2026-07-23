import * as path from "path";
import * as fs from "fs";

export enum TokenType {
  Ident,
  Number,
  Float,
  String,
  Char,
  Let,
  Const,
  Var,
  Func,
  Class,
  Struct,
  If,
  Else,
  Elif,
  While,
  For,
  In,
  Break,
  Continue,
  Return,
  And,
  Or,
  Not,
  Freeze,
  Thaw,
  Crystal,
  Preserve,
  Suspend,
  Fixation,
  Still,
  Frost,
  Eternal,
  Absolute,
  I32,
  I64,
  U32,
  U64,
  F32,
  F64,
  Bool,
  Void,
  StringKw,
  CharKw,
  Add,
  Sub,
  Mul,
  Div,
  Mod,
  Lt,
  Gt,
  Le,
  Ge,
  Eq,
  Ne,
  Assign,
  LeftParen,
  RightParen,
  LeftBrace,
  RightBrace,
  LeftBracket,
  RightBracket,
  Comma,
  Semicolon,
  Dot,
  Colon,
  Arrow,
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
  const: TokenType.Const,
  var: TokenType.Var,
  func: TokenType.Func,
  class: TokenType.Class,
  struct: TokenType.Struct,
  if: TokenType.If,
  else: TokenType.Else,
  elif: TokenType.Elif,
  while: TokenType.While,
  for: TokenType.For,
  in: TokenType.In,
  break: TokenType.Break,
  continue: TokenType.Continue,
  return: TokenType.Return,
  and: TokenType.And,
  or: TokenType.Or,
  not: TokenType.Not,
  freeze: TokenType.Freeze,
  thaw: TokenType.Thaw,
  crystal: TokenType.Crystal,
  preserve: TokenType.Preserve,
  suspend: TokenType.Suspend,
  fixation: TokenType.Fixation,
  still: TokenType.Still,
  frost: TokenType.Frost,
  eternal: TokenType.Eternal,
  absolute: TokenType.Absolute,
  i32: TokenType.I32,
  i64: TokenType.I64,
  u32: TokenType.U32,
  u64: TokenType.U64,
  f32: TokenType.F32,
  f64: TokenType.F64,
  bool: TokenType.Bool,
  void: TokenType.Void,
  string: TokenType.StringKw,
  char: TokenType.CharKw
};

function isIdentStart(c: string): boolean {
  return /[A-Za-z_]/.test(c);
}

function isIdentChar(c: string): boolean {
  return /[A-Za-z0-9_]/.test(c);
}

function readString(src: string, i: number, line: number, col: number): { value: string; pos: number } {
  if (src[i] !== '"') throw new Error(`Expected '"' at ${line}:${col}`);
  i++;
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
    }
  }
  if (i < src.length) i++;
  return { value: result, pos: i };
}

function readChar(src: string, i: number, line: number, col: number): { value: string; pos: number } {
  if (src[i] !== "'") throw new Error(`Expected ' at ${line}:${col}`);
  i++;
  let result = "";
  if (i < src.length && src[i] === "\\" && i + 1 < src.length) {
    i++;
    const next = src[i++];
    if (next === "n") result = "\n";
    else if (next === "t") result = "\t";
    else if (next === "\\") result = "\\";
    else if (next === "'") result = "'";
    else result = next;
  } else if (i < src.length) {
    result = src[i++];
  }
  if (i >= src.length || src[i] !== "'") throw new Error(`Unterminated char at ${line}:${col}`);
  i++;
  return { value: result, pos: i };
}

function skipComment(src: string, i: number): number {
  if (src.substring(i, i + 2) === "//") {
    while (i < src.length && src[i] !== "\n") i++;
  } else if (src.substring(i, i + 2) === "/*") {
    i += 2;
    while (i < src.length && !(src[i] === "*" && i + 1 < src.length && src[i + 1] === "/")) i++;
    if (i < src.length) i += 2;
  }
  return i;
}

export function tokenize(src: string): Token[] {
  const tokens: Token[] = [];
  let i = 0;
  let line = 1;
  let col = 1;

  const push = (type: TokenType, lexeme: string) => {
    tokens.push({ type, lexeme, line, col });
    col += lexeme.length;
  };

  while (i < src.length) {
    const c = src[i];

    if (c === "\n") {
      i++; line++; col = 1;
      continue;
    }

    if (/[ \t\r]/.test(c)) { col++; i++; continue; }

    if (c === "/" && (src[i + 1] === "/" || src[i + 1] === "*")) {
      i = skipComment(src, i);
      continue;
    }

    if (c === '"') {
      const r = readString(src, i, line, col);
      tokens.push({ type: TokenType.String, lexeme: r.value, line, col });
      i = r.pos;
      col += r.value.length + 2;
      continue;
    }

    if (c === "'") {
      const r = readChar(src, i, line, col);
      tokens.push({ type: TokenType.Char, lexeme: r.value, line, col });
      i = r.pos;
      col += r.value.length + 2;
      continue;
    }

    if (/\d/.test(c)) {
      const start = i;
      let isFloat = false;
      while (i < src.length && /\d/.test(src[i])) { i++; col++; }
      if (i < src.length && src[i] === ".") {
        isFloat = true;
        i++; col++;
        while (i < src.length && /\d/.test(src[i])) { i++; col++; }
      }
      tokens.push({ type: isFloat ? TokenType.Float : TokenType.Number, lexeme: src.substring(start, i), line, col: col - (i - start) });
      continue;
    }

    if (src.substring(i, i + 2) === "<=") { push(TokenType.Le, "<="); i += 2; }
    else if (src.substring(i, i + 2) === ">=") { push(TokenType.Ge, ">="); i += 2; }
    else if (src.substring(i, i + 2) === "==") { push(TokenType.Eq, "=="); i += 2; }
    else if (src.substring(i, i + 2) === "!=") { push(TokenType.Ne, "!="); i += 2; }
    else if (src.substring(i, i + 2) === "->") { push(TokenType.Le, "->"); i += 2; }
    else if (c === "+") { push(TokenType.Add, "+"); i++; }
    else if (c === "-") { push(TokenType.Sub, "-"); i++; }
    else if (c === "*") { push(TokenType.Mul, "*"); i++; }
    else if (c === "/") { push(TokenType.Div, "/"); i++; }
    else if (c === "%") { push(TokenType.Mod, "%"); i++; }
    else if (c === "<") { push(TokenType.Lt, "<"); i++; }
    else if (c === ">") { push(TokenType.Gt, ">"); i++; }
    else if (c === "=") { push(TokenType.Assign, "="); i++; }
    else if (c === "&") { push(TokenType.Le, "&"); i++; }
    else if (c === "|") { push(TokenType.Le, "|"); i++; }
    else if (c === "!") { push(TokenType.Le, "!"); i++; }
    else if (c === "(") { push(TokenType.LeftParen, "("); i++; }
    else if (c === ")") { push(TokenType.RightParen, ")"); i++; }
    else if (c === "{") { push(TokenType.LeftBrace, "{"); i++; }
    else if (c === "}") { push(TokenType.RightBrace, "}"); i++; }
    else if (c === "[") { push(TokenType.LeftBracket, "["); i++; }
    else if (c === "]") { push(TokenType.RightBracket, "]"); i++; }
    else if (c === ",") { push(TokenType.Comma, ","); i++; }
    else if (c === ";") { push(TokenType.Semicolon, ";"); i++; }
    else if (c === ".") { push(TokenType.Dot, "."); i++; }
    else if (isIdentStart(c)) {
      const start = i;
      while (i < src.length && isIdentChar(src[i])) { i++; col++; }
      const word = src.substring(start, i);
      const kw = KEYWORDS[word];
      if (kw !== undefined) {
        tokens.push({ type: kw, lexeme: word, line, col: col - word.length });
      } else {
        tokens.push({ type: TokenType.Ident, lexeme: word, line, col: col - word.length });
      }
    } else {
      tokens.push({ type: TokenType.Error, lexeme: c, line, col });
      i++; col++;
    }
  }

  tokens.push({ type: TokenType.Eof, lexeme: "", line, col });
  return tokens;
}

export enum NodeKind {
  Program,
  Block,
  VarDecl,
  Assign,
  BinaryExpr,
  UnaryExpr,
  Identifier,
  MemberExpr,
  Literal,
  ArrayLit,
  IndexExpr,
  IfStmt,
  WhileStmt,
  ForStmt,
  ReturnStmt,
  FuncDef,
  FuncCall,
  BreakStmt,
  ContinueStmt,
  ExprStmt,
  FreezeDecl,
  ThawStmt,
  CrystalDecl,
  PreserveStmt,
  SuspendStmt,
  FixationStmt,
  StillBlock,
  FrostStmt,
  EternalBlock,
  AbsoluteDecl
}

export interface Node {
  kind: NodeKind;
  line: number;
  col: number;
}

export interface ProgramNode extends Node {
  kind: NodeKind.Program;
  statements: Node[];
}

export interface BlockNode extends Node {
  kind: NodeKind.Block;
  statements: Node[];
}

export interface VarDeclNode extends Node {
  kind: NodeKind.VarDecl;
  name: string;
  type: string | null;
  initializer: Node | null;
  is_mutable: boolean;
}

export interface AssignNode extends Node {
  kind: NodeKind.Assign;
  target: Node | null;
  value: Node | null;
}

export interface BinaryExprNode extends Node {
  kind: NodeKind.BinaryExpr;
  op: string;
  left: Node | null;
  right: Node | null;
}

export interface UnaryExprNode extends Node {
  kind: NodeKind.UnaryExpr;
  op: string;
  operand: Node | null;
}

export interface IdentifierNode extends Node {
  kind: NodeKind.Identifier;
  name: string;
}

export interface MemberExprNode extends Node {
  kind: NodeKind.MemberExpr;
  object: Node | null;
  field: string;
}

export interface LiteralNode extends Node {
  kind: NodeKind.Literal;
  literal_type: string;
  value: string;
}

export interface ArrayLitNode extends Node {
  kind: NodeKind.ArrayLit;
  elements: Node[];
}

export interface IndexExprNode extends Node {
  kind: NodeKind.IndexExpr;
  object: Node | null;
  index: Node | null;
}

export interface IfStmtNode extends Node {
  kind: NodeKind.IfStmt;
  condition: Node | null;
  then_block: BlockNode | null;
  else_block: BlockNode | null;
  elifs: { condition: Node | null; block: BlockNode | null }[];
}

export interface WhileStmtNode extends Node {
  kind: NodeKind.WhileStmt;
  condition: Node | null;
  body: BlockNode | null;
}

export interface ForStmtNode extends Node {
  kind: NodeKind.ForStmt;
  iterator: string;
  iterable: Node | null;
  body: BlockNode | null;
}

export interface ReturnStmtNode extends Node {
  kind: NodeKind.ReturnStmt;
  value: Node | null;
}

export interface FuncDefNode extends Node {
  kind: NodeKind.FuncDef;
  name: string;
  params: { name: string; type: string | null }[];
  return_type: string | null;
  body: BlockNode | null;
}

export interface FuncCallNode extends Node {
  kind: NodeKind.FuncCall;
  callee: string;
  receiver: Node | null;
  args: Node[];
}

export interface BreakStmtNode extends Node {
  kind: NodeKind.BreakStmt;
}

export interface ContinueStmtNode extends Node {
  kind: NodeKind.ContinueStmt;
}

export interface ExprStmtNode extends Node {
  kind: NodeKind.ExprStmt;
  expression: Node | null;
}

export interface FreezeDeclNode extends Node {
  kind: NodeKind.FreezeDecl;
  name: string;
  initializer: Node | null;
}

export interface ThawStmtNode extends Node {
  kind: NodeKind.ThawStmt;
  name: string;
}

export interface CrystalDeclNode extends Node {
  kind: NodeKind.CrystalDecl;
  name: string;
  body: BlockNode | null;
}

export interface PreserveStmtNode extends Node {
  kind: NodeKind.PreserveStmt;
  name: string;
}

export interface SuspendStmtNode extends Node {
  kind: NodeKind.SuspendStmt;
  name: string;
}

export interface FixationStmtNode extends Node {
  kind: NodeKind.FixationStmt;
  name: string;
}

export interface StillBlockNode extends Node {
  kind: NodeKind.StillBlock;
  body: BlockNode | null;
}

export interface FrostStmtNode extends Node {
  kind: NodeKind.FrostStmt;
  name: string;
  initializer: Node | null;
}

export interface EternalBlockNode extends Node {
  kind: NodeKind.EternalBlock;
  body: BlockNode | null;
}

export interface AbsoluteDeclNode extends Node {
  kind: NodeKind.AbsoluteDecl;
  name: string;
  initializer: Node | null;
}

class Parser {
  private pos = 0;
  private errors: string[] = [];
  constructor(private tokens: Token[]) {}

  peek(): Token { return this.tokens[this.pos] ?? this.tokens[this.tokens.length - 1]; }
  advance(): Token { return this.tokens[this.pos++]; }
  check(type: TokenType): boolean { return this.peek().type === type; }
  match(type: TokenType): boolean { if (this.check(type)) { this.pos++; return true; } return false; }
  expect(type: TokenType, msg: string): Token {
    if (this.check(type)) return this.advance();
    const t = this.peek();
    this.errors.push(`${msg} at ${t.line}:${t.col}`);
    return t;
  }

  error(msg: string) {
    const t = this.peek();
    this.errors.push(`${msg} at ${t.line}:${t.col}`);
  }

  parseProgram(): ProgramNode {
    const node: ProgramNode = { kind: NodeKind.Program, line: 1, col: 1, statements: [] };
    while (!this.check(TokenType.Eof)) {
      if (this.match(TokenType.Semicolon)) continue;
      node.statements.push(this.statement());
      this.match(TokenType.Semicolon);
    }
    return node;
  }

  parseBlock(): BlockNode {
    const node: BlockNode = { kind: NodeKind.Block, line: this.peek().line, col: this.peek().col, statements: [] };
    while (!this.check(TokenType.RightBrace) && !this.check(TokenType.Else) && !this.check(TokenType.Eof)) {
      if (this.match(TokenType.Semicolon)) continue;
      node.statements.push(this.statement());
      this.match(TokenType.Semicolon);
    }
    return node;
  }

  statement(): Node {
    if (this.match(TokenType.Let) || this.match(TokenType.Freeze) || this.match(TokenType.Absolute) || this.match(TokenType.Frost)) {
      const kw = this.tokens[this.pos - 1];
      if (!this.check(TokenType.Ident)) { this.error("Expected name"); return { kind: NodeKind.BreakStmt, line: this.peek().line, col: this.peek().col }; }
      const name = this.advance();
      let type: string | null = null;
      if (this.match(TokenType.Colon)) type = this.expect(TokenType.Ident, "Expected type").lexeme;
      if (!this.match(TokenType.Assign)) this.error("Expected '=' in declaration");
      const value = this.expression();
      if (kw.type === TokenType.Freeze) return { kind: NodeKind.FreezeDecl, line: name.line, col: name.col, name: name.lexeme, initializer: value } as FreezeDeclNode;
      if (kw.type === TokenType.Absolute) return { kind: NodeKind.AbsoluteDecl, line: name.line, col: name.col, name: name.lexeme, initializer: value } as AbsoluteDeclNode;
      if (kw.type === TokenType.Frost) return { kind: NodeKind.FrostStmt, line: name.line, col: name.col, name: name.lexeme, initializer: value } as FrostStmtNode;
      return { kind: NodeKind.VarDecl, line: name.line, col: name.col, name: name.lexeme, type, initializer: value, is_mutable: kw.type !== TokenType.Let } as VarDeclNode;
    }

    if (this.match(TokenType.Const)) {
      if (!this.check(TokenType.Ident)) { this.error("Expected name"); return { kind: NodeKind.BreakStmt, line: this.peek().line, col: this.peek().col }; }
      const name = this.advance();
      let type: string | null = null;
      if (this.match(TokenType.Colon)) type = this.expect(TokenType.Ident, "Expected type").lexeme;
      if (!this.match(TokenType.Assign)) this.error("Expected '=' in const declaration");
      const value = this.expression();
      return { kind: NodeKind.VarDecl, line: name.line, col: name.col, name: name.lexeme, type, initializer: value, is_mutable: false } as VarDeclNode;
    }

    if (this.match(TokenType.Var)) {
      if (!this.check(TokenType.Ident)) { this.error("Expected name"); return { kind: NodeKind.BreakStmt, line: this.peek().line, col: this.peek().col }; }
      const name = this.advance();
      let type: string | null = null;
      if (this.match(TokenType.Colon)) type = this.expect(TokenType.Ident, "Expected type").lexeme;
      const value = this.match(TokenType.Assign) ? this.expression() : null;
      return { kind: NodeKind.VarDecl, line: name.line, col: name.col, name: name.lexeme, type, initializer: value, is_mutable: true } as VarDeclNode;
    }

    if (this.match(TokenType.Func)) {
      if (!this.check(TokenType.Ident)) { this.error("Expected function name"); return { kind: NodeKind.BreakStmt, line: this.peek().line, col: this.peek().col }; }
      const name = this.advance();
      const decl: FuncDefNode = { kind: NodeKind.FuncDef, line: name.line, col: name.col, name: name.lexeme, params: [], return_type: null, body: null };
      if (this.match(TokenType.LeftParen)) {
        while (!this.check(TokenType.RightParen) && !this.check(TokenType.Eof)) {
          if (!this.check(TokenType.Ident)) { this.error("Expected parameter name"); break; }
          const pname = this.advance();
          let ptype: string | null = null;
          if (this.match(TokenType.Colon)) ptype = this.expect(TokenType.Ident, "Expected type").lexeme;
          decl.params.push({ name: pname.lexeme, type: ptype });
          if (!this.match(TokenType.Comma)) break;
        }
        this.expect(TokenType.RightParen, "Expected ')' after parameters");
      }
      if (this.match(TokenType.Arrow)) decl.return_type = this.expect(TokenType.Ident, "Expected return type").lexeme;
      decl.body = this.parseBlock();
      this.expect(TokenType.RightBrace, "Expected '}' to close func");
      return decl;
    }

    if (this.match(TokenType.Class) || this.match(TokenType.Struct)) {
      const kw = this.tokens[this.pos - 1];
      if (!this.check(TokenType.Ident)) { this.error("Expected type name"); return { kind: NodeKind.BreakStmt, line: this.peek().line, col: this.peek().col }; }
      const name = this.advance();
      const body = this.parseBlock();
      this.expect(TokenType.RightBrace, "Expected '}' to close class/struct");
      return { kind: NodeKind.FuncDef, line: name.line, col: name.col, name: name.lexeme, params: [], return_type: kw.lexeme, body } as any;
    }

    if (this.match(TokenType.Crystal)) {
      if (!this.check(TokenType.Ident)) { this.error("Expected crystal name"); return { kind: NodeKind.BreakStmt, line: this.peek().line, col: this.peek().col }; }
      const name = this.advance();
      const body = this.parseBlock();
      this.expect(TokenType.RightBrace, "Expected '}' to close crystal");
      return { kind: NodeKind.CrystalDecl, line: name.line, col: name.col, name: name.lexeme, body } as CrystalDeclNode;
    }

    if (this.match(TokenType.Still)) {
      const node: StillBlockNode = { kind: NodeKind.StillBlock, line: this.peek().line, col: this.peek().col, body: null };
      node.body = this.parseBlock();
      this.expect(TokenType.RightBrace, "Expected '}' to close still");
      return node;
    }

    if (this.match(TokenType.Eternal)) {
      const node: EternalBlockNode = { kind: NodeKind.EternalBlock, line: this.peek().line, col: this.peek().col, body: null };
      node.body = this.parseBlock();
      this.expect(TokenType.RightBrace, "Expected '}' to close eternal");
      return node;
    }

    if (this.match(TokenType.Preserve)) {
      const node: PreserveStmtNode = { kind: NodeKind.PreserveStmt, line: this.peek().line, col: this.peek().col, name: this.peek().lexeme };
      this.match(TokenType.Ident);
      return node;
    }

    if (this.match(TokenType.Suspend)) {
      const node: SuspendStmtNode = { kind: NodeKind.SuspendStmt, line: this.peek().line, col: this.peek().col, name: this.peek().lexeme };
      this.match(TokenType.Ident);
      return node;
    }

    if (this.match(TokenType.Fixation)) {
      const node: FixationStmtNode = { kind: NodeKind.FixationStmt, line: this.peek().line, col: this.peek().col, name: this.peek().lexeme };
      this.match(TokenType.Ident);
      return node;
    }

    if (this.match(TokenType.Thaw)) {
      const node: ThawStmtNode = { kind: NodeKind.ThawStmt, line: this.peek().line, col: this.peek().col, name: this.peek().lexeme };
      this.match(TokenType.Ident);
      return node;
    }

    if (this.match(TokenType.If)) return this.parseIf();
    if (this.match(TokenType.While)) return this.parseWhile();
    if (this.match(TokenType.For)) return this.parseFor();

    if (this.match(TokenType.Return)) {
      const stmt: ReturnStmtNode = { kind: NodeKind.ReturnStmt, line: this.peek().line, col: this.peek().col, value: this.expression() };
      return stmt;
    }
    if (this.match(TokenType.Break)) return { kind: NodeKind.BreakStmt, line: this.peek().line, col: this.peek().col };
    if (this.match(TokenType.Continue)) return { kind: NodeKind.ContinueStmt, line: this.peek().line, col: this.peek().col };

    const expr = this.expression();
    return { kind: NodeKind.ExprStmt, line: expr.line, col: expr.col, expression: expr } as ExprStmtNode;
  }

  parseIf(): IfStmtNode {
    const cond = this.expression();
    if (!this.match(TokenType.LeftBrace)) this.expect(TokenType.LeftBrace, "Expected '{' after if");
    const thenBlock = this.parseBlock();
    if (!this.match(TokenType.RightBrace)) this.expect(TokenType.RightBrace, "Expected '}' to close if");
    const stmt: IfStmtNode = { kind: NodeKind.IfStmt, line: cond.line, col: cond.col, condition: cond, then_block: thenBlock, else_block: null, elifs: [] };
    while (this.match(TokenType.Elif)) {
      const econd = this.expression();
      if (!this.match(TokenType.LeftBrace)) this.expect(TokenType.LeftBrace, "Expected '{' after elif");
      const eblock = this.parseBlock();
      if (!this.match(TokenType.RightBrace)) this.expect(TokenType.RightBrace, "Expected '}' to close elif");
      stmt.elifs.push({ condition: econd, block: eblock });
    }
    if (this.match(TokenType.Else)) {
      if (!this.match(TokenType.LeftBrace)) this.expect(TokenType.LeftBrace, "Expected '{' after else");
      stmt.else_block = this.parseBlock();
      if (!this.match(TokenType.RightBrace)) this.expect(TokenType.RightBrace, "Expected '}' to close else");
    }
    return stmt;
  }

  parseWhile(): WhileStmtNode {
    const cond = this.expression();
    if (!this.match(TokenType.LeftBrace)) this.expect(TokenType.LeftBrace, "Expected '{' after while");
    const body = this.parseBlock();
    if (!this.match(TokenType.RightBrace)) this.expect(TokenType.RightBrace, "Expected '}' to close while");
    return { kind: NodeKind.WhileStmt, line: cond.line, col: cond.col, condition: cond, body };
  }

  parseFor(): ForStmtNode {
    if (!this.check(TokenType.Ident)) { this.error("Expected iterator variable"); return { kind: NodeKind.BreakStmt, line: this.peek().line, col: this.peek().col } as any; }
    const iter = this.advance();
    if (!this.match(TokenType.In)) this.error("Expected 'in' in for loop");
    const bound = this.expression();
    if (!this.match(TokenType.LeftBrace)) this.expect(TokenType.LeftBrace, "Expected '{' after for bound");
    const body = this.parseBlock();
    if (!this.match(TokenType.RightBrace)) this.expect(TokenType.RightBrace, "Expected '}' to close for");
    return { kind: NodeKind.ForStmt, line: iter.line, col: iter.col, iterator: iter.lexeme, iterable: bound, body };
  }

  expression(): Node { return this.assignment(); }

  assignment(): Node {
    const left = this.equality();
    if (this.match(TokenType.Assign)) {
      const value = this.assignment();
      return { kind: NodeKind.Assign, line: left.line, col: left.col, target: left, value } as AssignNode;
    }
    return left;
  }

  equality(): Node {
    let left = this.comparison();
    while (this.match(TokenType.Eq) || this.match(TokenType.Ne)) {
      const op = this.tokens[this.pos - 1];
      const right = this.comparison();
      left = { kind: NodeKind.BinaryExpr, line: op.line, col: op.col, op: op.lexeme, left, right } as BinaryExprNode;
    }
    return left;
  }

  comparison(): Node {
    let left = this.term();
    while ([TokenType.Lt, TokenType.Gt, TokenType.Le, TokenType.Ge].some(t => this.check(t))) {
      const op = this.advance();
      const right = this.term();
      left = { kind: NodeKind.BinaryExpr, line: op.line, col: op.col, op: op.lexeme, left, right } as BinaryExprNode;
    }
    return left;
  }

  term(): Node {
    let left = this.factor();
    while (this.match(TokenType.Add) || this.match(TokenType.Sub)) {
      const op = this.tokens[this.pos - 1];
      const right = this.factor();
      left = { kind: NodeKind.BinaryExpr, line: op.line, col: op.col, op: op.lexeme, left, right } as BinaryExprNode;
    }
    return left;
  }

  factor(): Node {
    let left = this.unary();
    while (this.match(TokenType.Mul) || this.match(TokenType.Div) || this.match(TokenType.Mod)) {
      const op = this.tokens[this.pos - 1];
      const right = this.unary();
      left = { kind: NodeKind.BinaryExpr, line: op.line, col: op.col, op: op.lexeme, left, right } as BinaryExprNode;
    }
    return left;
  }

  unary(): Node {
    if ([TokenType.Sub, TokenType.Not].some(t => this.check(t))) {
      const op = this.advance();
      const operand = this.unary();
      return { kind: NodeKind.UnaryExpr, line: op.line, col: op.col, op: op.lexeme, operand } as UnaryExprNode;
    }
    return this.postfix();
  }

  postfix(): Node {
    let expr = this.primary();
    while (true) {
      if (this.match(TokenType.Dot)) {
        const dot = this.tokens[this.pos - 1];
        if (!this.check(TokenType.Ident)) { this.error("Expected property name after '.'"); break; }
        const prop = this.advance();
        expr = { kind: NodeKind.MemberExpr, line: expr.line, col: expr.col, object: expr, field: prop.lexeme } as MemberExprNode;
      } else if (this.match(TokenType.LeftParen)) {
        const paren = this.tokens[this.pos - 1];
        const args: Node[] = [];
        if (!this.check(TokenType.RightParen)) {
          args.push(this.expression());
          while (this.match(TokenType.Comma)) {
            if (this.check(TokenType.RightParen)) break;
            args.push(this.expression());
          }
        }
        this.expect(TokenType.RightParen, "Expected ')' after call args");
        const callee = expr.kind === NodeKind.Identifier ? (expr as IdentifierNode).name : "";
        const receiver = expr.kind === NodeKind.MemberExpr ? expr : null;
        expr = { kind: NodeKind.FuncCall, line: paren.line, col: paren.col, callee, receiver, args } as FuncCallNode;
      } else if (this.match(TokenType.LeftBracket)) {
        const open = this.tokens[this.pos - 1];
        const index = this.expression();
        this.expect(TokenType.RightBracket, "Expected ']' after index");
        expr = { kind: NodeKind.IndexExpr, line: open.line, col: open.col, object: expr, index, field: "" } as any;
      } else {
        break;
      }
    }
    return expr;
  }

  primary(): Node {
    if (this.match(TokenType.Number)) {
      const t = this.tokens[this.pos - 1];
      return { kind: NodeKind.Literal, line: t.line, col: t.col, literal_type: "int", value: t.lexeme } as LiteralNode;
    }
    if (this.match(TokenType.Float)) {
      const t = this.tokens[this.pos - 1];
      return { kind: NodeKind.Literal, line: t.line, col: t.col, literal_type: "float", value: t.lexeme } as LiteralNode;
    }
    if (this.match(TokenType.String)) {
      const t = this.tokens[this.pos - 1];
      return { kind: NodeKind.Literal, line: t.line, col: t.col, literal_type: "string", value: t.lexeme } as LiteralNode;
    }
    if (this.match(TokenType.Char)) {
      const t = this.tokens[this.pos - 1];
      return { kind: NodeKind.Literal, line: t.line, col: t.col, literal_type: "char", value: t.lexeme } as LiteralNode;
    }
    if (this.match(TokenType.Bool)) {
      const t = this.tokens[this.pos - 1];
      return { kind: NodeKind.Literal, line: t.line, col: t.col, literal_type: "bool", value: t.lexeme } as LiteralNode;
    }
    if (this.match(TokenType.Ident)) {
      const name = this.tokens[this.pos - 1];
      return { kind: NodeKind.Identifier, line: name.line, col: name.col, name: name.lexeme } as IdentifierNode;
    }
    if (this.match(TokenType.LeftParen)) {
      const expr = this.expression();
      this.expect(TokenType.RightParen, "Expected ')' after expression");
      return expr;
    }
    if (this.match(TokenType.LeftBracket)) {
      const arr: ArrayLitNode = { kind: NodeKind.ArrayLit, line: this.peek().line, col: this.peek().col, elements: [] };
      while (!this.check(TokenType.RightBracket) && !this.check(TokenType.Eof)) {
        arr.elements.push(this.expression());
        this.match(TokenType.Comma);
      }
      this.expect(TokenType.RightBracket, "Expected ']' after array elements");
      return arr;
    }
    const t = this.peek();
    this.errors.push(`Unexpected token: ${t.lexeme} at ${t.line}:${t.col}`);
    return { kind: NodeKind.Identifier, line: t.line, col: t.col, name: "" } as IdentifierNode;
  }
}

export { Parser };

export function parseSource(src: string): ProgramNode {
  const tokens = tokenize(src);
  const parser = new Parser(tokens);
  return parser.parseProgram();
}

