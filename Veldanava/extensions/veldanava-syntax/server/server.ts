import {
  createConnection,
  InitializeParams,
  SemanticTokensLegend,
  CompletionItem,
  CompletionItemKind,
  Hover,
  MarkupKind,
  Diagnostic,
  DiagnosticSeverity,
  Location
} from "vscode-languageserver";
import { TextDocument } from "vscode-languageserver-textdocument";
import { parseSource } from "./parser.js";
import { classifyProgram } from "./semanticTokens.js";
import { getHover } from "./hover.js";
import { findDefinition } from "./definition.js";
import { getDiagnostics, getBuiltins, getTypeKeywords } from "./diagnostics.js";
import { getCompletions } from "./completion.js";

const connection = createConnection(process.stdin as any, process.stdout as any);

const documents = new Map<string, TextDocument>();

const legend: SemanticTokensLegend = {
  tokenTypes: ["variable", "parameter", "property", "enumMember", "function", "type", "keyword", "operator", "inscription", "number", "comment", "genus", "composaggregate"],
  tokenModifiers: ["readOnly", "static", "declaration", "defaultLibrary", "modification"]
};

const tokenTypeIndex: Record<string, number> = {};
legend.tokenTypes.forEach((t, i) => { tokenTypeIndex[t] = i; });
const tokenModifierIndex: Record<string, number> = {};
legend.tokenModifiers.forEach((t, i) => { tokenModifierIndex[t] = i; });

connection.onInitialize((_params: InitializeParams) => {
  return {
    capabilities: {
      textDocumentSync: 1,
      semanticTokensProvider: {
        full: true,
        legend
      },
      hoverProvider: true,
      definitionProvider: true,
      diagnosticProvider: {
        interFileDependencies: false,
        workspaceDiagnostics: false
      },
      completionProvider: {
        triggerCharacters: [".", "("]
      }
    }
  };
});

connection.onNotification("textDocument/didOpen", (params: any) => {
  if (params.textDocument) {
    documents.set(params.textDocument.uri, TextDocument.create(params.textDocument.uri, "veldanava", params.textDocument.version, params.textDocument.text ?? ""));
  }
});

connection.onNotification("textDocument/didChange", (params: any) => {
  if (params.textDocument && params.contentChanges && params.contentChanges.length > 0) {
    const doc = documents.get(params.textDocument.uri);
    if (doc) {
      const change = params.contentChanges[params.contentChanges.length - 1];
      documents.set(params.textDocument.uri, TextDocument.update(doc, [change], params.textDocument.version));
    }
  }
});

connection.onNotification("textDocument/didClose", (params: any) => {
  documents.delete(params.textDocument.uri);
});

connection.onRequest("textDocument/semanticTokens/full", async (params: any) => {
  const text = documents.get(params.textDocument.uri)?.getText() ?? "";
  try {
    const ast = parseSource(text);
    const classified = classifyProgram(ast);
    const data = encodeSemanticTokens(classified);
    return { data };
  } catch (e) {
    connection.console.error(`Semantic tokens error: ${(e as Error).message}`);
    return null;
  }
});

connection.onRequest("textDocument/hover", async (params: any) => {
  const text = documents.get(params.textDocument.uri)?.getText() ?? "";
  const pos = params.position;
  try {
    const ast = parseSource(text);
    const hoverText = getHover(ast, pos.line + 1, pos.character + 1);
    if (hoverText) {
      return {
        contents: {
          kind: MarkupKind.Markdown,
          value: hoverText
        }
      };
    }
  } catch (e) {
    connection.console.error(`Hover error: ${(e as Error).message}`);
  }
  return null;
});

connection.onRequest("textDocument/definition", async (params: any) => {
  const text = documents.get(params.textDocument.uri)?.getText() ?? "";
  const pos = params.position;
  try {
    const ast = parseSource(text);
    const def = findDefinition(ast, pos.line + 1, pos.character + 1);
    if (def) {
      return {
        uri: params.textDocument.uri,
        range: {
          start: { line: def.line, character: def.col },
          end: { line: def.line, character: def.col + 10 }
        }
      };
    }
  } catch (e) {
    connection.console.error(`Definition error: ${(e as Error).message}`);
  }
  return null;
});

connection.onRequest("textDocument/completion", async (params: any) => {
  const text = documents.get(params.textDocument.uri)?.getText() ?? "";
  const pos = params.position;
  try {
    const ast = parseSource(text);
    const items = getCompletions(ast, pos.line + 1, pos.character + 1);
    const allItems = [...items, ...getBuiltins(), ...getTypeKeywords()];
    const unique = Array.from(new Set(allItems));
    return {
      items: unique.map(name => {
        let kind: CompletionItemKind = CompletionItemKind.Variable;
        if (name === "invoke" || name === "genus" || name === "composaggregate") kind = CompletionItemKind.Function;
        else if (["origin_integer32", "origin_integer64", "origin_unsigned32", "origin_unsigned64", "astral_float32", "astral_float64", "judgment", "nihility", "rune", "inscription"].includes(name)) kind = CompletionItemKind.TypeParameter;
        else if (getBuiltins().includes(name)) kind = CompletionItemKind.Function;
        return { label: name, kind };
      })
    };
  } catch (e) {
    connection.console.error(`Completion error: ${(e as Error).message}`);
  }
  return { items: [] };
});

connection.onRequest("textDocument/diagnostic", async (params: any) => {
  const text = documents.get(params.textDocument.uri)?.getText() ?? "";
  const diags = getDiagnostics(text);
  return {
    items: diags.map(d => ({
      range: {
        start: { line: d.line - 1, character: d.col - 1 },
        end: { line: d.line - 1, character: d.col }
      },
      severity: d.severity === 1 ? DiagnosticSeverity.Error : DiagnosticSeverity.Warning,
      message: d.message,
      source: "veldanava"
    }))
  };
});

connection.listen();

function encodeInt(value: number): number {
  if (value < 0) {
    return ((-value) << 1) | 1;
  }
  return value << 1;
}

function encodeSemanticTokens(tokens: { line: number; col: number; length: number; type: string; modifiers: string[] }[]): number[] {
  const result: number[] = [];
  let prevLine = 0;
  let prevCol = 0;
  for (const token of tokens) {
    const line = token.line - 1;
    const col = token.col - 1;
    const deltaLine = line - prevLine;
    const deltaStart = col - prevCol;
    prevLine = line;
    prevCol = col;
    result.push(encodeInt(deltaLine));
    result.push(encodeInt(deltaStart));
    result.push(encodeInt(token.length));
    result.push(tokenTypeIndex[token.type] ?? 0);
    if (token.modifiers && token.modifiers.length > 0) {
      const encoded = token.modifiers.map(m => tokenModifierIndex[m] ?? 0);
      result.push(encoded.reduce((acc, v) => acc | (1 << v), 0));
    } else {
      result.push(0);
    }
  }
  return result;
}
