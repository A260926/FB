/* 静态检查：ui.js 引用的每个元素 id 都必须出现在 shell.html 中。 */
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const [ui, shell] = await Promise.all([
  readFile(path.join(root, 'src/ui.js'), 'utf8'),
  readFile(path.join(root, 'src/shell.html'), 'utf8'),
]);
const referenced = [...new Set([...ui.matchAll(/\$\('([A-Za-z0-9_-]+)'\)/g)].map((m) => m[1]))];
const defined = new Set([...shell.matchAll(/id="([A-Za-z0-9_-]+)"/g)].map((m) => m[1]));
const missing = referenced.filter((id) => !defined.has(id));
if (missing.length) {
  console.error('ui.js 引用了 shell.html 中不存在的 id：', missing.join(', '));
  process.exitCode = 1;
} else {
  console.log(`UI id check OK：引用 ${referenced.length} 个 id，全部存在`);
}
