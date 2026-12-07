import { readdir, readFile, writeFile, mkdir, rm } from 'node:fs/promises';
import { resolve, relative, dirname, join } from 'node:path';
import { stripTypeScriptTypes } from 'node:module';
const root = resolve(import.meta.dirname, '..');
const output = join(root, '.task-build');
await rm(output, { recursive: true, force: true });
await mkdir(output, { recursive: true });
async function walk(dir) {
  for (const entry of await readdir(dir, { withFileTypes: true })) {
    const path = join(dir, entry.name);
    if (entry.isDirectory()) await walk(path);
    else if (entry.name.endsWith('.ts') && !entry.name.endsWith('.d.ts')) {
      const destination = join(output, relative(join(root, 'src'), path).replace(/\.ts$/, '.js'));
      await mkdir(dirname(destination), { recursive: true });
      await writeFile(destination, stripTypeScriptTypes(await readFile(path, 'utf8'), { mode: 'strip', sourceUrl: path }));
    }
  }
}
await walk(join(root, 'src'));
await writeFile(join(output, 'package.json'), '{"type":"module"}\n');
console.log('BUILD_OK');
