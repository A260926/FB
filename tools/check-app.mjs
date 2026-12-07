// Static consistency checks for the browser app, runnable without a browser.
//
//   node tools/check-app.mjs
//
// Verifies:
//   * every el('id') / document.getElementById('id') used by app.js exists as
//     id="..." in the page template (and no unknown ids are queried);
//   * every static import in app.js resolves to an actual export of the target
//     module;
//   * the page lists exactly the three expected panels;
//   * index.html loads app.js as a module and app.js is syntactically valid.

import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
let failures = 0;
const fail = (m) => { failures++; console.error('FAIL: ' + m); };
const ok = (m) => console.log('ok   ' + m);

const app = await readFile(path.join(root, 'app.js'), 'utf8');
const html = await readFile(path.join(root, 'index.html'), 'utf8');

// --- 1. element ids -------------------------------------------------------
const declaredIds = new Set([...app.matchAll(/id="([^"]+)"/g)].map((m) => m[1]));
const queriedIds = new Set([
  ...app.matchAll(/el\('([^']+)'\)/g),
  ...app.matchAll(/getElementById\('([^']+)'\)/g),
].map((m) => m[1]));

// #app is created outside the template block, on the host page.
declaredIds.add('app');
const missing = [...queriedIds].filter((id) => !declaredIds.has(id));
const unused = [...declaredIds].filter((id) => !queriedIds.has(id) && id !== 'app');
if (missing.length) fail('queried but not declared: ' + missing.join(', '));
else ok(`${queriedIds.size} queried element ids all exist in the template`);
if (unused.length) console.warn('note: declared but not queried: ' + unused.join(', '));

// --- 2. static imports resolve ------------------------------------------
const importRe = /import\s*\{([^}]+)\}\s*from\s*'([^']+)'/g;
for (const m of app.matchAll(importRe)) {
  const names = m[1].split(',').map((s) => s.trim()).filter(Boolean);
  const target = m[2];
  if (!target.startsWith('./src/')) { fail(`app import escapes src/: ${target}`); continue; }
  const modulePath = path.join(root, target.replace(/^\.\//, ''));
  let mod;
  try {
    mod = await import(pathToFileURL(modulePath).href);
  } catch (e) {
    fail(`cannot import ${target}: ${e.message}`);
    continue;
  }
  const missingExports = names.filter((n) => !(n in mod));
  if (missingExports.length) fail(`${target} lacks exports: ${missingExports.join(', ')}`);
  else ok(`${target}: all ${names.length} imported names exported`);
}

// --- 3. page structure ----------------------------------------------------
if (!html.includes('type="module"') || !html.includes('src="app.js"')) fail('index.html does not load app.js as a module');
else ok('index.html loads app.js as a module');
// The panel markup uses data-panel="${p.key}", so read the keys from the
// PANELS array instead of the literal template.
const panelsBlock = app.match(/const PANELS = \[([\s\S]*?)\];/);
if (!panelsBlock) fail('PANELS array not found in app.js');
else {
  const keys = [...panelsBlock[1].matchAll(/key: '([^']+)'/g)].map((m) => m[1]);
  if (keys.length !== 3) fail('expected 3 panels, found ' + keys.length);
  else ok('three panels declared: ' + keys.join(', '));
  for (const key of ['flat', 'normal', 'parallax']) {
    if (!keys.includes(key)) fail('missing panel ' + key);
  }
}
if (!/\$\{PANELS\.map/.test(app)) fail('panel markup is not generated from PANELS');
else ok('panel markup generated from PANELS');
if (!app.includes('封冻') && !app.includes('冻结')) fail('freeze-pixel UI missing');
else ok('freeze-pixel inspector present');
if (!app.includes('解析斜坡')) fail('analytic ramp table missing');
if (!app.includes('台阶自遮挡图')) fail('stair occlusion map missing');

// --- 4. app.js parses -----------------------------------------------------
const { spawnSync } = await import('node:child_process');
const check = spawnSync(process.execPath, ['--check', path.join(root, 'app.js')], { encoding: 'utf8' });
if (check.status !== 0) fail('app.js syntax: ' + check.stderr.split('\n')[0]);
else ok('app.js parses');

if (failures) {
  console.error(`\n${failures} app check(s) failed`);
  process.exit(1);
}
console.log('\nAPP_STATIC_CHECKS_OK');
