import * as vscode from "vscode";
import * as cp from "child_process";
import {
  LanguageClient,
  LanguageClientOptions,
  ServerOptions,
  StreamInfo,
  TransportKind
} from "vscode-languageclient";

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
    documentSelector: [{ language: "veldanava", scheme: "file" }],
    synchronize: { configurationSection: "veldanava" }
  };

  const client = new LanguageClient(
    "veldanavaLanguageServer",
    "Veldanava Language Server",
    serverOptions,
    clientOptions
  );

  context.subscriptions.push(client);
  client.start();
}

export function deactivate(): Thenable<void> | undefined {
  return undefined;
}
