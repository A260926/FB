// 装配一致性测试：模块导入/导出契约、SVG 动作与控制器处理的对应、
// HTML 元素 id 与控制器引用、静态资源存在性、无在线服务依赖。
import { describe, test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile, access } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(here, '..');
const read = (p) => readFile(path.join(root, p), 'utf8');
const exists = (p) => access(path.join(root, p)).then(() => true).catch(() => false);

describe('模块装配契约', () => {
  test('app.mjs 从 engine.mjs 导入的每个名字都真实导出', async () => {
    const engine = await read('js/engine.mjs');
    const app = await read('js/app.mjs');
    const exported = new Set();
    for (const m of engine.matchAll(/export\s+(?:function|const|let|class)\s+([A-Za-z0-9_]+)/g)) exported.add(m[1]);
    for (const m of engine.matchAll(/export\s*\{([^}]+)\}/g)) {
      for (const name of m[1].split(',').map((s) => s.trim().split(/\s+as\s+/).pop()).filter(Boolean)) exported.add(name);
    }
    const importBlock = app.match(/import\s*\{([\s\S]*?)\}\s*from\s*'\.\/engine\.mjs'/)?.[1] ?? '';
    const imported = importBlock.split(',').map((s) => s.trim()).filter(Boolean);
    assert.ok(imported.length >= 15);
    for (const name of imported) {
      assert.ok(exported.has(name), `app.mjs 导入了 engine.mjs 未导出的 ${name}`);
    }
  });

  test('app.mjs 导入的 layout/svg 导出存在', async () => {
    const app = await read('js/app.mjs');
    const layout = await read('js/layout.mjs');
    const svg = await read('js/svg.mjs');
    assert.match(app, /import\s*\{[^}]*computeBoardLayout[^}]*\}\s*from\s*'\.\/layout\.mjs'/);
    assert.match(layout, /export function computeBoardLayout/);
    assert.match(app, /import\s*\{[^}]*renderBoard[^}]*renderMiniStrip[^}]*\}\s*from\s*'\.\/svg\.mjs'/);
    assert.match(svg, /export function renderBoard/);
    assert.match(svg, /export function renderMiniStrip/);
  });

  test('svg.mjs 发出的每个 data-act 都在 app.mjs 中有处理分支', async () => {
    const svg = await read('js/svg.mjs');
    const app = await read('js/app.mjs');
    // 同时匹配 attrs 对象写法 ('data-act': 'x') 与 HTML 属性写法 (data-act="x")
    const acts = new Set([...svg.matchAll(/data-act['"]?\s*[:=]\s*['"]([a-z-]+)['"]/g)].map((m) => m[1]));
    assert.deepEqual([...acts].sort(), ['insert-pause', 'remove-item', 'select-slot', 'toggle-elision'].sort());
    for (const act of acts) {
      assert.ok(app.includes(`act === '${act}'`), `app.mjs 未处理动作 ${act}`);
    }
  });

  test('app.mjs 引用的每个元素 id 都存在于 index.html', async () => {
    const app = await read('js/app.mjs');
    const html = await read('index.html');
    const ids = new Set([...app.matchAll(/\$\('([a-z0-9-]+)'\)/g)].map((m) => m[1]));
    const htmlIds = new Set([...html.matchAll(/id="([a-z0-9-]+)"/g)].map((m) => m[1]));
    const missing = [...ids].filter((id) => !htmlIds.has(id));
    assert.deepEqual(missing, [], `缺失元素 id：${missing.join(', ')}`);
  });

  test('index.html 挂载样式与模块脚本，且文件存在', async () => {
    const html = await read('index.html');
    assert.match(html, /<link[^>]+href="styles\.css"/);
    assert.match(html, /<script[^>]+src="js\/app\.mjs"[^>]*><\/script>/);
    assert.equal(await exists('styles.css'), true);
    assert.equal(await exists('js/app.mjs'), true);
    assert.equal(await exists('data/dictionary.json'), true);
    assert.equal(await exists('data/lesson-materials.json'), true);
  });

  test('应用不请求任何在线发音/词典服务：数据文件无 URL，JS 中仅允许 SVG 命名空间 URI', async () => {
    const dict = await read('data/dictionary.json');
    const lessons = await read('data/lesson-materials.json');
    assert.doesNotMatch(dict, /https?:\/\//);
    assert.doesNotMatch(lessons, /https?:\/\//);
    for (const f of ['js/engine.mjs', 'js/layout.mjs', 'js/svg.mjs', 'js/app.mjs']) {
      const src = await read(f);
      const urls = [...src.matchAll(/https?:\/\/[^\s'"`)]+/g)].map((m) => m[0]);
      for (const u of urls) assert.ok(u.startsWith('http://www.w3.org/2000/svg'), `${f} 出现非命名空间 URL：${u}`);
    }
  });

  test('README 记录运行与测试方式', async () => {
    const readme = await read('README.md');
    assert.match(readme, /npm test/);
    assert.match(readme, /tools\/preview\.mjs|npm run serve/);
    assert.match(readme, /engine\.mjs/);
  });
});
