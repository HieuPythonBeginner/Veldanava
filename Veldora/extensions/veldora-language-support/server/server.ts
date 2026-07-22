import {
  createConnection,
  InitializeParams,
  SemanticTokensLegend
} from "vscode-languageserver";
import { StreamMessageReader, StreamMessageWriter } from "vscode-jsonrpc/node";
import { parseSource } from "./parser.js";
import { classifyProgram } from "./semanticTokens.js";

const connection = createConnection(new StreamMessageReader(process.stdin) as any, new StreamMessageWriter(process.stdout) as any);

const documents = new Map<string, string>();

const legend: SemanticTokensLegend = {
  tokenTypes: ["variable", "parameter", "property", "enumMember"],
  tokenModifiers: ["readOnly", "static", "declaration", "defaultLibrary"]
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
      }
    }
  };
});

connection.onNotification("textDocument/didOpen", (params: any) => {
  if (params.textDocument) {
    documents.set(params.textDocument.uri, params.textDocument.text ?? "");
  }
});

connection.onNotification("textDocument/didChange", (params: any) => {
  if (params.textDocument && params.contentChanges && params.contentChanges.length > 0) {
    documents.set(params.textDocument.uri, params.contentChanges[params.contentChanges.length - 1].text);
  }
});

connection.onRequest("textDocument/semanticTokens/full", async (params: any) => {
  const text = documents.get(params.textDocument.uri);
  if (!text) return null;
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
