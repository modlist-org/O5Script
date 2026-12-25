// Tests the extension without VS Code: `node test.js`, or `node test.js <o5s>`
// against a real `o5s lsp`. The parts of VS Code that it uses are imitated below,
// and so is a server that sends its answers in awkward pieces.
'use strict';
const assert = require('assert');
const fs = require('fs');
const os = require('os');
const path = require('path');
const Module = require('module');

if (process.argv[2] === '--server') return serve();

// ---- The imitated server ----

function serve() {
  if (process.argv[3] !== 'lsp') return; // `--version`
  const docs = {};
  let rest = Buffer.alloc(0);
  const send = m => {
    const text = Buffer.from(JSON.stringify({ jsonrpc: '2.0', ...m }));
    const all = Buffer.concat([Buffer.from(`Content-Length: ${text.length}\r\n\r\n`), text]);
    // In two pieces, the cut inside of the header or of a character.
    const cut = all.length % 2 ? 7 : all.length - 3;
    process.stdout.write(all.subarray(0, cut));
    process.stdout.write(all.subarray(cut));
  };
  const at = (line, a, b) => ({ start: { line, character: a }, end: { line, character: b } });
  const answers = {
    initialize: () => ({
      capabilities: {
        textDocumentSync: 1, hoverProvider: true, definitionProvider: true, referencesProvider: true, documentSymbolProvider: true,
        documentFormattingProvider: true, renameProvider: { prepareProvider: true },
        completionProvider: { triggerCharacters: ['.'] }, signatureHelpProvider: { triggerCharacters: ['(', ','] },
      },
    }),
    shutdown: () => null,
    'textDocument/hover': p => ({ contents: { kind: 'markdown', value: `한글 ${docs[p.textDocument.uri]}` }, range: at(0, 0, 3) }),
    'textDocument/definition': p => ({ uri: p.textDocument.uri, range: at(1, 0, 3) }),
    'textDocument/references': p => [{ uri: p.textDocument.uri, range: at(1, 0, 3) }],
    'textDocument/documentSymbol': () => [{ name: 'V', kind: 23, range: at(0, 0, 9), selectionRange: at(0, 4, 5), children: [{ name: 'x', kind: 8, range: at(0, 6, 7), selectionRange: at(0, 6, 7) }] }],
    'textDocument/formatting': p => [{ range: at(0, 0, 1), newText: ' '.repeat(p.options.tabSize) }],
    'textDocument/completion': () => ({ isIncomplete: false, items: [{ label: 'out', kind: 3, detail: 'fun(x)', insertText: 'out($1)', insertTextFormat: 2 }, { label: 'put', textEdit: { range: at(0, 3, 4), newText: 'put' } }] }),
    'textDocument/signatureHelp': () => ({ signatures: [{ label: 'f(a, b)', parameters: [{ label: [2, 3] }, { label: [5, 6] }] }], activeParameter: 1 }),
    'textDocument/prepareRename': p => p.position.line === 0 ? at(0, 4, 5) : null,
    'textDocument/rename': p => ({ changes: { [p.textDocument.uri]: [{ range: at(0, 4, 5), newText: p.newName }] } }),
  };
  const take = m => {
    const doc = m.params?.textDocument;
    if (m.method === 'exit') process.exit(0);
    if (m.method === 'textDocument/didOpen' || m.method === 'textDocument/didChange') {
      docs[doc.uri] = doc.text ?? m.params.contentChanges[0].text;
      // A question in between: the client has to say that it does not know it.
      send({ id: 'q', method: 'workspace/configuration', params: {} });
      if (docs[doc.uri] === 'crash') { process.stderr.write('o5s: something broke\n'); process.exit(3); }
      send({ method: 'textDocument/publishDiagnostics', params: { uri: doc.uri, diagnostics: docs[doc.uri].includes('cuont') ? [{ range: at(0, 0, 5), severity: 1, message: 'there is no `cuont`', relatedInformation: [{ location: { uri: doc.uri, range: at(1, 0, 1) }, message: 'here' }] }] : [] } });
    } else if (m.id === 'q') {
      assert.strictEqual(m.error.code, -32601);
    } else if (m.id != null) {
      const f = answers[m.method];
      if (docs[doc?.uri] === 'slow') return;
      send(f && docs[doc?.uri] !== 'bad' ? { id: m.id, result: f(m.params) } : { id: m.id, error: { code: -32600, message: 'not now' } });
    }
  };
  process.stdin.on('data', d => {
    rest = Buffer.concat([rest, d]);
    for (;;) {
      const end = rest.indexOf('\r\n\r\n');
      if (end < 0) return;
      const to = end + 4 + Number(/Content-Length: (\d+)/.exec(rest.toString())[1]);
      if (rest.length < to) return;
      const text = rest.toString('utf8', end + 4, to);
      rest = rest.subarray(to);
      take(JSON.parse(text));
    }
  });
}

