const path = require('node:path');
const { execFileSync } = require('node:child_process');
const root = path.resolve(__dirname, '..');
execFileSync(process.execPath, [
  path.join(__dirname, 'node_modules/typescript/bin/tsc'),
  '-p', 'tsconfig.json', '--module', 'commonjs',
  '--outDir', 'task_support/build', '--sourceMap', 'false',
  '--baseUrl', 'task_support/node_modules',
], { cwd: root, stdio: 'inherit' });
