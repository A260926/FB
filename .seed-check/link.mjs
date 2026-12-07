import { existsSync, lstatSync, readlinkSync, symlinkSync } from 'node:fs';
const target = '.seed-check/node_modules';
if (existsSync('node_modules')) {
  if (!lstatSync('node_modules').isSymbolicLink() || readlinkSync('node_modules') !== target) {
    throw new Error('node_modules already exists; use a fresh restored source directory');
  }
} else {
  symlinkSync(target, 'node_modules', 'dir');
}
console.log('UPSTREAM_UNIT_DEPENDENCIES_LINKED');
