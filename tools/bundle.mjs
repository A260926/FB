import fs from 'node:fs';
import path from 'node:path';
import babel from '../vendor/babel/standalone.cjs';

// Match upstream's Babel + concat module order. This old source relies on
// Babel's ES2015 block-scoping transform (including hoisted local variables).
export function bundle(root) {
  const read = name => fs.readFileSync(path.join(root, 'src/js', name + '.js'), 'utf8');
  const units = ['utils', 'tether', 'constraint', 'abutment', 'shift'].map(name =>
    babel.transform(read(name), {sourceType:'script', plugins:['transform-block-scoping']}).code);
  return 'window.Tether=(function(){\n' + units.join('\n') + '\nreturn Tether;})();\n';
}
