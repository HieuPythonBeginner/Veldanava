// Tokenizer + parser cho cú pháp Veldanava hiện tại (theo parser C++ trong compiler/src/frontend).
//
// Thiết kế:
//  - Khối được xác định bằng thụt lề: "header:" + INDENT ... DEDENT, rồi ";" ở cùng cột với header.
//  - Parser chịu lỗi: luôn tiến về phía trước (không bao giờ lặp vô hạn), ghi lỗi vào `errors`.
//  - AST giữ nguyên các kiểu node mà hover/completion/definition/semanticTokens dùng.

export enum TokenType {
  Ident,
  Keyword,
  Number,
  Float,
  String,
  FString,
  Char,
  Annotation,   // @star_king, @dragonoid, ...
  Directive,    // #Pre_Descent, #Beginning_Eden
  Op,           // + - * / % = == != < > <= >= -> <-> & | ^ << >> ~ !
  LParen,
  RParen,
  LBracket,
  RBracket,
  LBrace,
  RBrace,
  Comma,
  Semicolon,
  Colon,
  Dot,
  Indent,
  Dedent,
  Eof,
  Error,
}

export interface Token {
  type: TokenType;
  lexeme: string;
  line: number;
  col: number;
}

export interface ParseError {
  message: string;
  line: number;
  col: number;
  // true: cảnh báo (không chặn biên dịch), ví dụ file mảnh thiếu header.
  warning?: boolean;
}

// Từ khóa của ngôn ngữ (nguồn: compiler/src/frontend/lexer/keyword_table.h).
export const KEYWORDS: ReadonlySet<string> = new Set([
  "verdict", "otherwise", "nextlaw", "endure", "traverse", "belong",
  "deliverance", "absolute_severance", "cycle_shift",
  "establish", "immutable", "vessel_of_creation",
  "invoke", "genus", "composaggregate", "spatial_link_core_to", "bond",
  "fate", "fatebound", "recognition", "baseline",
  "Genesis", "Incorporate", "Sanction", "Sanc_invoke", "Sanc_genus", "Sanc_composaggregate",
  "Primordial_Regalia", "Initialize_Heaven", "realm", "proclaim", "foreign", "sanctioned_only",
  "Genesis_Imperium", "Celestial_Innheritance", "Omniversal_Providence",
  "Primordial_Actuation", "Ontological_Dominion", "Existential_Archetype",
  "origin_integer32", "origin_integer64", "origin_unsigned32", "origin_unsigned64",
  "astral_float32", "astral_float64", "judgment", "inscription", "rune", "nihility",
  "veracious", "fallacious",
  "conjunction", "alternity", "antithesis",
]);

const PRIMITIVE_TYPES: ReadonlySet<string> = new Set([
  "origin_integer32", "origin_integer64", "origin_unsigned32", "origin_unsigned64",
  "astral_float32", "astral_float64", "judgment", "inscription", "rune", "nihility",
]);

const VISIBILITY: ReadonlySet<string> = new Set(["Genesis_Imperium", "Celestial_Innheritance", "Omniversal_Providence"]);

function isIdentStart(c: string): boolean {
  return /[A-Za-z_]/.test(c);
}
function isIdentChar(c: string): boolean {
  return /[A-Za-z0-9_]/.test(c);
}

// ---------------------------------------------------------------------------
// Tokenizer
// ---------------------------------------------------------------------------

