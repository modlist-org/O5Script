// A client for `o5s lsp`, the language server: JSON-RPC over its standard input
// and output, and what VS Code asks of an extension answered with it. Written by
// hand so that the extension needs no packages and no build.
'use strict';
const vscode = require('vscode');
const { spawn } = require('child_process');

const Files = { language: 'o5s', scheme: 'file' };

// From the protocol to VS Code. Lines and columns count the same in both, and
// the kinds of things are one less here.
const position = p => new vscode.Position(p.line, p.character);
const range = r => new vscode.Range(position(r.start), position(r.end));
const location = l => new vscode.Location(vscode.Uri.parse(l.uri), range(l.range));
const edit = e => new vscode.TextEdit(range(e.range), e.newText);
function prose(x) {
  if (x == null) return undefined;
  const text = new vscode.MarkdownString();
  return x.kind === 'plaintext' ? text.appendText(x.value) : text.appendMarkdown(x.value ?? x);
}
function symbol(s) {
  const to = new vscode.DocumentSymbol(s.name, s.detail ?? '', s.kind - 1, range(s.range), range(s.selectionRange));
  to.children = (s.children ?? []).map(symbol);
  return to;
}
function diagnostic(d) {
  const to = new vscode.Diagnostic(range(d.range), d.message, (d.severity ?? 1) - 1);
  to.source = d.source;
  to.code = d.code;
  to.tags = d.tags;
  to.relatedInformation = d.relatedInformation?.map(r => new vscode.DiagnosticRelatedInformation(location(r.location), r.message));
  return to;
}
function completion(i) {
  const to = new vscode.CompletionItem(i.labelDetails ? { label: i.label, ...i.labelDetails } : i.label, (i.kind ?? 1) - 1);
  const text = i.textEdit?.newText ?? i.insertText;
  if (text != null) to.insertText = i.insertTextFormat === 2 ? new vscode.SnippetString(text) : text;
  if (i.textEdit) to.range = range(i.textEdit.range);
  to.detail = i.detail;
  to.documentation = prose(i.documentation);
  to.sortText = i.sortText;
  to.filterText = i.filterText;
  to.additionalTextEdits = i.additionalTextEdits?.map(edit);
  return to;
}
function signatures(r) {
  const to = new vscode.SignatureHelp();
  to.activeSignature = r.activeSignature ?? 0;
  to.activeParameter = r.activeParameter ?? 0;
  to.signatures = r.signatures.map(s => {
    const one = new vscode.SignatureInformation(s.label, prose(s.documentation));
    one.parameters = (s.parameters ?? []).map(p => new vscode.ParameterInformation(p.label, prose(p.documentation)));
    if (s.activeParameter != null) one.activeParameter = s.activeParameter;
    return one;
  });
  return to;
}
function changes(r) {
  const to = new vscode.WorkspaceEdit();
  for (const [uri, edits] of Object.entries(r.changes ?? {})) to.set(vscode.Uri.parse(uri), edits.map(edit));
  for (const d of r.documentChanges ?? []) to.set(vscode.Uri.parse(d.textDocument.uri), d.edits.map(edit));
  return to;
}

// One run of the server.
class Client {
  // `ended` is called with the reason when the server ends by itself.
  constructor(program, cwd, log, ended) {
    this.log = log;
    this.last = 0;
    this.waiting = new Map();
    this.rest = Buffer.alloc(0);
    this.items = [];
    this.said = '';
    this.stopping = false;
    this.child = spawn(program, ['lsp'], { cwd });
    this.gone = new Promise(done => {
      this.child.on('error', done);
      this.child.on('close', (code, signal) => done(new Error(this.said || `it ended with ${signal ?? `the exit code ${code}`}`)));
    }).then(why => {
      for (const i of this.items) i.dispose();
      for (const w of this.waiting.values()) w.fail(why);
      if (!this.stopping) ended(why);
    });
    // Writing to a server that is gone is no news: `close` comes as well.
    this.child.stdin.on('error', () => {});
    this.child.stdout.on('data', d => this.read(d));
    this.child.stderr.on('data', d => {
      log.append(d.toString());
      this.said = d.toString().trim().split('\n')[0];
    });
    this.begin().catch(e => log.appendLine(`initialize: ${e.message}`));
  }

