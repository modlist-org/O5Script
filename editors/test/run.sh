#!/bin/sh
# Compares what the grammars for VS Code and Vim make of every `.o5s` file here
# with the real lexer, Vim's indentation with `o5s fmt`, and tests the extension.
# The VS Code grammar needs two packages, anywhere but in this repository:
#
#   npm install --prefix /some/dir vscode-textmate vscode-oniguruma
#   NODE_PATH=/some/dir/node_modules editors/test/run.sh
cd "$(dirname "$0")/../.." || exit 1
o5s=${1:-bin/o5s}
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
bad=0

find bench compiler editors examples std tests -name '*.o5s' -exec "$o5s" run editors/test/tokens.o5s {} + > "$tmp/tokens" || exit 1
if node -e 'require("vscode-textmate"), require("vscode-oniguruma")' 2> /dev/null; then
    node editors/test/grammar.js "$tmp/tokens" || bad=1
else
    echo "VS Code grammar: not tested, see above"
fi
vim -es -u NONE -i NONE -N --cmd "set rtp^=$PWD/editors/vim" -S editors/test/vim.vim -- "$tmp/tokens" "$tmp/vim" || bad=1
cat "$tmp/vim"
node editors/vscode/test.js || bad=1
exit $bad
