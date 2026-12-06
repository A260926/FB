// Replaces only the paste extension IIFE inside the committed dist bundle, so every other
// module in dist/js/medium-editor.js stays byte-identical to the original build.
const fs = require('fs');
const path = require('path');
const { execFileSync } = require('child_process');

const root = path.resolve(__dirname, '..');
const distPath = path.join(root, 'dist/js/medium-editor.js');
const original = execFileSync('git', ['show', 'HEAD:dist/js/medium-editor.js'], { cwd: root, encoding: 'utf8' });
const replacement = fs.readFileSync(path.join(root, 'src/js/extensions/paste.js'), 'utf8');

const startMarker = '(function () {\n    \'use strict\';\n\n    /* Helpers and internal variables that don\'t need to be members of actual paste handler */';
const endMarker = 'MediumEditor.extensions.paste = PasteHandler;\n}());';

const start = original.indexOf(startMarker);
const end = original.indexOf(endMarker);
if (start === -1 || end === -1 || end < start) {
    throw new Error('paste IIFE markers not found in original dist');
}
const endIndex = end + endMarker.length;
const normalizedReplacement = replacement.replace(/\n+$/, '');
const rebuilt = original.slice(0, start) + normalizedReplacement + original.slice(endIndex);
fs.writeFileSync(distPath, rebuilt);
console.log('paste IIFE replaced in dist: removed', endIndex - start, 'bytes, added', replacement.length, 'bytes');