export function tokenize(src: string): Token[] {
  const toks: Token[] = [];
  const n = src.length;
  let i = 0;
  let line = 1;
  let lineStart = 0;
  let atLineStart = true;
  const indents: number[] = [0];

  const push = (type: TokenType, lexeme: string, l: number, c: number) => {
    toks.push({ type, lexeme, line: l, col: c });
  };
  const colAt = (pos: number) => pos - lineStart + 1;

  // Đọc chuỗi "..." hoặc '...' bắt đầu tại i (src[i] là dấu nháy). Trả về nội dung, hoặc null nếu chưa đóng trên dòng.
  const readQuoted = (): string | null => {
    const q = src[i];
    let j = i + 1;
    let out = "";
    while (j < n && src[j] !== q && src[j] !== "\n") {
      if (src[j] === "\\" && j + 1 < n && src[j + 1] !== "\n") {
        out += src[j] + src[j + 1];
        j += 2;
      } else {
        out += src[j];
        j++;
      }
    }
    if (j >= n || src[j] !== q) return null;
    i = j + 1;
    return out;
  };

  while (i < n) {
    if (atLineStart) {
      atLineStart = false;
      // Đo thụt lề. Dòng trống hoặc chỉ có comment không tạo INDENT/DEDENT.
      let j = i;
      let width = 0;
      while (j < n && (src[j] === " " || src[j] === "\t")) {
        width += src[j] === "\t" ? 4 : 1;
        j++;
      }
      const blank = j >= n || src[j] === "\n" || src[j] === "\r" || src.startsWith("//", j);
      if (!blank) {
        const top = indents[indents.length - 1];
        if (width > top) {
          indents.push(width);
          push(TokenType.Indent, "", line, 1);
        } else if (width < top) {
          while (indents.length > 1 && indents[indents.length - 1] > width) {
            indents.pop();
            push(TokenType.Dedent, "", line, colAt(j));
          }
          if (indents[indents.length - 1] !== width) {
            push(TokenType.Error, "Inconsistent indentation", line, colAt(j));
            indents[indents.length - 1] = width;
          }
        }
      }
      i = j;
      continue;
    }

    const c = src[i];
    const l = line;
    const c0 = colAt(i);

    if (c === "\n") {
      i++;
      line++;
      lineStart = i;
      atLineStart = true;
      continue;
    }
    if (c === " " || c === "\t" || c === "\r") {
      i++;
      continue;
    }
    if (c === "/" && src[i + 1] === "/") {
      while (i < n && src[i] !== "\n") i++;
      continue;
    }
    if (c === "#" || c === "@") {
      let j = i + 1;
      while (j < n && isIdentChar(src[j])) j++;
      if (j === i + 1) {
        push(TokenType.Error, c, l, c0);
        i++;
        continue;
      }
      const text = src.substring(i, j);
      push(c === "#" ? TokenType.Directive : TokenType.Annotation, text, l, c0);
      i = j;
      continue;
    }
    if (c === '"' || c === "'") {
      const s = readQuoted();
      if (s === null) {
        push(TokenType.Error, "unterminated string", l, c0);
        // bỏ qua đến hết dòng
        while (i < n && src[i] !== "\n") i++;
        continue;
      }
      push(c === '"' ? TokenType.String : TokenType.Char, s, l, c0);
      continue;
    }
    if (/[0-9]/.test(c)) {
      let j = i;
      while (j < n && /[0-9]/.test(src[j])) j++;
      let type = TokenType.Number;
      if (src[j] === "." && j + 1 < n && /[0-9]/.test(src[j + 1])) {
        type = TokenType.Float;
        j++;
        while (j < n && /[0-9]/.test(src[j])) j++;
      }
      push(type, src.substring(i, j), l, c0);
      i = j;
      continue;
    }
    if (isIdentStart(c)) {
      let j = i;
      while (j < n && isIdentChar(src[j])) j++;
      const word = src.substring(i, j);
      // f"..." hoặc f'...' : chuỗi định dạng
      if (word === "f" && (src[j] === '"' || src[j] === "'")) {
        i = j;
        const s = readQuoted();
        if (s === null) {
          push(TokenType.Error, "unterminated string", l, c0);
          while (i < n && src[i] !== "\n") i++;
        } else {
          push(TokenType.FString, s, l, c0);
        }
        continue;
      }
      push(KEYWORDS.has(word) ? TokenType.Keyword : TokenType.Ident, word, l, c0);
      i = j;
      continue;
    }

    // Toán tử: thử chuỗi dài trước
    const three = src.substring(i, i + 3);
    if (three === "<->") {
      push(TokenType.Op, three, l, c0);
      i += 3;
      continue;
    }
    const two = src.substring(i, i + 2);
    if (["->", "==", "!=", "<=", ">=", "<<", ">>", "+=", "-=", "*=", "/=", "%="].includes(two)) {
      push(TokenType.Op, two, l, c0);
      i += 2;
      continue;
    }
    if ("+-*/%=<>&|^~!".includes(c)) {
      push(TokenType.Op, c, l, c0);
      i++;
      continue;
    }
    const punct: Record<string, TokenType> = {
      "(": TokenType.LParen,
      ")": TokenType.RParen,
      "[": TokenType.LBracket,
      "]": TokenType.RBracket,
      "{": TokenType.LBrace,
      "}": TokenType.RBrace,
      ",": TokenType.Comma,
      ";": TokenType.Semicolon,
      ":": TokenType.Colon,
      ".": TokenType.Dot,
    };
    if (punct[c] !== undefined) {
      push(punct[c], c, l, c0);
      i++;
      continue;
    }

    push(TokenType.Error, c, l, c0);
    i++;
  }

  while (indents.length > 1) {
    indents.pop();
    push(TokenType.Dedent, "", line, colAt(n));
  }
  push(TokenType.Eof, "", line, colAt(n));
  return toks;
}

// ---------------------------------------------------------------------------
// AST
// ---------------------------------------------------------------------------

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
  SanctionBlock,
}

export interface Node {
  kind: NodeKind;
  line: number;
  col: number;
}

export interface ProgramNode extends Node {
  kind: NodeKind.Program;
  statements: Node[];
  file_annotations: string[];
  genesis_keywords: string[];
  errors: ParseError[];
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
  inner_kind: string; // "invoke" | "genus" | "composaggregate" | "vessel_of_creation"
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
  operators: string[]; // tên toán tử/kiểu cấp phép dạng trần, ví dụ: establish, revelation
  funcs: string[];     // hàm cấp phép: Sanc_invoke f(), Sanc_genus G(), f()
  oop: string[];       // module: "mod<->fn"
}

// ---------------------------------------------------------------------------
// Parser
// ---------------------------------------------------------------------------

class Parser {
  private pos = 0;
  readonly errors: ParseError[] = [];
  private pendingAnnotations: string[] = [];
  readonly genesisKeywords: string[] = [];

  constructor(private toks: Token[]) {}

