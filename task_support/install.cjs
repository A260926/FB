'use strict';
const fs = require('node:fs');
const path = require('node:path');
const root = path.resolve(__dirname, '..');
const target = path.join(root, 'node_modules');
const runtime = path.join(root, 'runtime_modules');
for (const name of ['hasown', 'object.entries', 'warning']) {
  if (!fs.existsSync(path.join(runtime, name, 'package.json'))) throw new Error('missing vendored module: ' + name);
}
let existing;
try { existing = fs.lstatSync(target); } catch (error) { if (error.code !== 'ENOENT') throw error; }
if (existing) {
  if (!existing.isSymbolicLink() || fs.realpathSync(target) !== fs.realpathSync(runtime)) {
    throw new Error('node_modules must point to the supplied runtime_modules');
  }
} else fs.symlinkSync('runtime_modules', target, 'dir');
console.log('INSTALL_OK: local runtime_modules linked');
