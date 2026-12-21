import { parseSource } from "./parser.js";

const TYPE_KEYWORDS: string[] = ["origin_integer32", "origin_integer64", "origin_unsigned32", "origin_unsigned64", "astral_float32", "astral_float64", "judgment", "nihility", "rune", "inscription"];
const BUILTIN_IDENTS: string[] = ["revelation", "println", "domain_span", "sqrt", "cardinality", "invocation_count", "invocation_arguments", "abs", "floor", "ceil", "min", "max", "sin", "cos", "tan", "pow"];

// Lỗi cú pháp lấy từ parser (kèm lỗi của tokenizer: ký tự lạ, thụt lề sai, chuỗi chưa đóng).
export function getDiagnostics(src: string): { message: string; line: number; col: number; severity: number }[] {
  return parseSource(src).errors.map((e) => ({ message: e.message, line: e.line, col: e.col, severity: e.warning ? 2 : 1 }));
}

export function getBuiltins(): string[] {
  return [...BUILTIN_IDENTS];
}

export function getTypeKeywords(): string[] {
  return [...TYPE_KEYWORDS];
}
