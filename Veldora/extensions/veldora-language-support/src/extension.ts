import * as vscode from "vscode";
import {
  LanguageClient,
  LanguageClientOptions,
  ServerOptions,
  TransportKind
} from "vscode-languageclient/node";

export function activate(context: vscode.ExtensionContext) {
  const serverPath = context.asAbsolutePath("out/server/server.js");

  const serverOptions: ServerOptions = {
    run: { command: "node", args: [serverPath], transport: TransportKind.stdio },
    debug: { command: "node", args: [serverPath, "--inspect=6009"], transport: TransportKind.stdio }
  };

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