  // ----- cơ bản -----
  private peek(k = 0): Token {
    return this.toks[Math.min(this.pos + k, this.toks.length - 1)];
  }
  private adv(): Token {
    const t = this.peek();
    if (this.pos < this.toks.length - 1) this.pos++;
    return t;
  }
  private at(type: TokenType): boolean {
    return this.peek().type === type;
  }
  private isKw(lex: string, k = 0): boolean {
    const t = this.peek(k);
    return t.type === TokenType.Keyword && t.lexeme === lex;
  }
  private isOp(lex: string, k = 0): boolean {
    const t = this.peek(k);
    return t.type === TokenType.Op && t.lexeme === lex;
  }
  private eat(type: TokenType): boolean {
    if (this.at(type)) {
      this.adv();
      return true;
    }
    return false;
  }
  private eatOp(lex: string): boolean {
    if (this.isOp(lex)) {
      this.adv();
      return true;
    }
    return false;
  }
  private err(message: string, t: Token = this.peek()): void {
    // Một vị trí chỉ báo một lỗi (tránh trùng lặp khi nhiều tầng cùng phát hiện).
    const last = this.errors[this.errors.length - 1];
    if (last && last.line === t.line && last.col === t.col) return;
    this.errors.push({ message, line: t.line, col: t.col });
  }
  private expectSemi(message = "expected ';'"): void {
    if (!this.eat(TokenType.Semicolon)) this.err(message);
  }
  // Bỏ qua đến hết câu lệnh sau lỗi (dấu ';' hoặc ranh giới khối).
  private skipToSync(): void {
    while (!this.at(TokenType.Eof) && !this.at(TokenType.Indent) && !this.at(TokenType.Dedent)) {
      if (this.adv().type === TokenType.Semicolon) return;
    }
  }

  // ----- chương trình -----
  parseProgram(): ProgramNode {
    const prog: ProgramNode = {
      kind: NodeKind.Program,
      line: 1,
      col: 1,
      statements: [],
      file_annotations: [],
      genesis_keywords: this.genesisKeywords,
      errors: this.errors,
    };
    let hasPreDescent = false;
    let hasRegalia = false;
    let hasEden = false;
    while (!this.at(TokenType.Eof)) {
      const before = this.pos;
      if (this.at(TokenType.Directive) && this.peek().lexeme === "#Pre_Descent") {
        const d = this.adv();
        hasPreDescent = true;
        if (this.isKw("Primordial_Regalia")) {
          this.adv();
          hasRegalia = true;
        } else {
          this.err("'#Pre_Descent' thiếu 'Primordial_Regalia': viết '#Pre_Descent Primordial_Regalia'", d);
        }
      } else if (this.at(TokenType.Directive) && this.peek().lexeme === "#Beginning_Eden") {
        const d = this.adv();
        hasEden = true;
        if (!hasRegalia) this.err("'#Beginning_Eden' cần chế độ thần: viết '#Pre_Descent Primordial_Regalia' trước đó", d);
      } else if (this.isKw("Genesis") && this.peek(1).type === TokenType.Colon) {
        this.genesisBlock();
      } else if (this.at(TokenType.Annotation)) {
        const a = this.adv().lexeme;
        if (!prog.file_annotations.includes(a)) prog.file_annotations.push(a);
        this.pendingAnnotations.push(a);
      } else {
        const s = this.statement();
        if (s) prog.statements.push(s);
      }
      if (this.pos === before) {
        this.err(`unexpected '${this.peek().lexeme || "end of file"}'`);
        this.adv();
      }
    }
    // File mảnh (fragment) được ghép lại khi biên dịch nên có thể thiếu header: chỉ cảnh báo.
    if (!hasPreDescent) {
      this.errors.push({ message: "thiếu header '#Pre_Descent Primordial_Regalia' ở dòng 1 (bỏ qua nếu đây là file mảnh)", line: 1, col: 1, warning: true });
    } else if (!hasEden) {
      this.errors.push({ message: "thiếu '#Beginning_Eden' trong header", line: 1, col: 1, warning: true });
    }
    return prog;
  }

  // Genesis: <danh sách từ khóa>; — khai báo từ khóa được phép dùng.
  private genesisBlock(): void {
    this.adv(); // Genesis
    this.adv(); // :
    if (!this.eat(TokenType.Indent)) {
      this.err("expected indented keyword list after 'Genesis:'");
      return;
    }
    while (!this.at(TokenType.Dedent) && !this.at(TokenType.Eof)) {
      const before = this.pos;
      if (this.eat(TokenType.Semicolon)) continue;
      const t = this.peek();
      if (t.type === TokenType.Keyword || t.type === TokenType.Ident) {
        this.adv();
        this.genesisKeywords.push(t.lexeme);
        this.expectSemi();
      } else {
        this.err(`unexpected '${t.lexeme || "end of file"}' in Genesis block`);
      }
      if (this.pos === before) this.adv();
    }
    this.eat(TokenType.Dedent);
    this.eat(TokenType.Semicolon);
  }

