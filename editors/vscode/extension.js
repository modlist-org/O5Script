// Starts the language server, and runs and tests files.
'use strict';
const vscode = require('vscode');
const path = require('path');
const { execFile } = require('child_process');
const { Client } = require('./client.js');

let log;
let client;

// The open folder, unless it is on no disk.
const folder = () => vscode.workspace.workspaceFolders?.find(f => f.uri.scheme === 'file')?.uri.fsPath;

// The `o5s` to use. `bin/o5s` in the settings is meant from the open folder.
function program() {
  const name = vscode.workspace.getConfiguration('o5s').get('path') || 'o5s';
  return folder() && /[\\/]/.test(name) ? path.resolve(folder(), name) : name;
}

// Says that `o5s` did not start, and leads to the setting.
async function missing(why) {
  const what = why.code === 'ENOENT' ? `cannot find \`${program()}\`` : `cannot start \`${program()}\` (${why.message})`;
  const answer = await vscode.window.showErrorMessage(`O5Script: ${what}. Put \`o5s\` on the PATH, or set its place in "o5s.path".`, 'Open Settings');
  if (answer) vscode.commands.executeCommand('workbench.action.openSettings', 'o5s.path');
}

function connect() {
  // A folder can bring an `o5s` of its own, which must not run by itself.
  if (!vscode.workspace.isTrusted) return;
  const began = Date.now();
  client = new Client(program(), folder(), log, async why => {
    client = undefined;
    if (why.syscall) return missing(why);
    log.appendLine(`The language server is gone: ${why.message}`);
    // One that fails right away would do so again.
    if (Date.now() - began > 60000) return connect();
    if (await vscode.window.showErrorMessage(`O5Script: the language server is gone: ${why.message}`, 'Start Again') && !client) connect();
  });
}

// `o5s run` or `o5s test` for the file in front, or for `one`: the test `name` of
// the file `uri`. As a task, no shell has to understand the name of the file, and
// what it printed stays.
async function start(command, one) {
  const front = () => vscode.window.activeTextEditor?.document;
  const same = one && vscode.Uri.parse(one.uri).toString();
  const doc = one ? vscode.workspace.textDocuments.find(d => d.uri.toString() === same) : front();
  if (doc?.languageId !== 'o5s') return vscode.window.showInformationMessage('O5Script: open an `.o5s` file first.');
  if (doc.isDirty && !await doc.save()) return;
  // A new file has a name only now.
  const uri = (one ? doc : front()).uri;
  if (uri.scheme !== 'file') return;
  const file = uri.fsPath;
  const failed = await new Promise(done => execFile(program(), ['--version'], done));
  if (failed) return missing(failed);
  const task = new vscode.Task(
    { type: 'process' },
    vscode.workspace.getWorkspaceFolder(uri) ?? vscode.TaskScope.Workspace,
    `${command} ${one?.name ?? path.basename(file)}`,
    'o5s',
    new vscode.ProcessExecution(program(), [command, file, ...one ? ['-f', one.name] : []], { cwd: path.dirname(file) }),
  );
  task.presentationOptions = { clear: true };
  await vscode.tasks.executeTask(task);
}

function activate(context) {
  log = vscode.window.createOutputChannel('O5Script');
  context.subscriptions.push(
    log,
    vscode.commands.registerCommand('o5s.run', () => start('run')),
    // The line above a test says which one. A button of VS Code brings a `Uri`.
    vscode.commands.registerCommand('o5s.test', (uri, name) => start('test', typeof uri === 'string' && typeof name === 'string' ? { uri, name } : undefined)),
    vscode.workspace.onDidChangeConfiguration(async e => {
      if (!e.affectsConfiguration('o5s.path')) return;
      const old = client;
      client = undefined;
      await old?.stop();
      // Unless another change was faster.
      if (!client) connect();
    }),
    vscode.workspace.onDidGrantWorkspaceTrust(connect),
  );
  connect();
}
const deactivate = () => client?.stop();

module.exports = { activate, deactivate };
