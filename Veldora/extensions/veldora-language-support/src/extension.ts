import * as vscode from "vscode";
import * as cp from "child_process";
import * as path from "path";
import {
  LanguageClient,
  LanguageClientOptions,
  ServerOptions,
  StreamInfo,
  TransportKind
} from "vscode-languageclient/node";

function spawnServer(context: vscode.ExtensionContext): ServerOptions {
  const serverPath = context.asAbsolutePath("out/server/server.js");
  return () => {
    const child = cp.spawn(process.execPath, [serverPath], {
      stdio: ["pipe", "pipe", "inherit"]
    });
    return Promise.resolve({ reader: child.stdout!, writer: child.stdin! } as StreamInfo);
  };
}

export function activate(context: vscode.ExtensionContext) {
  const serverOptions = spawnServer(context);

  const clientOptions: LanguageClientOptions = {
    documentSelector: [{ language: "veldora", scheme: "file" }],
    synchronize: { configurationSection: "veldora" }
  };

  const client = new LanguageClient(
    "veldoraLanguageServer",
    "Veldora Language Server",
    serverOptions,
    clientOptions
  );

  context.subscriptions.push(client);
  client.start();
}

export function deactivate(): Thenable<void> | undefined {
  return undefined;
}