  // Một câu lệnh (dùng cho cả cấp chương trình và trong thân khối).
  private statement(): Node | null {
    const t = this.peek();
    switch (t.type) {
      case TokenType.Error:
        // Lỗi của tokenizer đã được ghi vào errors trong parseSource.
        this.adv();
        return null;
      case TokenType.Semicolon:
        this.adv();
        return null;
      case TokenType.Directive:
        this.adv();
        return null;
      case TokenType.Annotation:
        this.pendingAnnotations.push(this.adv().lexeme);
        return null;
      case TokenType.Ident:
        if (t.lexeme === "genesis") {
          // Tiền tố 'genesis' đã bỏ (perr 36 của compiler).
          this.err(`tiền tố 'genesis' đã bỏ: viết trần '${this.peek(1).lexeme}' và khai báo nó trong khối Genesis:`, t);
          this.adv();
          return null;
        }
        break;
      case TokenType.Keyword:
        break;
      default:
        break;
    }

    if (t.type === TokenType.Keyword) {
      if (VISIBILITY.has(t.lexeme) || t.lexeme === "foreign" || t.lexeme === "proclaim") {
        return this.declaration();
      }
      switch (t.lexeme) {
        case "invoke":
        case "genus":
        case "composaggregate":
        case "establish":
        case "immutable":
        case "vessel_of_creation":
          return this.declaration();
        case "Primordial_Regalia":
          this.adv();
          return null;
        case "Initialize_Heaven": {
          this.adv();
          this.expectSemi();
          return { kind: NodeKind.ExprStmt, line: t.line, col: t.col, expression: null } as ExprStmtNode;
        }
        case "Sanction":
          if (this.peek(1).type === TokenType.Colon) return this.sanction();
          break;
        case "Incorporate":
          return this.incorporate();
        case "realm":
          return this.realm();
        case "verdict":
          return this.ifStmt();
        case "endure":
          return this.whileStmt();
        case "traverse":
          return this.forStmt();
        case "fate":
        case "recognition":
          return this.switchStmt();
        case "deliverance":
          return this.returnStmt();
        case "absolute_severance":
        case "cycle_shift": {
          this.adv();
          this.expectSemi();
          return t.lexeme === "cycle_shift"
            ? ({ kind: NodeKind.ContinueStmt, line: t.line, col: t.col } as ContinueStmtNode)
            : ({ kind: NodeKind.BreakStmt, line: t.line, col: t.col } as BreakStmtNode);
        }
        case "Genesis":
          this.err("khối 'Genesis:' chỉ được viết ở đầu file", t);
          this.adv();
          return null;
        default:
          break;
      }
    }

    // Câu lệnh biểu thức.
    const expr = this.expr();
    if (!expr) {
      this.skipToSync();
      return null;
    }
    this.expectSemi();
    return { kind: NodeKind.ExprStmt, line: t.line, col: t.col, expression: expr } as ExprStmtNode;
  }

  // Khai báo: [visibility] [foreign] [proclaim] invoke|genus|composaggregate|establish|immutable|vessel_of_creation
  private declaration(): Node | null {
    let vis: string | null = null;
    if (this.at(TokenType.Keyword) && VISIBILITY.has(this.peek().lexeme)) vis = this.adv().lexeme;
    let isForeign = false;
    if (this.isKw("foreign")) {
      this.adv();
      isForeign = true;
    }
    if (this.isKw("proclaim")) this.adv();

    if (this.isKw("invoke")) return this.funcDecl(isForeign);
    if (this.isKw("genus") || this.isKw("composaggregate")) return this.typeDecl();
    if (this.isKw("establish") || this.isKw("immutable") || this.isKw("vessel_of_creation")) return this.varDecl();
    this.err(`expected declaration${vis ? ` after '${vis}'` : ""}`);
    return null;
  }

  private funcDecl(isForeign: boolean): GenesisDeclNode {
    const kw = this.adv(); // invoke
    const nameTok = this.peek();
    let name = "";
    if (nameTok.type === TokenType.Ident) {
      name = this.adv().lexeme;
    } else {
      this.err("expected function name after 'invoke'");
    }
    const node: GenesisDeclNode = {
      kind: NodeKind.GenesisDecl,
      line: nameTok.type === TokenType.Ident ? nameTok.line : kw.line,
      col: nameTok.type === TokenType.Ident ? nameTok.col : kw.col,
      inner_kind: "invoke",
      name,
      params: [],
      return_type: null,
      body: null,
    };
    if (this.eat(TokenType.LParen)) {
      while (!this.at(TokenType.RParen) && !this.at(TokenType.Eof)) {
        if (!this.at(TokenType.Ident)) {
          this.err("expected parameter name");
          break;
        }
        const pn = this.adv();
        let ptype: string | null = null;
        if (this.eat(TokenType.Colon)) ptype = this.typeName();
        node.params.push({ name: pn.lexeme, type: ptype });
        if (!this.eat(TokenType.Comma)) break;
      }
      if (!this.eat(TokenType.RParen)) this.err("expected ')'");
    }
    if (this.eatOp("->")) node.return_type = this.typeName();
    if (isForeign) {
      this.expectSemi();
      return node;
    }
    if (!this.eat(TokenType.Colon)) {
      this.err("expected ':' before function body");
      return node;
    }
    node.body = this.blockBody(false);
    return node;
  }