// ---- The imitated VS Code ----

class Event {
  constructor() { this.all = new Set(); this.on = f => { this.all.add(f); return { dispose: () => this.all.delete(f) }; }; }
  fire(x) { for (const f of [...this.all]) f(x); }
}
const record = (...names) => class { constructor(...args) { names.forEach((n, i) => { this[n] = args[i]; }); } };
class Uri {
  constructor(p) { this.scheme = 'file'; this.fsPath = p; }
  toString() { return `file://${encodeURI(this.fsPath)}`; }
  static parse(s) { return new Uri(decodeURI(s.slice(7))); }
}
class Range { constructor(a, b) { this.start = a; this.end = b; } }
class DocumentSymbol {
  constructor(name, detail, kind, range, selectionRange) {
    if (!name || range.start.line > selectionRange.start.line || range.end.line < selectionRange.end.line) throw new Error('selectionRange must be contained in fullRange');
    Object.assign(this, { name, detail, kind, range, selectionRange });
  }
}
class MarkdownString {
  constructor() { this.value = ''; }
  appendText(s) { this.value += s; return this; }
  appendMarkdown(s) { this.value += s; return this; }
}
class WorkspaceEdit { constructor() { this.all = {}; } set(uri, edits) { this.all[uri] = edits; } }

const on = { open: new Event(), change: new Event(), save: new Event(), close: new Event(), config: new Event(), changed: new Event(), trust: new Event() };
const providers = {};
const commands = {};
const shown = [];
const tasks = [];
let found = {};
let settings;
const register = name => (_, provider, ...triggers) => { providers[name] = { ...provider, triggers }; return { dispose: () => { delete providers[name]; } }; };
const vscode = {
  Uri, Range, DocumentSymbol, MarkdownString, WorkspaceEdit,
  Position: record('line', 'character'), Location: record('uri', 'range'), TextEdit: record('range', 'newText'), Hover: record('contents', 'range'),
  Diagnostic: record('range', 'message', 'severity'), DiagnosticRelatedInformation: record('location', 'message'),
  CompletionItem: record('label', 'kind'), CompletionList: record('items', 'isIncomplete'), SnippetString: record('value'),
  SignatureHelp: record(), SignatureInformation: record('label', 'documentation'), ParameterInformation: record('label', 'documentation'),
  Task: record('definition', 'scope', 'name', 'source', 'execution'), ProcessExecution: record('process', 'args', 'options'), TaskScope: { Workspace: 2 },
  window: {
    createOutputChannel: () => ({ text: '', append(s) { this.text += s; }, appendLine(s) { this.text += `${s}\n`; }, dispose() {} }),
    showErrorMessage: async (text, ...buttons) => { shown.push(text); return vscode.press && buttons[0]; },
    showInformationMessage: async text => { shown.push(text); },
  },
  commands: { registerCommand: (n, f) => { commands[n] = f; return { dispose() {} }; }, executeCommand: async (...a) => { shown.push(a.join(' ')); } },
  tasks: { executeTask: async t => { tasks.push(t); } },
  workspace: {
    textDocuments: [], workspaceFolders: undefined, isTrusted: false,
    getConfiguration: () => ({ get: () => settings }), getWorkspaceFolder: () => undefined,
    createFileSystemWatcher: () => ({ onDidCreate: on.changed.on, onDidChange: on.changed.on, onDidDelete: on.changed.on, dispose() {} }),
    onDidOpenTextDocument: on.open.on, onDidChangeTextDocument: on.change.on, onDidSaveTextDocument: on.save.on, onDidCloseTextDocument: on.close.on,
    onDidChangeConfiguration: on.config.on, onDidGrantWorkspaceTrust: on.trust.on,
  },
  languages: {
    match: (want, doc) => want.language === doc.languageId && want.scheme === doc.uri.scheme ? 10 : 0,
    createDiagnosticCollection: () => ({ set: (uri, list) => { found[uri] = list; }, dispose: () => { found = {}; } }),
    registerHoverProvider: register('hover'), registerDefinitionProvider: register('definition'), registerReferenceProvider: register('references'),
    registerDocumentSymbolProvider: register('symbols'), registerDocumentFormattingEditProvider: register('format'),
    registerCompletionItemProvider: register('completion'), registerSignatureHelpProvider: register('signature'), registerRenameProvider: register('rename'),
  },
};
const load = Module._load;
Module._load = (name, ...more) => name === 'vscode' ? vscode : load(name, ...more);
const extension = require('./extension.js');

