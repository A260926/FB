import { existsSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
for (const file of ['test/fragment-ref.test.mjs','examples/fragment-ref.mjs']) {
  if (!existsSync(file)) throw Error(`Missing requested file: ${file}`);
}
for (const args of [['--test','support/baseline.test.mjs','test/fragment-ref.test.mjs'],['examples/fragment-ref.mjs']]) {
  const result = spawnSync(process.execPath,['--loader','./support/loader.mjs',...args],{stdio:'inherit'});
  if (result.error) throw result.error;
  if (result.status !== 0) process.exit(result.status || 1);
}