  private typeDecl(): GenesisDeclNode {
    const kw = this.adv(); // genus | composaggregate
    const nameTok = this.peek();
    let name = "";
    if (nameTok.type === TokenType.Ident) {
      name = this.adv().lexeme;
    } else {
      this.err(`expected name after '${kw.lexeme}'`);
    }
    const node: GenesisDeclNode = {
      kind: NodeKind.GenesisDecl,
      line: nameTok.line,
      col: nameTok.col,
      inner_kind: kw.lexeme,
      name,
      params: [],
      return_type: null,
      body: null,
    };
    if (!this.eat(TokenType.Colon)) {
      this.err(`expected ':' after '${kw.lexeme} ${name}'`);
      return node;
    }
    node.body = this.blockBody(false);
    return node;
  }

  private varDecl(): VarDeclNode | ConstDeclNode {
    const kw = this.adv();
    this.pendingAnnotations = [];
    let type: string | null = null;
    const t = this.peek();
    if ((t.type === TokenType.Keyword && PRIMITIVE_TYPES.has(t.lexeme)) ||
        (t.type === TokenType.Keyword && (t.lexeme === "spatial_link_core_to" || t.lexeme === "bond")) ||
        (t.type === TokenType.Ident && this.peek(1).type === TokenType.Ident) ||
        (t.type === TokenType.Ident && this.isOp("<", 1)) ||
        (t.type === TokenType.Ident && this.peek(1).type === TokenType.LBracket && this.peek(2).type === TokenType.RBracket)) {
      type = this.typeName();
    }
    const nameTok = this.peek();
    let name = "";
    if (nameTok.type === TokenType.Ident) {
      name = this.adv().lexeme;
    } else {
      this.err(`expected variable name after '${kw.lexeme}'`);
    }
    let initializer: Node | null = null;
    if (this.eatOp("=")) initializer = this.expr();
    this.expectSemi();

    if (kw.lexeme === "immutable") {
      return { kind: NodeKind.ConstDecl, line: nameTok.line, col: nameTok.col, name, type, initializer } as ConstDeclNode;
    }
    return {
      kind: NodeKind.VarDecl,
      line: nameTok.line,
      col: nameTok.col,
      name,
      type,
      initializer,
      is_mutable: true,
    } as VarDeclNode;
  }

  // Tên kiểu: [spatial_link_core_to|bond] T [ ] ... ; uncertainty<T>, causality<A,B> ; T[] -> array[T]
  private typeName(): string {
    let prefix = "";
    if (this.isKw("spatial_link_core_to")) {
      this.adv();
      prefix = "spatial_link_core_to ";
    } else if (this.isKw("bond")) {
      this.adv();
      prefix = "bond ";
    } else if (this.eatOp("&") || this.eatOp("*")) {
      prefix = "spatial_link_core_to ";
    }
    const t = this.peek();
    const isBase = (t.type === TokenType.Keyword && PRIMITIVE_TYPES.has(t.lexeme)) || t.type === TokenType.Ident;
    if (!isBase) {
      this.err("expected type name");
      return prefix.trim();
    }
    let base = this.adv().lexeme;
    if (prefix === "" && (base === "uncertainty" || base === "causality") && this.eatOp("<")) {
      const first = this.typeName();
      let inner = first;
      if (base === "causality") {
        if (!this.eat(TokenType.Comma)) this.err("expected ',' in causality<...>");
        inner = `${first},${this.typeName()}`;
      }
      if (!this.eatOp(">")) this.err("expected '>'");
      base = `${base}<${inner}>`;
    }
    while (this.at(TokenType.LBracket) && this.peek(1).type === TokenType.RBracket) {
      this.adv();
      this.adv();
      base = `array[${base}]`;
    }
    return prefix + base;
  }

  // Sanction: một danh sách mục phẳng, mỗi mục kết thúc bằng ';'.
  private sanction(): SanctionBlockNode {
    const kw = this.adv(); // Sanction
    const node: SanctionBlockNode = {
      kind: NodeKind.SanctionBlock,
      line: kw.line,
      col: kw.col,
      operators: [],
      funcs: [],
      oop: [],
    };
    if (!this.eat(TokenType.Colon)) {
      this.err("expected ':' after 'Sanction'");
      return node;
    }
    if (!this.eat(TokenType.Indent)) {
      this.err("expected indented block after 'Sanction:'");
      return node;
    }
    while (!this.at(TokenType.Dedent) && !this.at(TokenType.Eof)) {
      const before = this.pos;
      if (this.eat(TokenType.Semicolon)) continue;
      if (this.at(TokenType.Error)) {
        this.adv();
        continue;
      }
      let sancKw = "";
      if (this.isKw("Sanc_invoke") || this.isKw("Sanc_genus") || this.isKw("Sanc_composaggregate")) {
        sancKw = this.adv().lexeme;
      }
      const nt = this.peek();
      if (nt.type !== TokenType.Ident && nt.type !== TokenType.Keyword) {
        this.err("expected identifier in Sanction block");
        this.skipToSync();
        continue;
      }
      this.adv();
      let name = nt.lexeme;
      let isModule = false;
      if (this.eatOp("<->")) {
        const f = this.peek();
        if (f.type === TokenType.Ident || f.type === TokenType.Keyword) {
          this.adv();
          name = `${nt.lexeme}<->${f.lexeme}`;
          isModule = true;
        } else {
          this.err("expected function name after '<->'");
        }
      }
      let hasParens = false;
      if (this.eat(TokenType.LParen)) {
        hasParens = true;
        if (!this.eat(TokenType.RParen)) this.err("expected ')'");
      }
      if (sancKw !== "" && !hasParens) {
        this.err(`'${sancKw} ${name}' thiếu '()'`, nt);
      }
      this.expectSemi();
      if (isModule) node.oop.push(name);
      else if (sancKw !== "" || hasParens) node.funcs.push(name);
      else node.operators.push(name);
      if (this.pos === before) this.adv();
    }
    this.eat(TokenType.Dedent);
    this.eat(TokenType.Semicolon);
    return node;
  }

