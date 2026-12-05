// tests/wiring.test.mjs — 静态接线检查：页面 id、资源路径、示例引用一致（无浏览器环境下的接线保障）。
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile, access } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';

const root = path.join(path.dirname(fileURLToPath(import.meta.url)), '..');
const appDir = path.join(root, 'app');

test('app.mjs 引用的所有 #id 都存在于 index.html，且页面脚本/样式路径有效', async () => {
  const html = await readFile(path.join(appDir, 'index.html'), 'utf8');
  const appJs = await readFile(path.join(appDir, 'js', 'app.mjs'), 'utf8');

  const htmlIds = new Set([...html.matchAll(/id="([^"]+)"/g)].map((m) => m[1]));
  const referencedIds = new Set([...appJs.matchAll(/\$\('#([A-Za-z0-9]+)'\)/g)].map((m) => m[1]));
  assert.ok(referencedIds.size >= 10, '应当引用一批控件 id');
  for (const id of referencedIds) {
    assert.ok(htmlIds.has(id), `app.mjs 引用的 #${id} 必须在 index.html 中存在`);
  }

  for (const attr of ['js/app.mjs', 'styles.css']) {
    const ok = html.includes(`"${attr}"`) || html.includes(`'${attr}'`);
    assert.ok(ok, `index.html 必须引用 ${attr}`);
    await access(path.join(appDir, attr));
  }
});

test('app.mjs 载入的示例文件真实存在且是合法讲解', async () => {
  const appJs = await readFile(path.join(appDir, 'js', 'app.mjs'), 'utf8');
  const fetched = [...new Set([...appJs.matchAll(/loadExample\('([^']+\.json)'\)/g)].map((m) => m[1]))];
  assert.deepEqual(fetched.sort(), ['single-loop.json', 'two-rope.json']);
  assert.ok(appJs.includes('fetch(`examples/${name}`)'), '示例应通过 examples/ 相对路径读取');
  for (const name of fetched) {
    const lesson = JSON.parse(await readFile(path.join(appDir, 'examples', name), 'utf8'));
    assert.equal(lesson.format, 'knot-lesson/v1');
    assert.ok(Array.isArray(lesson.steps) && lesson.steps.length > 0);
  }
});

test('serve.mjs 的 MIME 表覆盖页面用到的全部扩展名', async () => {
  const serve = await readFile(path.join(root, 'tools', 'serve.mjs'), 'utf8');
  for (const ext of ['.html', '.js', '.mjs', '.css', '.json']) {
    assert.ok(serve.includes(`'${ext}'`), `服务器需要支持 ${ext} 的 MIME`);
  }
});