// ---- Tests ----

const until = async (what, f) => {
  for (let i = 0; i < 500; i++) { if (f()) return; await new Promise(r => setTimeout(r, 10)); }
  assert.fail(`still waiting for: ${what}; shown: ${shown.join(' | ')}`);
};
const document = (name, text, languageId = 'o5s') => ({ uri: new Uri(name), languageId, version: 1, text, isDirty: false, getText() { return this.text; }, save: async () => true });
const change = (doc, text) => { doc.text = text; doc.version++; on.change.fire({ document: doc, contentChanges: [{}] }); };
const token = () => { const e = new Event(); return { isCancellationRequested: false, onCancellationRequested: e.on, cancel() { this.isCancellationRequested = true; e.fire(); } }; };
const use = name => { settings = name; on.config.fire({ affectsConfiguration: s => s === 'o5s.path' }); };
const trust = () => { vscode.workspace.isTrusted = true; on.trust.fire(); };
const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'o5s-vscode-'));
const fake = path.join(dir, 'o5s');
fs.writeFileSync(fake, `#!/bin/sh\nprintf x >> "${dir}/runs"\nexec "${process.execPath}" "${__filename}" --server "$@"\n`, { mode: 0o755 });

async function imitated() {
  // Nothing there: one message that says what to do, and no crash.
  settings = 'no-such-o5s';
  vscode.press = true;
  extension.activate({ subscriptions: [] });
  // In a folder that nobody trusts, nothing is even tried.
  await new Promise(r => setTimeout(r, 50));
  assert.strictEqual(shown.length, 0);
  trust();
  await until('the message', () => shown.length === 2);
  assert.match(shown[0], /cannot find `no-such-o5s`.*PATH.*"o5s\.path"/);
  assert.strictEqual(shown[1], 'workbench.action.openSettings o5s.path');
  vscode.press = false;

  const doc = document('/tmp/a b.o5s', 'cuont 한글');
  const other = document('/tmp/x.txt', 'cuont', 'plaintext');
  vscode.workspace.textDocuments = [doc, other];
  vscode.window.activeTextEditor = { document: doc };
  await commands['o5s.run']();
  assert.match(shown[2], /cannot find `no-such-o5s`/);
  assert.strictEqual(tasks.length, 0);

  // With one that works, the setting is enough.
  use(fake);
  await until('diagnostics', () => found[doc.uri]?.length === 1);
  const [d] = found[doc.uri];
  assert.deepStrictEqual([d.message, d.severity, d.range.end.character, d.relatedInformation[0].message], ['there is no `cuont`', 0, 5, 'here']);
  assert.strictEqual(Object.keys(found).length, 1);
  change(doc, 'count 한글');
  await until('no diagnostics', () => found[doc.uri].length === 0);

  const p = new vscode.Position(0, 4);
  const hover = await providers.hover.provideHover(doc, p, token());
  assert.strictEqual(hover.contents.value, '한글 count 한글');
  assert.strictEqual((await providers.definition.provideDefinition(doc, p, token()))[0].uri.fsPath, '/tmp/a b.o5s');
  assert.strictEqual((await providers.references.provideReferences(doc, p, {}, token())).length, 1);
  const [s] = await providers.symbols.provideDocumentSymbols(doc, token());
  assert.deepStrictEqual([s.name, s.kind, s.children[0].name], ['V', 22, 'x']);
  assert.strictEqual((await providers.format.provideDocumentFormattingEdits(doc, { tabSize: 4 }, token()))[0].newText, '    ');
  const list = await providers.completion.provideCompletionItems(doc, p, token());
  assert.deepStrictEqual(list.items.map(i => [i.label, i.kind, i.insertText.value ?? i.insertText, i.range?.start.character]), [['out', 2, 'out($1)', undefined], ['put', 0, 'put', 3]]);
  assert.deepStrictEqual(providers.completion.triggers, ['.']);
  const help = await providers.signature.provideSignatureHelp(doc, p, token());
  assert.deepStrictEqual([help.activeParameter, help.signatures[0].parameters[1].label], [1, [5, 6]]);
  assert.strictEqual((await providers.rename.prepareRename(doc, p, token())).start.character, 4);
  await assert.rejects(providers.rename.prepareRename(doc, new vscode.Position(3, 0), token()), /no name/);
  assert.strictEqual((await providers.rename.provideRenameEdits(doc, p, 'z', token())).all[doc.uri][0].newText, 'z');

  // An error of the server is an empty answer, except for a new name.
  change(doc, 'bad');
  assert.strictEqual(await providers.hover.provideHover(doc, p, token()), undefined);
  await assert.rejects(providers.rename.provideRenameEdits(doc, p, 'z', token()), /not now/);

  // Tasks get the file as it is, spaces and all.
  await commands['o5s.test']();
  assert.deepStrictEqual([tasks[0].execution.process, tasks[0].execution.args], [fake, ['test', '/tmp/a b.o5s']]);
  vscode.window.activeTextEditor = { document: other };
  await commands['o5s.run']();
  assert.strictEqual(tasks.length, 1);

  // What still waits for a server that dies gets an answer too.
  shown.length = 0;
  change(doc, 'slow');
  const never = providers.hover.provideHover(doc, p, token());
  vscode.press = true;
  change(doc, 'crash');
  assert.strictEqual(await never, undefined);
  await until('the message', () => shown.length === 1);
  assert.match(shown[0], /gone: o5s: something broke/);
  vscode.press = false;
  // The new one gets the open file, and breaks again; nobody asks for a third.
  await until('the second message', () => shown.length === 2);
  assert.deepStrictEqual([Object.keys(providers), Object.keys(found)], [[], []]);

  // Two changes at once leave one server.
  doc.text = 'count';
  use(fake);
  await until('the server', () => providers.hover);
  const runs = () => fs.readFileSync(path.join(dir, 'runs'), 'utf8').length;
  const before = runs();
  use(fake);
  use(fake);
  await until('the old one to go', () => !providers.hover);
  await until('the new one', () => providers.hover);
  await new Promise(r => setTimeout(r, 200));
  assert.strictEqual(runs(), before + 1);

  // Something that starts, but is no language server.
  shown.length = 0;
  use('/bin/echo');
  await until('the message', () => shown.length === 1);
  assert.match(shown[0], /the language server is gone/);

  doc.text = 'count';
  use(fake);
  await until('the server', () => providers.hover);
  await extension.deactivate();
  assert.deepStrictEqual([shown.length, Object.keys(providers)], [1, []]);
}

