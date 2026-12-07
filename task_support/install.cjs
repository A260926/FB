'use strict';
const fs = require('node:fs');
const path = require('node:path');
const root = path.resolve(__dirname, '..');
for (const name of ['asap', 'a-sync-waterfall']) {
  const source = path.join(root, 'runtime_modules', name);
  const dest = path.join(root, 'node_modules', name);
  if (!fs.existsSync(path.join(source, 'package.json'))) throw new Error('missing offline dependency: '+name);
  fs.rmSync(dest, {recursive:true, force:true});
  fs.cpSync(source, dest, {recursive:true});
}
const nj = require(path.join(root, 'index.js'));
if (typeof nj.Environment !== 'function') throw new Error('production entry unavailable');
console.log('INSTALL_OK offline asap=2.0.6 a-sync-waterfall=1.0.1');