  // Lets the server end in good order, for a second at most.
  async stop() {
    this.stopping = true;
    const late = setTimeout(() => this.child.kill(), 1000);
    this.ask('shutdown').then(() => this.tell('exit'), () => {});
    await this.gone;
    clearTimeout(late);
  }

  // ---- Messages ----

  send(message) {
    const text = JSON.stringify({ jsonrpc: '2.0', ...message });
    this.child.stdin.write(`Content-Length: ${Buffer.byteLength(text)}\r\n\r\n${text}`);
  }
  tell(method, params) { this.send({ method, params }); }
  ask(method, params, token) {
    const id = ++this.last;
    return new Promise((done, fail) => {
      this.waiting.set(id, { done, fail });
      token?.onCancellationRequested(() => { if (this.waiting.has(id)) this.tell('$/cancelRequest', { id }); });
      this.send({ id, method, params });
    });
  }
  // The same for what can go wrong without anyone being told: `make` turns the
  // result into what VS Code wants.
  async look(method, params, token, make) {
    try {
      const r = await this.ask(method, params, token);
      return r == null ? undefined : make(r);
    } catch (e) {
      if (!token.isCancellationRequested && !this.stopping) this.log.appendLine(`${method}: ${e.message}`);
    }
  }

  // Messages come in pieces of any size.
  read(data) {
    this.rest = Buffer.concat([this.rest, data]);
    for (;;) {
      const end = this.rest.indexOf('\r\n\r\n');
      if (end < 0) return;
      const size = /content-length: *(\d+)/i.exec(this.rest.toString('latin1', 0, end));
      if (!size) {
        this.said = 'it wrote something that is no message';
        this.child.kill();
        return;
      }
      const from = end + 4;
      const to = from + Number(size[1]);
      if (this.rest.length < to) return;
      const text = this.rest.toString('utf8', from, to);
      this.rest = this.rest.subarray(to);
      try { this.take(JSON.parse(text)); } catch (e) { this.log.appendLine(`${e.message} in ${text.slice(0, 200)}`); }
    }
  }
  take(m) {
    if (m.method && m.id != null) {
      this.send({ id: m.id, error: { code: -32601, message: `this client has no ${m.method}` } });
    } else if (m.method === 'textDocument/publishDiagnostics') {
      this.found?.set(vscode.Uri.parse(m.params.uri), m.params.diagnostics.map(diagnostic));
    } else if (m.method === 'window/logMessage' || m.method === 'window/showMessage') {
      this.log.appendLine(m.params.message);
    } else if (!m.method) {
      const w = this.waiting.get(m.id);
      this.waiting.delete(m.id);
      if (m.error) w?.fail(new Error(m.error.message)); else w?.done(m.result);
    }
  }

  // ---- What it can do ----

  async begin() {
    const docs = ['markdown', 'plaintext'];
    const folders = vscode.workspace.workspaceFolders?.map(f => ({ uri: f.uri.toString(), name: f.name })) ?? null;
    const { capabilities } = await this.ask('initialize', {
      processId: process.pid,
      clientInfo: { name: 'vscode-o5script' },
      rootUri: folders?.[0].uri ?? null,
      workspaceFolders: folders,
      capabilities: {
        general: { positionEncodings: ['utf-16'] },
        workspace: { workspaceEdit: { documentChanges: true } },
        textDocument: {
          synchronization: { didSave: true },
          publishDiagnostics: { relatedInformation: true, tagSupport: { valueSet: [1, 2] } },
          hover: { contentFormat: docs },
          completion: { completionItem: { snippetSupport: true, labelDetailsSupport: true, documentationFormat: docs } },
          signatureHelp: { signatureInformation: { documentationFormat: docs, parameterInformation: { labelOffsetSupport: true }, activeParameterSupport: true } },
          documentSymbol: { hierarchicalDocumentSymbolSupport: true },
          rename: { prepareSupport: true },
        },
      },
    });
    if (this.stopping) return;
    this.tell('initialized', {});
    this.follow();
    this.provide(capabilities);
  }

