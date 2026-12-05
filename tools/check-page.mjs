import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

// 静态一致性检查：index.html 中存在的 id、app.js 引用的 id、以及本地资源文件。
const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const read = (p) => readFile(path.join(root, p), 'utf8');

const html = await read('index.html');
const app = await read('js/app.js');
const model = await read('js/model.js');

let problems = 0;
const fail = (msg) => { problems += 1; console.error('PAGE_CHECK FAIL  ' + msg); };
const ok = (msg) => console.log('PAGE_CHECK OK    ' + msg);

// 1) HTML 中声明的 id
const htmlIds = new Set([...html.matchAll(/\bid="([^"]+)"/g)].map((m) => m[1]));
ok('index.html 声明 ' + htmlIds.size + ' 个 id');

// 2) app.js 中通过 $('id') / getElementById('id') 引用的 id
const referenced = new Set();
for (const m of app.matchAll(/\$\('([A-Za-z0-9_-]+)'\)/g)) referenced.add(m[1]);
for (const m of app.matchAll(/getElementById\('([A-Za-z0-9_-]+)'\)/g)) referenced.add(m[1]);
for (const id of referenced) {
  if (!htmlIds.has(id)) fail('app.js 引用的 id #' + id + ' 在 index.html 中不存在');
}
if (problems === 0) ok('app.js 引用的 ' + referenced.size + ' 个 id 全部存在于 index.html');

// 3) HTML 引用的本地资源必须存在且非空
for (const m of html.matchAll(/(?:src|href)="([^"]+)"/g)) {
  const ref = m[1];
  if (/^https?:|^data:|^#/.test(ref)) continue;
  try {
    const body = await readFile(path.join(root, ref));
    if (body.length < 50) fail('资源 ' + ref + ' 内容过短（' + body.length + ' 字节）');
    else ok('资源存在 ' + ref + '（' + body.length + ' 字节）');
  } catch {
    fail('HTML 引用的资源缺失: ' + ref);
  }
}

// 4) 关键需求文案必须出现在页面或模型中
const requiredInHtml = ['环境光', '闪光', '锁定', '自动补偿', '前后对照', '逆光人像', '三分之一', '同步'];
for (const kw of requiredInHtml) {
  if (!html.includes(kw)) fail('index.html 缺少关键文案: ' + kw);
}
ok('关键需求文案齐全');

// 5) 模型必须导出页面与测试依赖的 API
for (const api of ['evaluate', 'planCompensation', 'runSelfTests', 'BACKLIT_PORTRAIT', 'DEFAULT_METER', 'KEY_META', 'combineLinear', 'pow2Third']) {
  if (!model.includes(api + ':') && !model.includes(api + '=')) fail('model.js 未导出 API: ' + api);
}
ok('model.js 核心 API 齐全');

if (problems > 0) {
  console.error('\nPAGE_CHECK_FAILED ' + problems + ' 个问题');
  process.exit(1);
}
console.log('PAGE_CHECK_PASS');
