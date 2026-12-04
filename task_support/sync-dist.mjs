// Rebuilds dist/js/medium-editor.js by splicing the current paste extension
// source into the otherwise prebuilt bundle. The canonical build is grunt;
// this helper only exists because the task environment ships no node_modules.
import fs from 'node:fs';

const distPath = 'dist/js/medium-editor.js';
const srcPath = 'src/js/extensions/paste.js';

const dist = fs.readFileSync(distPath, 'utf8');
const src = fs.readFileSync(srcPath, 'utf8');

const startMarker = '    var PasteHandler = MediumEditor.Extension.extend({';
const endMarker = '    MediumEditor.extensions.paste = PasteHandler;\n}());';

const distStart = dist.indexOf(startMarker);
const distEnd = dist.indexOf(endMarker);
if (distStart < 0 || distEnd < 0) {
    throw new Error('paste module markers not found in dist bundle');
}

const srcStart = src.indexOf(startMarker);
const srcEnd = src.indexOf(endMarker);
if (srcStart < 0 || srcEnd < 0) {
    throw new Error('paste module markers not found in source file');
}

const next = dist.slice(distEnd + endMarker.length);
const rebuilt = dist.slice(0, distStart) +
    src.slice(srcStart, srcEnd) +
    endMarker +
    next;

new Function(rebuilt); // throws on syntax errors before touching the file
fs.writeFileSync(distPath, rebuilt);
console.log('DIST_SYNCED bytes=' + rebuilt.length);
