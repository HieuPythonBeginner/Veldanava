import { tokenize, TokenType } from "./parser.js";

const TYPE_KEYWORDS: string[] = ["origin_integer32", "origin_integer64", "origin_unsigned32", "origin_unsigned64", "astral_float32", "astral_float64", "judgment", "nihility", "rune", "inscription"];
const BUILTIN_IDENTS: string[] = ["revelation", "domain_span", "sqrt", "cardinality", "push", "pop", "input", "parse", "format"];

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
  return [...TYPE_KEYWORDS];
}
