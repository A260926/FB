// 静态一致性检查：index.html 中存在 app.js 引用的全部元素 id；
// 并核对 materials/examples.json 与内置材料的关键参考值。
// 用法：node tools/check-app.mjs
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import assert from 'node:assert/strict';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const html = await readFile(path.join(root, 'index.html'), 'utf8');
const app = await readFile(path.join(root, 'src/app.js'), 'utf8');

const htmlIds = new Set([...html.matchAll(/id="([a-zA-Z0-9_-]+)"/g)].map((m) => m[1]));
// app.js 模板字符串里动态生成的 id（渲染后再用 $('id') 取到）也算已定义。
const dynamicIds = new Set([...app.matchAll(/id="([a-zA-Z0-9_-]+)"/g)].map((m) => m[1]));
const refIds = new Set();
for (const m of app.matchAll(/\$\('([a-zA-Z0-9_-]+)'\)/g)) refIds.add(m[1]);
for (const m of app.matchAll(/getElementById\('([^']+)'\)/g)) refIds.add(m[1]);
const missing = [...refIds].filter((id) => !htmlIds.has(id) && !dynamicIds.has(id));
assert.equal(missing.length, 0, `app.js 引用了既不在 index.html 也不在模板中的 id：${missing.join(', ')}`);
console.log(`DOM_IDS_OK ${refIds.size} 个被引用 id 均可解析（静态 ${htmlIds.size} 个 + 动态模板）`);

const examples = JSON.parse(await readFile(path.join(root, 'materials/examples.json'), 'utf8'));
assert.equal(examples.examples.length, 3);
const byId = new Map(examples.examples.map((e) => [e.id, e]));
assert.equal(byId.get('shared').computed.values.p_shared_f, 18);
assert.equal(byId.get('shared').computed.adjoints.p_shared_x, 12);
assert.ok(Math.abs(byId.get('dual').computed.adjoints.p_dual_x - (2 * Math.E + 6)) < 1e-9);
const pw = byId.get('piecewise');
assert.equal(pw.computed.tieEvents.length, 1);
assert.equal(pw.computed.adjoints.p_pw_x, 0.5);
const pwDiff = pw.diffChecks.find((d) => d.input === 'x');
assert.equal(pwDiff.status, 'skip');
console.log('MATERIALS_EXAMPLES_OK shared/dual/piecewise 参考值与差分跳过标记一致');
console.log('CHECK_APP_OK');