  private incorporate(): IncorporateNode {
    const kw = this.adv();
    const node: IncorporateNode = { kind: NodeKind.IncorporateStmt, line: kw.line, col: kw.col, modules: [] };
    do {
      const t = this.peek();
      if (t.type !== TokenType.Ident) {
        this.err("expected module identifier");
        break;
      }
      this.adv();
      node.modules.push(t.lexeme);
    } while (this.eat(TokenType.Comma));
    // Incorporate math sanctioned_only abs, max;  — chỉ lấy các ký hiệu được liệt kê
    if (this.isKw("sanctioned_only")) {
      this.adv();
      do {
        const t = this.peek();
        if (t.type !== TokenType.Ident) {
          this.err("expected symbol after 'sanctioned_only'");
          break;
        }
        this.adv();
      } while (this.eat(TokenType.Comma));
    }
    this.expectSemi();
    return node;
  }

  // realm <tên>: <thân>; — không gây ra nút riêng, trả về khối để duyệt được nội dung.
  private realm(): BlockNode {
    const kw = this.adv();
    if (this.at(TokenType.Ident)) this.adv();
    else this.err("expected namespace identifier");
    if (!this.eat(TokenType.Colon)) this.err("expected ':' after realm name");
    return this.blockBody(false, kw);
  }

  // Thân khối: INDENT ... DEDENT, sau đó ';' (bắt buộc với verdict/nextlaw/otherwise).
  private blockBody(requireSemi: boolean, header?: Token): BlockNode {
    const start = header ?? this.peek();
    const block: BlockNode = { kind: NodeKind.Block, line: start.line, col: start.col, statements: [] };
    if (!this.eat(TokenType.Indent)) {
      this.err("expected indented block");
    } else {
      while (!this.at(TokenType.Dedent) && !this.at(TokenType.Eof)) {
        const before = this.pos;
        const s = this.statement();
        if (s) block.statements.push(s);
        if (this.pos === before) {
          this.err(`unexpected '${this.peek().lexeme}'`);
          this.adv();
        }
      }
      this.eat(TokenType.Dedent);
    }
    if (requireSemi) {
      if (!this.eat(TokenType.Semicolon)) this.err("missing ';' to close this verdict branch");
    } else {
      this.eat(TokenType.Semicolon);
    }
    return block;
  }

  private ifStmt(): IfStmtNode {
    const kw = this.adv(); // verdict
    const node: IfStmtNode = {
      kind: NodeKind.IfStmt,
      line: kw.line,
      col: kw.col,
      condition: this.expr(),
      then_block: null,
      else_block: null,
      elifs: [],
    };
    if (!this.eat(TokenType.Colon)) this.err("expected ':' after verdict condition");
    node.then_block = this.blockBody(true, kw);
    while (this.isKw("nextlaw")) {
      const nk = this.adv();
      const cond = this.expr();
      if (!this.eat(TokenType.Colon)) this.err("expected ':' after nextlaw condition");
      const block = this.blockBody(true, nk);
      node.elifs.push({ condition: cond, block });
    }
    if (this.isKw("otherwise")) {
      const ok = this.adv();
      if (!this.eat(TokenType.Colon)) this.err("expected ':' after 'otherwise'");
      node.else_block = this.blockBody(true, ok);
    }
    return node;
  }

  private whileStmt(): WhileStmtNode {
    const kw = this.adv(); // endure
    const condition = this.expr();
    if (!this.eat(TokenType.Colon)) this.err("expected ':' after endure condition");
    return { kind: NodeKind.WhileStmt, line: kw.line, col: kw.col, condition, body: this.blockBody(false, kw) };
  }

  private forStmt(): ForStmtNode {
    const kw = this.adv(); // traverse
    let iterator = "";
    let iterTok: Token = kw;
    if (this.at(TokenType.Ident)) {
      iterTok = this.adv();
      iterator = iterTok.lexeme;
    } else {
      this.err("expected loop variable after 'traverse'");
    }
    let bound: Node | null = null;
    if (this.isKw("belong")) {
      this.adv(); // 'belong' là từ khóa 'in'
      bound = this.expr();
    }
    if (!this.eat(TokenType.Colon)) this.err("expected ':' after traverse header");
    return {
      kind: NodeKind.ForStmt,
      line: iterTok.line,
      col: iterTok.col,
      iterator,
      bound,
      body: this.blockBody(false, kw),
    };
  }