  // Keeps the server up to date about files that are open, and about those that
  // others change.
  follow() {
    const ours = doc => vscode.languages.match(Files, doc) > 0;
    const id = doc => ({ uri: doc.uri.toString() });
    const open = doc => {
      if (ours(doc)) this.tell('textDocument/didOpen', { textDocument: { ...id(doc), languageId: 'o5s', version: doc.version, text: doc.getText() } });
    };
    this.found = vscode.languages.createDiagnosticCollection('o5s');
    const watcher = vscode.workspace.createFileSystemWatcher('**/*.o5s');
    const changed = type => uri => this.tell('workspace/didChangeWatchedFiles', { changes: [{ uri: uri.toString(), type }] });
    this.items.push(
      this.found,
      watcher,
      watcher.onDidCreate(changed(1)),
      watcher.onDidChange(changed(2)),
      watcher.onDidDelete(changed(3)),
      vscode.workspace.onDidOpenTextDocument(open),
      // Always the whole text: every server has to take that, and it cannot get
      // out of step.
      vscode.workspace.onDidChangeTextDocument(e => {
        if (ours(e.document) && e.contentChanges.length > 0) {
          this.tell('textDocument/didChange', { textDocument: { ...id(e.document), version: e.document.version }, contentChanges: [{ text: e.document.getText() }] });
        }
      }),
      vscode.workspace.onDidSaveTextDocument(doc => { if (ours(doc)) this.tell('textDocument/didSave', { textDocument: id(doc) }); }),
      vscode.workspace.onDidCloseTextDocument(doc => { if (ours(doc)) this.tell('textDocument/didClose', { textDocument: id(doc) }); }),
    );
    vscode.workspace.textDocuments.forEach(open);
  }

  provide(can) {
    const l = vscode.languages;
    const file = doc => ({ textDocument: { uri: doc.uri.toString() } });
    const at = (doc, p) => ({ ...file(doc), position: { line: p.line, character: p.character } });
    const add = item => this.items.push(item);

    if (can.hoverProvider) add(l.registerHoverProvider(Files, {
      provideHover: (doc, p, t) => this.look('textDocument/hover', at(doc, p), t, r => new vscode.Hover(prose(r.contents), r.range && range(r.range))),
    }));
    if (can.definitionProvider) add(l.registerDefinitionProvider(Files, {
      provideDefinition: (doc, p, t) => this.look('textDocument/definition', at(doc, p), t, r => [].concat(r).map(location)),
    }));
    if (can.referencesProvider) add(l.registerReferenceProvider(Files, {
      provideReferences: (doc, p, context, t) => this.look('textDocument/references', { ...at(doc, p), context }, t, r => r.map(location)),
    }));
    if (can.documentSymbolProvider) add(l.registerDocumentSymbolProvider(Files, {
      provideDocumentSymbols: (doc, t) => this.look('textDocument/documentSymbol', file(doc), t, r => r.map(symbol)),
    }));
    if (can.documentFormattingProvider) add(l.registerDocumentFormattingEditProvider(Files, {
      provideDocumentFormattingEdits: (doc, options, t) => this.look('textDocument/formatting', { ...file(doc), options }, t, r => r.map(edit)),
    }));
    if (can.completionProvider) add(l.registerCompletionItemProvider(Files, {
      provideCompletionItems: (doc, p, t) => this.look('textDocument/completion', at(doc, p), t, r => new vscode.CompletionList((r.items ?? r).map(completion), r.isIncomplete ?? false)),
    }, ...can.completionProvider.triggerCharacters ?? []));
    if (can.signatureHelpProvider) add(l.registerSignatureHelpProvider(Files, {
      provideSignatureHelp: (doc, p, t) => this.look('textDocument/signatureHelp', at(doc, p), t, signatures),
    }, ...can.signatureHelpProvider.triggerCharacters ?? []));
    // Whoever renames something wants to know why it does not work.
    if (can.renameProvider) add(l.registerRenameProvider(Files, {
      provideRenameEdits: async (doc, p, newName, t) => changes(await this.ask('textDocument/rename', { ...at(doc, p), newName }, t) ?? {}),
      prepareRename: can.renameProvider.prepareProvider && (async (doc, p, t) => {
        const r = await this.ask('textDocument/prepareRename', at(doc, p), t);
        if (!r) throw new Error('This has no name that could be changed.');
        return r.placeholder == null ? range(r.range ?? r) : { range: range(r.range), placeholder: r.placeholder };
      }),
    }));
  }
}

module.exports = { Client };