async function real(o5s) {
  const name = path.join(dir, 'main.o5s');
  const good = 'con Io = @("std.io");\n// Twice as much.\nfun twice(n: int): int => n * 2;\nlet count = twice(4);\nIo.out("한글 {count}");\n';
  const doc = document(name, good.replace('{count}', '{cuont}'));
  fs.writeFileSync(name, doc.text);
  settings = path.resolve(o5s);
  vscode.workspace.workspaceFolders = [{ uri: new Uri(dir), name: 'test' }];
  vscode.workspace.textDocuments = [doc];
  extension.activate({ subscriptions: [] });
  trust();
  await until('diagnostics', () => found[doc.uri]?.length === 1);
  const [d] = found[doc.uri];
  assert.match(d.message, /cuont/);
  assert.deepStrictEqual([d.severity, d.range.start.line, d.range.start.character], [0, 4, 12]);
  change(doc, good);
  await until('no diagnostics', () => found[doc.uri].length === 0);
  const p = new vscode.Position(3, 14);
  const seen = {};
  if (providers.hover) seen.hover = (await providers.hover.provideHover(doc, p, token()))?.contents.value;
  if (providers.definition) seen.definition = (await providers.definition.provideDefinition(doc, p, token()))?.[0].range.start;
  if (providers.references) seen.references = (await providers.references.provideReferences(doc, p, { includeDeclaration: true }, token()))?.length;
  if (providers.symbols) seen.symbols = (await providers.symbols.provideDocumentSymbols(doc, token()))?.map(s => s.name);
  if (providers.rename) seen.rename = (await providers.rename.provideRenameEdits(doc, p, 'double', token())).all[doc.uri]?.length;
  if (providers.signature) seen.signature = (await providers.signature.provideSignatureHelp(doc, new vscode.Position(3, 18), token()))?.signatures[0].label;
  change(doc, good.replace('Io.out(', 'Io.'));
  if (providers.completion) seen.completion = (await providers.completion.provideCompletionItems(doc, new vscode.Position(4, 3), token()))?.items.length;
  change(doc, good.replace('n * 2', 'n*2'));
  if (providers.format) seen.format = (await providers.format.provideDocumentFormattingEdits(doc, { tabSize: 4, insertSpaces: true }, token()))?.length;
  console.log(seen);
  await extension.deactivate();
}

(process.argv[2] ? real(process.argv[2]) : imitated()).then(
  () => { console.log('VS Code extension: all well'); },
  e => { console.error(e); process.exitCode = 1; },
).finally(() => fs.rmSync(dir, { recursive: true })).then(() => process.exit());
