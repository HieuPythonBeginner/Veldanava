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
  Genesis,
  Incorporate,
  Sanction,
  Primordial_Regalia,
  Pre_Descent,
  Beginning_Eden,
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
  Assign,
  Eq,
  Ne,
  Lt,
  Gt,
  Le,
  Ge,
  AndKw,
  OrKw,
  NotKw,
  Arrow,
  LeftParen,
  RightParen,
  LeftBrace,
  RightBrace,
  LeftBracket,
  RightBracket,
  Comma,
  Semicolon,
  Colon,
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
  genesis: TokenType.Genesis,
  Incorporate: TokenType.Incorporate,
  Sanction: TokenType.Sanction,
  Primordial_Regalia: TokenType.Primordial_Regalia,
  Pre_Descent: TokenType.Pre_Descent,
  Beginning_Eden: TokenType.Beginning_Eden,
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

const OP_CHARS: Record<string, TokenType> = {
  "+": TokenType.Add,
  "-": TokenType.Sub,
  "*": TokenType.Mul,
  "/": TokenType.Div,
  "%": TokenType.Mod,
  "=": TokenType.Assign,
  "==": TokenType.Eq,
  "!=": TokenType.Ne,
  "<": TokenType.Lt,
  ">": TokenType.Gt,
  "<=": TokenType.Le,
  ">=": TokenType.Ge,
  "->": TokenType.Arrow
};

function isIdentStart(c: string): boolean {
  return /[A-Za-z_]/.test(c);
}

function isIdentChar(c: string): boolean {
  return /[A-Za-z0-9_]/.test(c);
}

