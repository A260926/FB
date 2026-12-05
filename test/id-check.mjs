/* 检查 UI 引用的所有 DOM id 都在 app.html 中存在，且事件绑定不会空引用。 */
import { readFileSync } from 'node:fs';

const ui = readFileSync(new URL('../src/ui.js', import.meta.url), 'utf8');
const html = readFileSync(new URL('../app.html', import.meta.url), 'utf8');

const ids = [...new Set([...ui.matchAll(/\$\('([^']+)'\)/g)].map((m) => m[1]))];
const staticIds = [...new Set([...html.matchAll(/id="([^"]+)"/g)].map((m) => m[1]))];
// UI 里动态模板创建的 id（详情面板会按选中的姿态重建）
const dynamicIds = [...new Set([...ui.matchAll(/id="([^"]+)"/g)].map((m) => m[1]))];
const boundIds = [...new Set([...staticIds, ...dynamicIds])];
const missing = ids.filter((id) => !boundIds.includes(id));

console.log('UI 引用 id:', ids.length, '静态 id:', staticIds.length, '含静态+动态:', boundIds.length);
if (missing.length) {
  console.log('缺少:', missing.join(', '));
  process.exit(1);
}
console.log('ID_CHECK_OK');

// 同时确认每个在 bindToolbar 中直接 addEventListener 的 id 都存在
const directBind = [...ui.matchAll(/\$\('([^']+)'\)\.addEventListener/g)].map((m) => m[1]);
const missingBind = [...new Set(directBind)].filter((id) => !boundIds.includes(id));
if (missingBind.length) {
  console.log('绑定缺少:', missingBind.join(', '));
  process.exit(1);
}
console.log('BIND_CHECK_OK');
