import {readdir, readFile, writeFile, mkdir, rm} from 'node:fs/promises';
await rm('.task-build', {recursive:true, force:true});
await mkdir('.task-build', {recursive:true});
await writeFile('.task-build/package.json', '{"type":"module"}\n');
for (const name of await readdir('src/js')) {
  if (!name.endsWith('.js') || name.endsWith('.spec.js')) continue;
  const original = await readFile(`src/js/${name}`, 'utf8');
  const source = original.replace(/from (['"])(\.\.?\/[^'"]+)\1/g, (_,q,p) => `from ${q}${p.endsWith('.js') ? p : p+'.js'}${q}`);
  await writeFile(`.task-build/${name}`, source);
}
