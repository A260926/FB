import { readFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const source = readFileSync(path.join(root, 'ui.js'), 'utf8');

const checks = [];

function check(name, test) {
  try {
    test();
    checks.push({ name, ok: true });
  } catch (error) {
    checks.push({ name, ok: false, error: error.message });
  }
}

check('ui.js has no import of network/model APIs', () => {
  if (/fetch\(/g.test(source) && !/fetch\('\.\/data\/savi\.json'\)/.test(source) && !/fetch\('./.test(source)) {
    throw new Error('unexpected fetch');
  }
  if (/https?:\/\//.test(source)) throw new Error('external URL found');
  if (/import\s+.*from\s+['"]https?:/.test(source)) throw new Error('remote import found');
});

check('ui.js imports only local project modules', () => {
  const imports = [...source.matchAll(/import\s+[^;]+from\s+['"]([^'"]+)['"]/g)].map((m) => m[1]);
  const allowed = new Set(['./src/engine.js', './src/editor.js']);
  if (imports.length === 0 || imports.some((path) => !allowed.has(path))) {
    throw new Error(`unexpected imports: ${imports.join(', ')}`);
  }
});

check('data files are valid JSON with expected shape', () => {
  const data = JSON.parse(readFileSync(path.join(root, 'data/savi.json'), 'utf8'));
  if (!Array.isArray(data.roots) || !Array.isArray(data.prefixes) || !Array.isArray(data.suffixes)) {
    throw new Error('dictionary arrays missing');
  }
  if (!Array.isArray(data.rules) || data.rules.length === 0) throw new Error('rules missing');
  if (data.maxAffixes !== 3) throw new Error('maxAffixes should be 3');
  for (const entry of [...data.roots, ...data.prefixes, ...data.suffixes]) {
    if (!entry.id || !entry.form) throw new Error(`bad entry ${JSON.stringify(entry)}`);
    for (const ch of Array.from(entry.form)) {
      if (!data.alphabet.includes(ch)) throw new Error(`character ${ch} outside alphabet in ${entry.id}`);
    }
  }
  for (const rule of data.rules) {
    if (!rule.id || !rule.find || !rule.replace) throw new Error(`bad rule ${JSON.stringify(rule)}`);
  }
});

check('index.html loads ui.js as a module and has no external resources', () => {
  const html = readFileSync(path.join(root, 'index.html'), 'utf8');
  if (!html.includes('<script type="module" src="./ui.js"></script>')) throw new Error('ui.js module script missing');
  if (/https?:\/\//.test(html)) throw new Error('external resource in html');
  const scriptSrcs = [...html.matchAll(/<script[^>]+src="([^"]+)"/g)].map((m) => m[1]);
  if (scriptSrcs.some((s) => !s.startsWith('./'))) throw new Error('non-local script');
});

check('CSS is self-contained', () => {
  const css = readFileSync(path.join(root, 'styles.css'), 'utf8');
  if (/@import/.test(css)) throw new Error('css import found');
  if (/url\(https?:/.test(css)) throw new Error('remote css url found');
});

check('all element ids referenced through el() exist in index.html', () => {
  const html = readFileSync(path.join(root, 'index.html'), 'utf8');
  const ids = [...new Set([...source.matchAll(/el\('([a-zA-Z0-9_-]+)'\)/g)].map((m) => m[1]))];
  const missing = ids.filter((id) => !new RegExp(`id="${id}"`).test(html));
  if (missing.length) throw new Error(`missing ids: ${missing.join(', ')}`);
});

for (const c of checks) console.log(`${c.ok ? 'OK ' : 'FAIL'} ${c.name}${c.error ? ` — ${c.error}` : ''}`);
if (checks.some((c) => !c.ok)) process.exit(1);
console.log('STATIC_UI_OK');