  // fate <biểu thức>: / recognition <biểu thức>: — các nhánh gộp thành một khối.
  private switchStmt(): IfStmtNode {
    const kw = this.adv();
    const merged: BlockNode = { kind: NodeKind.Block, line: kw.line, col: kw.col, statements: [] };
    const scrutinee = this.expr();
    if (!this.eat(TokenType.Colon)) this.err(`expected ':' after '${kw.lexeme}' header`);
    if (this.eat(TokenType.Indent)) {
      while (!this.at(TokenType.Dedent) && !this.at(TokenType.Eof)) {
        const before = this.pos;
        if (this.eat(TokenType.Semicolon)) continue;
        if (this.isKw("fatebound")) {
          this.adv();
          this.expr();
        } else if (this.isKw("baseline")) {
          this.adv();
        } else {
          // mẫu của recognition: existent, void, fulfilled, breached, ...
          while (!this.at(TokenType.Colon) && !this.at(TokenType.Dedent) && !this.at(TokenType.Eof) && !this.at(TokenType.Semicolon)) {
            this.adv();
          }
        }
        if (this.eat(TokenType.Colon)) {
          const body = this.blockBody(true);
          merged.statements.push(...body.statements);
        }
        if (this.pos === before) this.adv();
      }
      this.eat(TokenType.Dedent);
    }
    this.eat(TokenType.Semicolon);
    return {
      kind: NodeKind.IfStmt,
      line: kw.line,
      col: kw.col,
      condition: scrutinee,
      then_block: merged,
      else_block: null,
      elifs: [],
    };
  }

  private returnStmt(): ReturnStmtNode {
    const kw = this.adv();
    let value: Node | null = null;
    if (!this.at(TokenType.Semicolon) && !this.at(TokenType.Dedent) && !this.at(TokenType.Eof)) {
      value = this.expr();
    }
    this.expectSemi();
    return { kind: NodeKind.ReturnStmt, line: kw.line, col: kw.col, value };
  }

  // ----- biểu thức -----
  private expr(): Node | null {
    return this.assignment();
  }

  private assignment(): Node | null {
    const left = this.logicalOr();
    if (!left) return null;
    if (this.isOp("=") || ["+=", "-=", "*=", "/=", "%="].some((op) => this.isOp(op))) {
      const t = this.adv();
      const value = this.assignment();
      return { kind: NodeKind.Assign, line: t.line, col: t.col, target: left, value } as AssignNode;
    }
    return left;
  }

  private binary(
    isOp: (t: Token) => boolean,
    next: () => Node | null
  ): Node | null {
    let left = next();
    if (!left) return null;
    while (isOp(this.peek())) {
      const opTok = this.adv();
      const right = next();
      if (!right) {
        this.err(`expected expression after '${opTok.lexeme}'`);
        break;
      }
      left = {
        kind: NodeKind.BinaryExpr,
        line: left.line,
        col: left.col,
        op: opTok.lexeme,
        left,
        right,
      } as BinaryExprNode;
    }
    return left;
  }

  private logicalOr(): Node | null {
    return this.binary((t) => t.type === TokenType.Keyword && t.lexeme === "alternity", () => this.logicalAnd());
  }
  private logicalAnd(): Node | null {
    return this.binary((t) => t.type === TokenType.Keyword && t.lexeme === "conjunction", () => this.comparison());
  }
  private comparison(): Node | null {
    const cmp = ["==", "!=", "<", ">", "<=", ">="];
    return this.binary((t) => t.type === TokenType.Op && cmp.includes(t.lexeme), () => this.bitwise());
  }
  private bitwise(): Node | null {
    const ops = ["|", "^", "&", "<<", ">>"];
    return this.binary((t) => t.type === TokenType.Op && ops.includes(t.lexeme), () => this.additive());
  }
  private additive(): Node | null {
    return this.binary((t) => t.type === TokenType.Op && (t.lexeme === "+" || t.lexeme === "-"), () => this.multiplicative());
  }
  private multiplicative(): Node | null {
    return this.binary(
      (t) => t.type === TokenType.Op && (t.lexeme === "*" || t.lexeme === "/" || t.lexeme === "%"),
      () => this.unary()
    );
  }

  private unary(): Node | null {
    const t = this.peek();
    if ((t.type === TokenType.Op && (t.lexeme === "-" || t.lexeme === "~" || t.lexeme === "!")) ||
        (t.type === TokenType.Keyword && t.lexeme === "antithesis")) {
      this.adv();
      const operand = this.unary();
      if (!operand) return null;
      return { kind: NodeKind.UnaryExpr, line: t.line, col: t.col, op: t.lexeme, operand } as UnaryExprNode;
    }
    if (t.type === TokenType.Op && t.lexeme === "&") {
      this.adv();
      const operand = this.unary();
      return { kind: NodeKind.AddressOfExpr, line: t.line, col: t.col, operand } as AddressOfExprNode;
    }
    if (t.type === TokenType.Op && t.lexeme === "*") {
      this.adv();
      const operand = this.unary();
      return { kind: NodeKind.DerefExpr, line: t.line, col: t.col, operand } as DerefExprNode;
    }
    return this.postfix();
  }