function readString(src: string, i: number, line: number, col: number): { value: string; pos: number } {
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

function skipLineComment(src: string, i: number): number {
  while (i < src.length && src[i] !== "\n") i++;
  return i;
}

export function tokenize(src: string): Token[] {
  const tokens: Token[] = [];
  let i = 0;
  let line = 1;
  let col = 1;

  const indentStack: number[] = [0];
  let pendingIndent = false;

  const push = (type: TokenType, lexeme: string) => {
    tokens.push({ type, lexeme, line, col });
    col += lexeme.length;
  };

  while (i < src.length) {
    const c = src[i];

    if (c === "\n") {
      i++;
      line++;
      col = 1;
      pendingIndent = true;
      tokens.push({ type: TokenType.Newline, lexeme: "\n", line, col });
      continue;
    }

    if (/[ \t\r]/.test(c)) {
      if (pendingIndent && (c === " " || c === "\t")) {
        let spaces = 0;
        const start = i;
        while (i < src.length && (src[i] === " " || src[i] === "\t")) {
          spaces++;
          i++;
        }
        const top = indentStack[indentStack.length - 1];
        if (spaces > top) {
          indentStack.push(spaces);
          tokens.push({ type: TokenType.Indent, lexeme: src.substring(start, i), line, col });
          col += spaces;
        } else if (spaces < top) {
          while (indentStack.length > 1 && indentStack[indentStack.length - 1] > spaces) {
            indentStack.pop();
            tokens.push({ type: TokenType.Dedent, lexeme: "", line, col });
          }
          if (indentStack[indentStack.length - 1] !== spaces) {
            tokens.push({ type: TokenType.Error, lexeme: src.substring(start, i), line, col });
          }
          col += spaces;
        }
      } else {
        col++;
        i++;
      }
      pendingIndent = false;
      continue;
    }

    if (src.substring(i, i + 2) === "//") {
      i = skipLineComment(src, i);
      pendingIndent = false;
      continue;
    }

    if (c === '"') {
      const r = readString(src, i, line, col);
      tokens.push({ type: TokenType.String, lexeme: r.value, line, col });
      i = r.pos;
      col += r.value.length + 2;
      pendingIndent = false;
      continue;
    }

    if (c === "'") {
      const r = readChar(src, i, line, col);
      tokens.push({ type: TokenType.Char, lexeme: r.value, line, col });
      i = r.pos;
      col += r.value.length + 2;
      pendingIndent = false;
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
      pendingIndent = false;
      continue;
    }

    const twoChar = src.substring(i, i + 2);
    const threeChar = src.substring(i, i + 3);
    if (twoChar === "->" || twoChar === "==" || twoChar === "!=" || twoChar === "<=" || twoChar === ">=") {
      tokens.push({ type: OP_CHARS[twoChar]!, lexeme: twoChar, line, col });
      i += 2; col += 2;
      pendingIndent = false;
      continue;
    }

    if (OP_CHARS[c]) {
      tokens.push({ type: OP_CHARS[c]!, lexeme: c, line, col });
      i++; col++;
      pendingIndent = false;
      continue;
    }

    if (c === "(") { push(TokenType.LeftParen, "("); i++; pendingIndent = false; continue; }
    if (c === ")") { push(TokenType.RightParen, ")"); i++; pendingIndent = false; continue; }
    if (c === "{") { push(TokenType.LeftBrace, "{"); i++; pendingIndent = false; continue; }
    if (c === "}") { push(TokenType.RightBrace, "}"); i++; pendingIndent = false; continue; }
    if (c === "[") { push(TokenType.LeftBracket, "["); i++; pendingIndent = false; continue; }
    if (c === "]") { push(TokenType.RightBracket, "]"); i++; pendingIndent = false; continue; }
    if (c === ",") { push(TokenType.Comma, ","); i++; pendingIndent = false; continue; }
    if (c === ";") { push(TokenType.Semicolon, ";"); i++; pendingIndent = false; continue; }
    if (c === ":") { push(TokenType.Colon, ":"); i++; pendingIndent = false; continue; }
    if (c === ".") { push(TokenType.Dot, "."); i++; pendingIndent = false; continue; }

    if (isIdentStart(c)) {
      const start = i;
      while (i < src.length && isIdentChar(src[i])) { i++; col++; }
      const word = src.substring(start, i);
      const kw = KEYWORDS[word];
      if (kw !== undefined) {
        tokens.push({ type: kw, lexeme: word, line, col: col - word.length });
      } else {
        tokens.push({ type: TokenType.Ident, lexeme: word, line, col: col - word.length });
      }
      pendingIndent = false;
      continue;
    }

    tokens.push({ type: TokenType.Error, lexeme: c, line, col });
    i++; col++;
    pendingIndent = false;
  }

  while (indentStack.length > 1) {
    indentStack.pop();
    tokens.push({ type: TokenType.Dedent, lexeme: "", line, col });
  }

  tokens.push({ type: TokenType.Eof, lexeme: "", line, col });
  return tokens;
}

export enum NodeKind {
  Program,
  Block,
  VarDecl,
  ConstDecl,
  Assign,
  BinaryExpr,
  UnaryExpr,
  Identifier,
  MemberExpr,
  AddressOfExpr,
  DerefExpr,
  Literal,
  FormatString,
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
  GenesisDecl,
  IncorporateStmt,
  SanctionBlock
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

export interface ConstDeclNode extends Node {
  kind: NodeKind.ConstDecl;
  name: string;
  type: string | null;
  initializer: Node | null;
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

export interface AddressOfExprNode extends Node {
  kind: NodeKind.AddressOfExpr;
  operand: Node | null;
}

export interface DerefExprNode extends Node {
  kind: NodeKind.DerefExpr;
  operand: Node | null;
}

export interface LiteralNode extends Node {
  kind: NodeKind.Literal;
  literal_type: string;
  value: string;
}

export interface FormatStringNode extends Node {
  kind: NodeKind.FormatString;
  parts: { literal: string; expr: Node | null }[];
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
  bound: Node | null;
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

export interface GenesisDeclNode extends Node {
  kind: NodeKind.GenesisDecl;
  inner_kind: string;
  name: string;
  params: { name: string; type: string | null }[];
  return_type: string | null;
  body: BlockNode | null;
}

export interface IncorporateNode extends Node {
  kind: NodeKind.IncorporateStmt;
  modules: string[];
}

export interface SanctionBlockNode extends Node {
  kind: NodeKind.SanctionBlock;
  operators: string[];
  funcs: string[];
  oop: string[];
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
    const node: ProgramNode = {
      kind: NodeKind.Program,
      line: 1,
      col: 1,
      statements: []
    };
    while (!this.check(TokenType.Eof)) {
      if (this.match(TokenType.Newline) || this.match(TokenType.Indent) || this.match(TokenType.Dedent)) continue;
      if (this.match(TokenType.Semicolon)) continue;
      node.statements.push(this.statement());
      if (this.match(TokenType.Newline) || this.match(TokenType.Semicolon)) continue;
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
    while (!this.check(TokenType.RightBrace) && !this.check(TokenType.Else) && !this.check(TokenType.Eof)) {
      if (this.match(TokenType.Newline) || this.match(TokenType.Indent) || this.match(TokenType.Dedent)) continue;
      if (this.match(TokenType.Semicolon)) continue;
      node.statements.push(this.statement());
      if (this.match(TokenType.Newline) || this.match(TokenType.Semicolon)) continue;
    }
    return node;
  }

  statement(): Node {
    if (this.match(TokenType.Pre_Descent)) {
      this.match(TokenType.Ident);
      return { kind: NodeKind.ExprStmt, line: 1, col: 1, expression: null } as ExprStmtNode;
    }
    if (this.match(TokenType.Beginning_Eden)) {
      return { kind: NodeKind.ExprStmt, line: 1, col: 1, expression: null } as ExprStmtNode;
    }

    if (this.match(TokenType.Genesis)) {
      return this.genesisStatement();
    }

    if (this.match(TokenType.Incorporate)) {
      return this.parseIncorporate();
    }

    if (this.match(TokenType.Sanction)) {
      return this.parseSanction();
    }

    if (this.match(TokenType.Let)) {
      return this.parseVarDecl(false);
    }
    if (this.match(TokenType.Const)) {
      return this.parseConstDecl();
    }
    if (this.match(TokenType.Var)) {
      return this.parseVarDecl(true);
    }

    if (this.match(TokenType.Func)) {
      if (!this.check(TokenType.Ident)) { this.error("Expected function name after 'func'"); return { kind: NodeKind.BreakStmt, line: this.peek().line, col: this.peek().col }; }
      const name = this.advance();
      const decl: FuncDefNode = {
        kind: NodeKind.FuncDef,
        line: name.line,
        col: name.col,
        name: name.lexeme,
        params: [],
        return_type: null,
        body: null
      };
      if (this.match(TokenType.LeftParen)) {
        while (!this.check(TokenType.RightParen) && !this.check(TokenType.Eof)) {
          if (!this.check(TokenType.Ident)) { this.error("Expected parameter name"); break; }
          const pname = this.advance();
          let ptype: string | null = null;
          if (this.match(TokenType.Colon)) {
            ptype = this.expect(TokenType.Ident, "Expected type").lexeme;
          }
          decl.params.push({ name: pname.lexeme, type: ptype });
          if (!this.match(TokenType.Comma)) break;
        }
        this.expect(TokenType.RightParen, "Expected ')' after parameters");
      }
      if (this.match(TokenType.Arrow)) {
        decl.return_type = this.expect(TokenType.Ident, "Expected return type").lexeme;
      }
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
      return { kind: NodeKind.FuncDef, line: name.line, col: name.col, name: name.lexeme, params: [], return_type: kw.lexeme, body } as FuncDefNode;
    }

    if (this.match(TokenType.If)) {
      return this.parseIf();
    }
    if (this.match(TokenType.While)) {
      return this.parseWhile();
    }
    if (this.match(TokenType.For)) {
      return this.parseFor();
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
    if (this.match(TokenType.Break)) {
      return { kind: NodeKind.BreakStmt, line: this.peek().line, col: this.peek().col };
    }
    if (this.match(TokenType.Continue)) {
      return { kind: NodeKind.ContinueStmt, line: this.peek().line, col: this.peek().col };
    }

    const expr = this.expression();
    return { kind: NodeKind.ExprStmt, line: expr.line, col: expr.col, expression: expr } as ExprStmtNode;
  }

  genesisStatement(): Node {
    if (this.match(TokenType.Func)) {
      if (!this.check(TokenType.Ident)) { this.error("Expected function name"); return { kind: NodeKind.BreakStmt, line: this.peek().line, col: this.peek().col }; }
      const name = this.advance();
      const decl: GenesisDeclNode = {
        kind: NodeKind.GenesisDecl,
        line: name.line,
        col: name.col,
        inner_kind: "invoke",
        name: name.lexeme,
        params: [],
        return_type: null,
        body: null
      };
      if (this.match(TokenType.LeftParen)) {
        while (!this.check(TokenType.RightParen) && !this.check(TokenType.Eof)) {
          if (!this.check(TokenType.Ident)) { this.error("Expected parameter name"); break; }
          const pname = this.advance();
          let ptype: string | null = null;
          if (this.match(TokenType.Colon)) {
            ptype = this.expect(TokenType.Ident, "Expected type").lexeme;
          }
          decl.params.push({ name: pname.lexeme, type: ptype });
          if (!this.match(TokenType.Comma)) break;
        }
        this.expect(TokenType.RightParen, "Expected ')' after parameters");
      }
      if (this.match(TokenType.Arrow)) {
        decl.return_type = this.expect(TokenType.Ident, "Expected return type").lexeme;
      }
      decl.body = this.parseBlock();
      this.expect(TokenType.RightBrace, "Expected '}' to close genesis invoke");
      return decl;
    }

    if (this.match(TokenType.Class) || this.match(TokenType.Struct)) {
      const kw = this.tokens[this.pos - 1];
      if (!this.check(TokenType.Ident)) { this.error("Expected type name"); return { kind: NodeKind.BreakStmt, line: this.peek().line, col: this.peek().col }; }
      const name = this.advance();
      const body = this.parseBlock();
      this.expect(TokenType.RightBrace, "Expected '}' to close genesis genus/composaggregate");
      return { kind: NodeKind.GenesisDecl, line: name.line, col: name.col, inner_kind: kw.lexeme, name: name.lexeme, params: [], return_type: null, body } as GenesisDeclNode;
    }

    if (this.match(TokenType.Let)) {
      return this.parseVarDecl(false);
    }

    const expr = this.expression();
    return { kind: NodeKind.ExprStmt, line: expr.line, col: expr.col, expression: expr } as ExprStmtNode;
  }

  parseVarDecl(mutable: boolean): Node {
    if (!this.check(TokenType.Ident)) { this.error("Expected variable name"); return { kind: NodeKind.BreakStmt, line: this.peek().line, col: this.peek().col }; }
    const name = this.advance();
    let type: string | null = null;
    if (this.match(TokenType.Colon)) {
      type = this.expect(TokenType.Ident, "Expected type").lexeme;
    }
    if (!this.match(TokenType.Assign)) {
      this.error("Expected '=' in variable declaration");
    }
    const value = this.expression();
    return { kind: NodeKind.VarDecl, line: name.line, col: name.col, name: name.lexeme, type, initializer: value, is_mutable: mutable } as VarDeclNode;
  }

  parseConstDecl(): Node {
    if (!this.check(TokenType.Ident)) { this.error("Expected constant name"); return { kind: NodeKind.BreakStmt, line: this.peek().line, col: this.peek().col }; }
    const name = this.advance();
    let type: string | null = null;
    if (this.match(TokenType.Colon)) {
      type = this.expect(TokenType.Ident, "Expected type").lexeme;
    }
    if (!this.match(TokenType.Assign)) {
      this.error("Expected '=' in const declaration");
    }
    const value = this.expression();
    return { kind: NodeKind.ConstDecl, line: name.line, col: name.col, name: name.lexeme, type, initializer: value } as ConstDeclNode;
  }

  parseIncorporate(): IncorporateNode {
    const node: IncorporateNode = {
      kind: NodeKind.IncorporateStmt,
      line: this.peek().line,
      col: this.peek().col,
      modules: []
    };
    while (!this.check(TokenType.Eof) && !this.check(TokenType.Newline) && !this.check(TokenType.Semicolon)) {
      if (this.check(TokenType.String)) {
        const s = this.advance();
        node.modules.push(s.lexeme);
      } else if (this.check(TokenType.Ident)) {
        const s = this.advance();
        node.modules.push(s.lexeme);
      } else {
        this.advance();
      }
      this.match(TokenType.Comma);
    }
    return node;
  }

  parseSanction(): SanctionBlockNode {
    const node: SanctionBlockNode = {
      kind: NodeKind.SanctionBlock,
      line: this.peek().line,
      col: this.peek().col,
      operators: [],
      funcs: [],
      oop: []
    };
    while (!this.check(TokenType.Eof) && !this.check(TokenType.Newline) && !this.check(TokenType.Semicolon)) {
      if (this.check(TokenType.Ident)) {
        const word = this.advance().lexeme;
        if (this.match(TokenType.LeftParen)) {
          this.expect(TokenType.RightParen, "Expected ')'");
          node.funcs.push(word);
          node.oop.push(word);
        } else {
          node.operators.push(word);
        }
      } else {
        this.advance();
      }
      this.match(TokenType.Comma);
    }
    return node;
  }

  parseIf(): IfStmtNode {
    const cond = this.expression();
    if (!this.match(TokenType.LeftBrace)) {
      this.expect(TokenType.LeftBrace, "Expected '{' after if condition");
    }
    const thenBlock = this.parseBlock();
    if (!this.match(TokenType.RightBrace)) {
      this.expect(TokenType.RightBrace, "Expected '}' to close if block");
    }
    const stmt: IfStmtNode = {
      kind: NodeKind.IfStmt,
      line: cond.line,
      col: cond.col,
      condition: cond,
      then_block: thenBlock,
      else_block: null,
      elifs: []
    };
    while (this.match(TokenType.Elif)) {
      const econd = this.expression();
      if (!this.match(TokenType.LeftBrace)) {
        this.expect(TokenType.LeftBrace, "Expected '{' after elif condition");
      }
      const eblock = this.parseBlock();
      if (!this.match(TokenType.RightBrace)) {
        this.expect(TokenType.RightBrace, "Expected '}' to close elif block");
      }
      stmt.elifs.push({ condition: econd, block: eblock });
    }
    if (this.match(TokenType.Else)) {
      if (!this.match(TokenType.LeftBrace)) {
        this.expect(TokenType.LeftBrace, "Expected '{' after else");
      }
      stmt.else_block = this.parseBlock();
      if (!this.match(TokenType.RightBrace)) {
        this.expect(TokenType.RightBrace, "Expected '}' to close else block");
      }
    }
    return stmt;
  }

  parseWhile(): WhileStmtNode {
    const cond = this.expression();
    if (!this.match(TokenType.LeftBrace)) {
      this.expect(TokenType.LeftBrace, "Expected '{' after while condition");
    }
    const body = this.parseBlock();
    if (!this.match(TokenType.RightBrace)) {
      this.expect(TokenType.RightBrace, "Expected '}' to close while");
    }
    return { kind: NodeKind.WhileStmt, line: cond.line, col: cond.col, condition: cond, body };
  }

  parseFor(): ForStmtNode {
    if (!this.check(TokenType.Ident)) { this.error("Expected iterator variable"); return { kind: NodeKind.BreakStmt, line: this.peek().line, col: this.peek().col } as any; }
    const iter = this.advance().lexeme;
    if (!this.match(TokenType.In)) {
      this.error("Expected 'in' in for loop");
    }
    const bound = this.expression();
    if (!this.match(TokenType.LeftBrace)) {
      this.expect(TokenType.LeftBrace, "Expected '{' after for bound");
    }
    const body = this.parseBlock();
    if (!this.match(TokenType.RightBrace)) {
      this.expect(TokenType.RightBrace, "Expected '}' to close for");
    }
    return { kind: NodeKind.ForStmt, line: this.peek().line, col: this.peek().col, iterator: iter, bound, body };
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
    if ([TokenType.Sub, TokenType.Not, TokenType.Mul, TokenType.And].some(t => this.check(t))) {
      const op = this.advance();
      const operand = this.unary();
      if (op.type === TokenType.Mul) {
        return { kind: NodeKind.AddressOfExpr, line: op.line, col: op.col, operand } as AddressOfExprNode;
      }
      if (op.type === TokenType.And) {
        return { kind: NodeKind.DerefExpr, line: op.line, col: op.col, operand } as DerefExprNode;
      }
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
        expr = { kind: NodeKind.IndexExpr, line: open.line, col: open.col, object: expr, index } as IndexExprNode;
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
      return { kind: NodeKind.Literal, line: t.line, col: t.col, literal_type: "inscription", value: t.lexeme } as LiteralNode;
    }
    if (this.match(TokenType.Char)) {
      const t = this.tokens[this.pos - 1];
      return { kind: NodeKind.Literal, line: t.line, col: t.col, literal_type: "rune", value: t.lexeme } as LiteralNode;
    }
    if (this.match(TokenType.Bool)) {
      const t = this.tokens[this.pos - 1];
      return { kind: NodeKind.Literal, line: t.line, col: t.col, literal_type: "judgment", value: t.lexeme } as LiteralNode;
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
