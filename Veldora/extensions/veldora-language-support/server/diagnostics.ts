import { tokenize, TokenType } from "./parser.js";

const BUILTIN_IDENTS: string[] = ["print", "range", "len", "input"];

export function getDiagnostics(src: string): { message: string; line: number; col: number; severity: number }[] {
  const diagnostics: { message: string; line: number; col: number; severity: number }[] = [];
  const tokens = tokenize(src);
  for (const t of tokens) {
    if (t.type === TokenType.Error) {
      diagnostics.push({ message: `Unexpected character '${t.lexeme}'`, line: t.line, col: t.col, severity: 1 });
    }
  }
  return diagnostics;
}

export function getBuiltins(): string[] {
  return [...BUILTIN_IDENTS];
}

export function getTypeKeywords(): string[] {
  return [];
}
