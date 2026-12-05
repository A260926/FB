/**
 * 纯 Node 的 DOM 标识一致性检查（不启动浏览器）：
 * 确认 app.js 引用的每个静态 #id 都存在于 index.html，且没有重复 id。
 *
 * 运行：node tools/check-dom-ids.mjs
 */

import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const html = await readFile(path.join(root, 'index.html'), 'utf8');
const app = await readFile(path.join(root, 'src/app.js'), 'utf8');

const htmlIds = [...html.matchAll(/id="([^"]+)"/g)].map((match) => match[1]);
const duplicates = htmlIds.filter((id, index) => htmlIds.indexOf(id) !== index);
const referenced = [...app.matchAll(/\$\('#([^']+)'\)/g)].map((match) => match[1]);
const missing = referenced.filter((id) => !htmlIds.includes(id));

if (duplicates.length) {
  console.error('重复的 HTML id:', duplicates.join(', '));
  process.exitCode = 1;
}
if (missing.length) {
  console.error('app.js 引用了不存在的 id:', missing.join(', '));
  process.exitCode = 1;
}
if (!duplicates.length && !missing.length) {
  console.log(`DOM_IDS_OK html=${htmlIds.length} referenced=${referenced.length}`);
}
