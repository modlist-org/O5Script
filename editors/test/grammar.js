// The scopes of the VS Code grammar against the tokens of the real lexer:
// node grammar.js <what tokens.o5s wrote>
'use strict';
const fs = require('fs');
const path = require('path');
const textmate = require('vscode-textmate');
const oniguruma = require('vscode-oniguruma');

const File = path.join(__dirname, '../vscode/syntaxes/o5s.tmLanguage.json');
// Each kind of word has a scope that no other kind has, since that is what themes give colours to.
const Wants = {
  control: /^keyword\.control\./,
  declaration: /^storage\.type\./,
  at: /^entity\.name\.function\.decorator\./,
  own: /^(punctuation\.definition\.variable|variable\.other\.property)\.self\./,
  own_call: /^(punctuation\.definition\.variable|entity\.name\.function)\.self\./,
  label: /^entity\.name\.label\./,
  slf: /^variable\.language\.self\./,
  bool: /^constant\.language\.boolean\./,
  nul: /^constant\.language\.null\./,
  basic: /^support\.type\.primitive\./,
  loose: /^support\.type\.loose\./,
  type: /^entity\.name\.type\./,
  variant: /^variable\.other\.enummember\./,
  type_variant: /^(entity\.name\.type|variable\.other\.enummember)\./,
  function: /^entity\.name\.function\.o5s$/,
  operator: /^entity\.name\.function\.operator\./,
  call: /^entity\.name\.function\.(call|member)\./,
  field: /^variable\.other\.property\.o5s$/,
  // `x: 1`, which may be a field, a parameter or a key.
  name: /^(variable\.other\.property\.o5s|support\.type\..*|entity\.name\.type\..*|)$/,
  plain: /^$/,
  number: /^constant\.numeric\./,
  char: /^string\.quoted\.single\./,
  str: /^string\.quoted\.double\./,
  raw: /^string\.quoted\.other\./,
  format: /^constant\.other\.placeholder\./,
  same: /^keyword\.operator\.identity\./,
  maybe: /^keyword\.operator\.optional\./,
  arrow: /^keyword\.operator\.arrow\./,
  range: /^keyword\.operator\.range\./,
  sign: /^(keyword\.operator\.o5s$|punctuation\.(accessor|separator|terminator|section)\.)/,
  comment: /^comment\./,
};

// The scope that decides about a character: the string or comment around it, or
// else the innermost one. What is inserted into a string starts anew.
function scope(all) {
  const from = all.findLastIndex(s => s.startsWith('meta.embedded.'));
  const list = all.slice(from + 1).filter(s => !/^(source|meta)\./.test(s));
  return list.find(s => /^(string|comment)\./.test(s)) ?? list.at(-1) ?? '';
}

// The colours that the extension brings along are for scopes that there are.
function unknown() {
  const all = require('../vscode/package.json').contributes.configurationDefaults['editor.tokenColorCustomizations'];
  const text = fs.readFileSync(File, 'utf8');
  return [...all.textMateRules, ...all['[*Light*]'].textMateRules].flatMap(r => r.scope).filter(s => !text.includes(`"${s}"`));
}

async function main() {
  await oniguruma.loadWASM(fs.readFileSync(path.join(path.dirname(require.resolve('vscode-oniguruma')), 'onig.wasm')).buffer);
  const registry = new textmate.Registry({
    onigLib: Promise.resolve({ createOnigScanner: p => new oniguruma.OnigScanner(p), createOnigString: s => new oniguruma.OnigString(s) }),
    loadGrammar: async () => textmate.parseRawGrammar(fs.readFileSync(File, 'utf8'), File),
  });
  const grammar = await registry.loadGrammar('source.o5s');
  let bad = 0;
  let total = 0;
  for (const s of unknown()) {
    bad++;
    console.log(`package.json: the grammar has no "${s}"`);
  }
  for (const part of fs.readFileSync(process.argv[2], 'utf8').split(/^# /m).slice(1)) {
    const [file, ...rows] = part.trimEnd().split('\n');
    const bytes = fs.readFileSync(file);
    // The scope of every byte, since the lexer counts those.
    const scopes = [];
    let state = textmate.INITIAL;
    for (const line of bytes.toString().split('\n')) {
      const r = grammar.tokenizeLine(line, state);
      state = r.ruleStack;
      for (const t of r.tokens) {
        const n = Buffer.byteLength(line.slice(t.startIndex, t.endIndex));
        for (let i = 0; i < n; i++) scopes.push(scope(t.scopes));
      }
      scopes.push(null); // the end of the line
    }
    const check = (from, to, kind) => {
      total++;
      for (let i = from; i < to; i++) {
        if (scopes[i] === null || bytes[i] === 32 && !scopes[i] || Wants[kind].test(scopes[i])) continue;
        const above = bytes.toString('utf8', 0, i).split('\n');
        if (++bad <= 40) console.log(`${file}:${above.length}:${above.at(-1).length + 1}: ${kind} is "${scopes[i]}": ${bytes.toString('utf8', from, to).slice(0, 60)}`);
        return;
      }
    };
    // What is between two tokens is a comment, or belongs to a format.
    let last = 0;
    for (const row of rows) {
      const [from, to, kind] = row.split(' ');
      if (bytes.toString('utf8', last, from).trim()) check(last, +from, 'comment');
      check(+from, +to, kind);
      last = +to;
    }
    if (bytes.toString('utf8', last).trim()) check(last, bytes.length, 'comment');
  }
  console.log(`VS Code grammar: ${total} tokens, ${bad} wrong`);
  process.exitCode = bad > 0 ? 1 : 0;
}
main();
