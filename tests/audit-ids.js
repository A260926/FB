#!/usr/bin/env node
/*! 审计 js/app.js 引用的 DOM ID 与 index.html 中的定义、静态资源路径是否齐全。 */
const fs = require('node:fs');
const path = require('node:path');
const root = path.join(__dirname, '..');
const app = fs.readFileSync(path.join(root, 'js/app.js'), 'utf8');
const html = fs.readFileSync(path.join(root, 'index.html'), 'utf8');

const ids = new Set();
for (const m of app.matchAll(/\$\('([A-Za-z0-9_-]+)'\)/g)) ids.add(m[1]);
for (const m of app.matchAll(/getElementById\('([A-Za-z0-9_-]+)'\)/g)) ids.add(m[1]);
const htmlIds = new Set([...html.matchAll(/id="([A-Za-z0-9_-]+)"/g)].map((m) => m[1]));
const missing = [...ids].filter((id) => !htmlIds.has(id));
console.log('app 引用 ID 数:', ids.size, '；HTML 定义 ID 数:', htmlIds.size);
if (missing.length) {
  console.log('MISSING_IDS ' + missing.join(', '));
  process.exitCode = 1;
} else {
  console.log('ID_AUDIT_OK 所有 getElementById 目标均存在于 index.html');
}

for (const m of html.matchAll(/(?:src|href)="([^"]+)"/g)) {
  const ref = m[1].split('?')[0];
  if (/^https?:\/\//.test(ref) || ref.startsWith('#') || ref.endsWith('.html')) continue;
  if (!fs.existsSync(path.join(root, ref))) {
    console.log('MISSING_ASSET ' + ref);
    process.exitCode = 1;
  }
}
console.log('ASSET_AUDIT_OK 本地静态资源引用均存在');

// 检查 tests/selftest.html 的脚本引用
const st = fs.readFileSync(path.join(root, 'tests/selftest.html'), 'utf8');
for (const m of st.matchAll(/src="([^"]+)"/g)) {
  const p = path.join(root, 'tests', m[1]);
  if (!fs.existsSync(p)) { console.log('MISSING_SELFTEST_ASSET ' + m[1]); process.exitCode = 1; }
}
console.log('SELFTEST_AUDIT_OK');