  private postfix(): Node | null {
    let e = this.primary();
    if (!e) return null;
    for (;;) {
      if (this.at(TokenType.LParen)) {
        this.adv();
        const args: Node[] = [];
        while (!this.at(TokenType.RParen) && !this.at(TokenType.Eof)) {
          const a = this.expr();
          if (!a) break;
          args.push(a);
          if (!this.eat(TokenType.Comma)) break;
        }
        if (!this.eat(TokenType.RParen)) this.err("expected ')' after arguments");
        if (e.kind === NodeKind.Identifier) {
          e = { kind: NodeKind.FuncCall, line: e.line, col: e.col, callee: (e as IdentifierNode).name, receiver: null, args } as FuncCallNode;
        } else if (e.kind === NodeKind.MemberExpr) {
          const m = e as MemberExprNode;
          e = { kind: NodeKind.FuncCall, line: m.line, col: m.col, callee: m.field, receiver: m.object, args } as FuncCallNode;
        } else {
          e = { kind: NodeKind.FuncCall, line: e.line, col: e.col, callee: "", receiver: e, args } as FuncCallNode;
        }
      } else if (this.at(TokenType.Dot)) {
        this.adv();
        const f = this.peek();
        if (f.type !== TokenType.Ident && f.type !== TokenType.Keyword) {
          this.err("expected field name after '.'");
          break;
        }
        this.adv();
        e = { kind: NodeKind.MemberExpr, line: f.line, col: f.col, object: e, field: f.lexeme } as MemberExprNode;
      } else if (this.at(TokenType.LBracket)) {
        this.adv();
        const index = this.expr();
        if (!this.eat(TokenType.RBracket)) this.err("expected ']'");
        e = { kind: NodeKind.IndexExpr, line: e.line, col: e.col, object: e, index } as IndexExprNode;
      } else {
        break;
      }
    }
    return e;
  }

  private primary(): Node | null {
    const t = this.peek();
    switch (t.type) {
      case TokenType.Number:
      case TokenType.Float:
      case TokenType.String:
      case TokenType.Char: {
        this.adv();
        const literal_type = t.type === TokenType.Number ? "int" : t.type === TokenType.Float ? "float" : t.type === TokenType.String ? "string" : "char";
        return { kind: NodeKind.Literal, line: t.line, col: t.col, literal_type, value: t.lexeme } as LiteralNode;
      }
      case TokenType.FString: {
        this.adv();
        return { kind: NodeKind.FormatString, line: t.line, col: t.col, parts: [{ literal: t.lexeme, expr: null }] } as FormatStringNode;
      }
      case TokenType.Ident: {
        this.adv();
        if (this.isOp("<->") && (this.peek(1).type === TokenType.Ident || this.peek(1).type === TokenType.Keyword)) {
          this.adv();
          const f = this.adv();
          return { kind: NodeKind.Identifier, line: t.line, col: t.col, name: `${t.lexeme}<->${f.lexeme}` } as IdentifierNode;
        }
        return { kind: NodeKind.Identifier, line: t.line, col: t.col, name: t.lexeme } as IdentifierNode;
      }
      case TokenType.Keyword:
        if (t.lexeme === "veracious" || t.lexeme === "fallacious") {
          this.adv();
          return { kind: NodeKind.Literal, line: t.line, col: t.col, literal_type: "bool", value: t.lexeme } as LiteralNode;
        }
        break;
      case TokenType.LParen: {
        this.adv();
        const e = this.expr();
        if (!this.eat(TokenType.RParen)) this.err("expected ')'");
        return e;
      }
      case TokenType.LBracket: {
        this.adv();
        const elements: Node[] = [];
        while (!this.at(TokenType.RBracket) && !this.at(TokenType.Eof)) {
          const e = this.expr();
          if (!e) break;
          elements.push(e);
          if (!this.eat(TokenType.Comma)) break;
        }
        if (!this.eat(TokenType.RBracket)) this.err("expected ']'");
        return { kind: NodeKind.ArrayLit, line: t.line, col: t.col, elements } as ArrayLitNode;
      }
      default:
        break;
    }
    if (t.type !== TokenType.Eof && t.type !== TokenType.Error) {
      this.err(`unexpected '${t.lexeme}' in expression`);
    }
    return null;
  }
}

export function parseSource(src: string): ProgramNode {
  const tokens = tokenize(src);
  const parser = new Parser(tokens);
  // Lỗi của bộ tokenizer (ký tự lạ, thụt lề sai, chuỗi chưa đóng) đưa vào danh sách lỗi.
  for (const t of tokens) {
    if (t.type === TokenType.Error) {
      const message =
        t.lexeme === "Inconsistent indentation" || t.lexeme === "unterminated string"
          ? t.lexeme
          : `Unexpected character '${t.lexeme}'`;
      parser.errors.push({ message, line: t.line, col: t.col });
    }
  }
  const prog = parser.parseProgram();
  prog.errors.sort((a, b) => a.line - b.line || a.col - b.col);
  return prog;
}
