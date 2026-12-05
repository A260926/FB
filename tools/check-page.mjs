// 页面静态一致性检查（无需浏览器/网络）：
// 1) index.html 引用的本地资源存在；
// 2) app.mjs 里 $('id') 引用的元素 id 都在 index.html 中声明；
// 3) src 下模块的相对 import 路径都能解析到文件；
// 4) 回放夹具可被 JSON 解析且含事件序列。
// 用法：node tools/check-page.mjs
import { readFile, access, readdir } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const read = (rel) => readFile(path.join(root, rel), 'utf8');
const exists = async (rel) => {
  try {
    await access(path.join(root, rel));
    return true;
  } catch {
    return false;
  }
};

const errors = [];
const ok = (cond, msg) => {
  if (!cond) errors.push(msg);
};

const html = await read('index.html');
const app = await read('src/app.mjs');

// 1) HTML 中声明的 id
const htmlIds = new Set([...html.matchAll(/\bid="([^"]+)"/g)].map((m) => m[1]));

// 2) app.mjs 中 $('...') 的 id 必须存在
const referencedIds = new Set([...app.matchAll(/\$\('([^']+)'\)/g)].map((m) => m[1]));
for (const id of referencedIds) {
  ok(htmlIds.has(id), `app.mjs 引用了不存在的元素 id="${id}"`);
}
console.log(`[check-page] index.html ids=${htmlIds.size}, app.mjs $() ids=${referencedIds.size}`);

// 3) HTML 引用的本地资源
for (const m of html.matchAll(/(?:src|href)="([^"]+)"/g)) {
  const url = m[1];
  if (/^https?:|^data:|^#/.test(url)) continue;
  const rel = url.split('?')[0];
  ok(await exists(rel), `index.html 引用的资源不存在: ${rel}`);
}

// 4) 模块相对导入可解析
const coreFiles = (await readdir(path.join(root, 'src/core')))
  .filter((f) => f.endsWith('.mjs'))
  .map((f) => `src/core/${f}`);
const moduleFiles = ['src/app.mjs', ...coreFiles];
for (const file of moduleFiles) {
  const src = await read(file);
  for (const m of src.matchAll(/from '(\.[^']+)'/g)) {
    const resolved = path.normalize(path.join(path.dirname(file), m[1]));
    const rel = path.relative(root, resolved);
    ok(await exists(rel), `${file} 导入无法解析: ${m[1]} -> ${rel}`);
  }
}

// 5) 关键控件与文案锚点
for (const anchor of ['paper-canvas', 'replay-canvas', 'rp-scrub', 'sample-table', 'stroke-list',
  'toggle-smooth', 'toggle-points', 'toggle-tilt', 'fixed-pressure',
  'btn-undo', 'btn-clear', 'btn-export', 'btn-import', 'btn-rotate-right', 'btn-rotate-left',
  'btn-zoom-in', 'btn-zoom-out', 'btn-reset-view', 'replay-load', 'rp-play', 'rp-prev', 'rp-next',
  'rp-first', 'rp-last', 'rp-speed', 'rp-rotation', 'grid-mode', 'brush-size', 'toast', 'live-readout']) {
  ok(htmlIds.has(anchor), `缺少关键控件 id="${anchor}"`);
}
ok(html.includes('name="pressure-mode"'), '缺少压力模式单选组 name="pressure-mode"');
ok(app.includes("input[name=\"pressure-mode\"]"), 'app.mjs 未接线压力模式单选组');

// 6) 回放脚本
const replay = JSON.parse(await read('fixtures/replay-events.json'));
ok(Array.isArray(replay.events) && replay.events.length >= 10, 'replay-events.json 事件数量不足');
ok(replay.events.some((e) => e.kind === 'lostpointercapture'), '回放脚本缺少捕获丢失事件');
ok(replay.events.some((e) => e.coalesced?.length), '回放脚本缺少合并采样');

// 7) 测试文件齐全且引用的模块存在
for (const t of ['transform', 'sampling', 'strokes', 'gesture', 'replay', 'render']) {
  ok(await exists(`test/${t}.test.mjs`), `缺少 test/${t}.test.mjs`);
}

if (errors.length) {
  console.error('[check-page] FAIL');
  for (const e of errors) console.error('  - ' + e);
  process.exit(1);
}
console.log('CHECK_PAGE_OK 页面结构、id、模块导入、回放夹具与测试文件全部一致');
