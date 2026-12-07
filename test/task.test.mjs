// 完整测试：node --test。HTTP 用内存双工流驱动真实 http.Server（沙箱禁止端口绑定，
// 但 HTTP 解析/序列化/路由管线与监听端口时完全一致）。
import { test, before, after } from 'node:test';
import assert from 'node:assert/strict';
import http from 'node:http';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { Duplex } from 'node:stream';
import { fileURLToPath } from 'node:url';
import { pasteDocument, parseHtml, parsePlain, decodeEntities } from '../src/core.mjs';
import { createServer } from '../server.mjs';

const ROOT = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

// ---------------------------------------------------------------------------
// 构造工具
// ---------------------------------------------------------------------------
function textNode(text, marks = []) { return { type: 'text', text, marks }; }
function para(...parts) {
  const children = parts.map((p) => (typeof p === 'string' ? textNode(p) : p));
  return { type: 'paragraph', children };
}
function doc(children, version = 1) { return { type: 'doc', version, children }; }
function target(path, selection, version = 1) { return { path, selection, version }; }
const caret = (n = 0) => ({ start: n, end: n });

function allText(node) {
  if (node.type === 'text') return node.text;
  return (node.children ?? []).map(allText).join('');
}
function findNodes(node, type, out = []) {
  if (node.type === type) out.push(node);
  for (const c of node.children ?? []) findNodes(c, type, out);
  return out;
}
function makeTable(rows, cols, prefix = '格') {
  return {
    type: 'table',
    children: Array.from({ length: rows }, (_, r) => ({
      type: 'row',
      children: Array.from({ length: cols }, (_, c) => ({
        type: 'cell',
        children: [para(`${prefix}${r}${c}`)],
      })),
    })),
  };
}

// ---------------------------------------------------------------------------
// 来源协商
// ---------------------------------------------------------------------------
test('fragment 版本与 schema 兼容时优先采用 application/x-local-fragment', () => {
  const document = doc([para('原文')]);
  const fragment = { version: 1, nodes: [para(textNode('自有', [{ type: 'bold' }]))] };
  const r = pasteDocument({
    document,
    target: target([0], caret(2)),
    clipboard: { fragment, html: '<p>不应采用</p>', plain: '不应采用' },
  });
  assert.deepEqual(r.errors, []);
  assert.equal(r.source, 'fragment');
  assert.equal(allText(r.document).includes('自有'), true);
  assert.equal(allText(r.document).includes('不应采用'), false);
  assert.equal(r.warnings.some((w) => w.code === 'fragment_incompatible'), false);
  // 输入文档不被修改
  assert.deepEqual(document.children[0], para('原文'));
});

test('fragment 版本不兼容时退回 HTML 且登记原因（fixture 场景）', () => {
  const document = doc([para('起点')]);
  const r = pasteDocument({
    document,
    target: target([0], caret(2)),
    clipboard: {
      fragment: { version: 999, nodes: [] },
      html: '<p>A &amp; B</p><p><strong>C</strong></p>',
      plain: 'A & B\nC',
    },
  });
  assert.deepEqual(r.errors, []);
  assert.equal(r.source, 'html');
  assert.ok(r.warnings.some((w) => w.code === 'fragment_incompatible' && /version=999/.test(w.message)));
  assert.ok(allText(r.document).includes('A & B'));
  assert.ok(!allText(r.document).includes('&amp;'));
  const bold = findNodes(r.document, 'text').find((t) => t.text === 'C');
  assert.deepEqual(bold.marks, [{ type: 'bold' }]);
});

test('fragment schema 不合法也退回 HTML', () => {
  const r = pasteDocument({
    document: doc([para('x')]),
    target: target([0], caret(1)),
    clipboard: {
      fragment: { version: 1, nodes: [{ type: 'mystery' }] },
      html: '<p>html 兜底</p>',
      plain: 'plain 兜底',
    },
  });
  assert.equal(r.source, 'html');
  assert.ok(r.warnings.some((w) => w.code === 'fragment_incompatible'));
  assert.ok(allText(r.document).includes('html 兜底'));
});

test('HTML 含合并单元格无法表达时退回纯文本，并明确要求用户选择 plain', () => {
  const r = pasteDocument({
    document: doc([para('x')]),
    target: target([0], caret(1)),
    clipboard: {
      fragment: { version: 999, nodes: [] },
      html: '<table><tr><td colspan="2">合并文字</td><td>B</td></tr></table>',
      plain: '合并文字\tB',
    },
  });
  assert.equal(r.source, 'plain');
  const htmlWarn = r.warnings.find((w) => w.code === 'html_unusable');
  assert.ok(htmlWarn);
  assert.equal(htmlWarn.detail.reason, 'merged_cells_unsupported');
  assert.ok(/纯文本/.test(htmlWarn.message));
  assert.ok(r.warnings.some((w) => w.code === 'plain_fallback'));
  const table = findNodes(r.document, 'table')[0];
  assert.equal(table.children[0].children.length, 2);
  assert.equal(allText(table), '合并文字B');
});

test('只有含合并单元格的 HTML 而无纯文本时拒绝粘贴并提示改选纯文本', () => {
  const original = doc([para('x')]);
  const r = pasteDocument({
    document: original,
    target: target([0], caret(1)),
    clipboard: { html: '<table><tr><td rowspan="2">跨格</td></tr></table>' },
  });
  assert.equal(r.source, null);
  assert.equal(r.errors[0].code, 'no_usable_source');
  assert.ok(r.warnings.some((w) => /rowspan\/colspan/.test(w.message) && /纯文本/.test(w.message)));
  assert.deepEqual(r.document, original);
});

test('没有 HTML 时退回纯文本，每一级退回都有 warning', () => {
  const r = pasteDocument({
    document: doc([para('x')]),
    target: target([0], caret(1)),
    clipboard: { plain: '第一行\n第二行' },
  });
  assert.equal(r.source, 'plain');
  assert.ok(r.warnings.some((w) => w.code === 'fragment_missing'));
  assert.ok(r.warnings.some((w) => w.code === 'html_missing'));
  assert.ok(r.warnings.some((w) => w.code === 'plain_fallback'));
  assert.equal(r.document.children.filter((n) => n.type === 'paragraph').length, 3);
});

// ---------------------------------------------------------------------------
// HTML 结构保留
// ---------------------------------------------------------------------------
test('嵌套列表的层级与列表项内容完整保留', () => {
  const blocks = parseHtml('<ul><li>一<ol><li>1.1</li><li>1.2</li></ol></li><li>二</li></ul>');
  assert.equal(blocks.length, 1);
  const outer = blocks[0];
  assert.equal(outer.type, 'list');
  assert.equal(outer.ordered, false);
  assert.equal(outer.children.length, 2);
  const item1 = outer.children[0];
  assert.equal(item1.type, 'listItem');
  assert.equal(item1.children[0].type, 'paragraph');
  assert.equal(allText(item1.children[0]), '一');
  const nested = item1.children.find((n) => n.type === 'list');
  assert.ok(nested && nested.ordered === true);
  assert.deepEqual(nested.children.map((li) => allText(li)), ['1.1', '1.2']);
  assert.equal(allText(outer.children[1]), '二');
});

test('段落边界与换行保留，不是全部塞进一个段落', () => {
  const blocks = parseHtml('<p>第一段</p><p>第二段<br/>补一行</p>');
  const paras = blocks.filter((b) => b.type === 'paragraph');
  assert.ok(paras.length >= 3);
  assert.equal(allText(paras[0]), '第一段');
  assert.equal(allText(paras[1]), '第二段');
  assert.equal(allText(paras[2]), '补一行');
});

test('HTML 实体只解码一次，数字实体与命名字体都处理', () => {
  assert.equal(decodeEntities('A &amp;amp; B'), 'A &amp; B');
  assert.equal(decodeEntities('&#65; &x; &copy;'), 'A &x; ©');
  const blocks = parseHtml('<p>A &amp; B &#65;</p>');
  assert.equal(allText(blocks[0]), 'A & B A');
});

test('script 子树整体消失，事件属性剥离，危险 URL 剔除但文字保留', () => {
  const html = [
    '<p onclick="steal()" class="hl">安全文字</p>',
    '<script>const evilCode = 1;</script>',
    '<a href="javascript:alert(1)">危险链接文字</a>',
    '<a href="/relative">相对链接</a>',
    '<a href="https://example.com">正常链接</a>',
    '<img src="x" onerror="evilCode=2" />',
  ].join('');
  const warnings = [];
  const blocks = parseHtml(html, warnings);
  const text = blocks.map(allText).join('');
  assert.ok(text.includes('安全文字'));
  assert.ok(text.includes('危险链接文字'));
  assert.ok(!text.includes('evilCode'));
  assert.ok(!text.includes('alert'));
  assert.ok(warnings.some((w) => w.code === 'removed_event_attribute'));
  assert.ok(warnings.some((w) => w.code === 'removed_unsafe_element'));
  assert.ok(warnings.some((w) => w.code === 'removed_dangerous_url'));
  const all = findNodes({ type: 'doc', children: blocks }, 'text');
  const danger = all.find((t) => t.text === '危险链接文字');
  assert.deepEqual(danger.marks, []);
  const rel = all.find((t) => t.text === '相对链接');
  assert.equal(rel.marks[0].type, 'link');
  assert.equal(rel.marks[0].href, '/relative');
  const safe = all.find((t) => t.text === '正常链接');
  assert.equal(safe.marks[0].href, 'https://example.com');
});

test('data: 与混淆协议 URL 判为危险，控制字符混淆也拦得住', () => {
  const warnings = [];
  const blocks = parseHtml('<a href="data:text/html,x">d</a><a href="java&#x09;script:alert(1)">j</a>', warnings);
  // 实体在属性值中同样解码一次；解码后带 tab 的协议经控制字符剥离仍应判危险
  const all = findNodes({ type: 'doc', children: blocks }, 'text');
  // 相邻无样式文本可能被合并为一个节点，验证所有文本节点都没有 link mark 且文字保留。
  assert.ok(all.every((t) => !t.marks.some((mk) => mk.type === 'link')));
  assert.equal(all.map((t) => t.text).join(''), 'dj');
  assert.ok(warnings.filter((w) => w.code === 'removed_dangerous_url').length >= 2);
});

test('不支持的样式与标签丢弃，但文字一律保留', () => {
  const warnings = [];
  const blocks = parseHtml('<p style="color:red" align="center"><font size="7">红字</font><u>下划线字</u></p>', warnings);
  assert.ok(blocks.map(allText).join('').includes('红字下划线字'));
  assert.ok(warnings.some((w) => w.code === 'dropped_unsupported_style'));
  assert.ok(warnings.some((w) => w.code === 'dropped_text_decoration'));
});

test('HTML 表格保留行列与单元格内多段落，tbody 透明处理', () => {
  const blocks = parseHtml('<table><tbody><tr><th>H1</th><th>H2</th></tr><tr><td><p>a</p><p>b</p></td><td>d</td></tr></tbody></table>', []);
  const table = blocks[0];
  assert.equal(table.type, 'table');
  assert.equal(table.children.length, 2);
  assert.equal(table.children[0].children.length, 2);
  const cell = table.children[1].children[0];
  assert.equal(cell.type, 'cell');
  assert.equal(cell.children.length, 2);
  assert.deepEqual(cell.children.map(allText), ['a', 'b']);
});

test('残缺 HTML（未闭合标签、游离尖括号）不抛错，按容错结构保留文字', () => {
  const blocks = parseHtml('<p>未闭合<i>斜体</p><p>另段 3 < 4</p>');
  const text = blocks.map(allText).join('');
  assert.ok(text.includes('未闭合斜体'));
  assert.ok(text.includes('另段 3 < 4'));
  const italic = findNodes({ type: 'doc', children: blocks }, 'text').find((t) => t.text === '斜体');
  assert.deepEqual(italic.marks, [{ type: 'italic' }]);
});

// ---------------------------------------------------------------------------
// 纯文本
// ---------------------------------------------------------------------------
test('纯文本制表符按换行分行、tab 分列生成表格', () => {
  const blocks = parsePlain('A\tB\nC\tD');
  assert.equal(blocks.length, 1);
  const table = blocks[0];
  assert.equal(table.type, 'table');
  assert.equal(table.children.length, 2);
  assert.deepEqual(table.children.map((r) => r.children.map((c) => allText(c))), [['A', 'B'], ['C', 'D']]);
});

test('纯文本列数不齐时短行补空单元格', () => {
  const table = parsePlain('A\tB\tC\nD')[0];
  assert.equal(table.children[0].children.length, 3);
  assert.equal(allText(table.children[1].children[2]), '');
});

// ---------------------------------------------------------------------------
// 表格矩形粘贴
// ---------------------------------------------------------------------------
test('1x1 片段铺满整个多格选区', () => {
  const document = doc([makeTable(2, 2)]);
  const r = pasteDocument({
    document,
    target: target([0], { start: [0, 0], end: [1, 1] }),
    clipboard: { html: '<p>铺满</p>', plain: '铺满' },
  });
  assert.deepEqual(r.errors, []);
  const cells = findNodes(r.document, 'cell');
  assert.ok(cells.every((c) => allText(c) === '铺满'));
});

test('多格片段与选区同形时逐格落入', () => {
  const document = doc([makeTable(2, 2)]);
  const r = pasteDocument({
    document,
    target: target([0], { start: [0, 0], end: [1, 1] }),
    clipboard: { html: '<table><tr><td>a</td><td>b</td></tr><tr><td>c</td><td>d</td></tr></table>', plain: 'a\tb\nc\td' },
  });
  assert.deepEqual(r.errors, []);
  const table = r.document.children[0];
  assert.deepEqual(table.children.map((row) => row.children.map((c) => allText(c))), [['a', 'b'], ['c', 'd']]);
});

test('多格片段与选区不同形时拒绝，文档保持不变', () => {
  const document = doc([makeTable(3, 3)]);
  const before = JSON.stringify(document);
  const r = pasteDocument({
    document,
    target: target([0], { start: [0, 0], end: [1, 2] }), // 2x3 选区
    clipboard: { html: '<table><tr><td>a</td><td>b</td></tr><tr><td>c</td><td>d</td></tr></table>', plain: 'a\tb\nc\td' }, // 2x2
  });
  assert.equal(r.errors[0].code, 'shape_mismatch');
  assert.deepEqual(r.errors[0].detail, { fragment: [2, 2], selection: [2, 3] });
  assert.equal(JSON.stringify(r.document), before);
});

test('折叠光标处按需扩展表格行列容纳片段', () => {
  const document = doc([makeTable(1, 1)]);
  const r = pasteDocument({
    document,
    target: target([0], { start: [0, 0], end: [0, 0] }),
    clipboard: { html: '<table><tr><td>a</td><td>b</td></tr><tr><td>c</td><td>d</td></tr></table>', plain: 'a\tb\nc\td' },
  });
  assert.deepEqual(r.errors, []);
  const table = r.document.children[0];
  assert.equal(table.children.length, 2);
  assert.equal(table.children[0].children.length, 2);
  assert.deepEqual(table.children.map((row) => row.children.map((c) => allText(c))), [['a', 'b'], ['c', 'd']]);
});

test('列表结构不能塞进单元格，拒绝且文档不变', () => {
  const document = doc([makeTable(2, 2)]);
  const before = JSON.stringify(document);
  const r = pasteDocument({
    document,
    target: target([0], { start: [0, 0], end: [0, 0] }),
    clipboard: { html: '<ul><li>x</li></ul>', plain: 'x' },
  });
  assert.equal(r.errors[0].code, 'cell_content_unsupported');
  assert.equal(JSON.stringify(r.document), before);
});

test('自有片段表格行列不齐时拒绝粘贴，文档不变', () => {
  const document = doc([makeTable(3, 3)]);
  const before = JSON.stringify(document);
  const ragged = {
    type: 'table',
    children: [
      { type: 'row', children: [{ type: 'cell', children: [para('a')] }, { type: 'cell', children: [para('b')] }] },
      { type: 'row', children: [{ type: 'cell', children: [para('c')] }] },
    ],
  };
  const r = pasteDocument({
    document,
    target: target([0], { start: [0, 0], end: [0, 0] }),
    clipboard: { fragment: { version: 1, nodes: [ragged] } },
  });
  assert.equal(r.source, 'fragment');
  assert.equal(r.errors[0].code, 'fragment_not_rectangular');
  assert.equal(JSON.stringify(r.document), before);
});

test('script 内的伪闭合标签与后续内容不泄漏，正常节点继续解析', () => {
  const warnings = [];
  const blocks = parseHtml('<script>var s="</script><img src=x onerror=alert(1)>";</script><p>正常文字</p>', warnings);
  const text = blocks.map(allText).join('');
  assert.ok(text.includes('正常文字'));
  assert.ok(!text.includes('onerror'));
  assert.ok(!text.includes('alert'));
  assert.ok(warnings.some((w) => w.code === 'removed_unsafe_element'));
});

// ---------------------------------------------------------------------------
// 版本、选区与撤销边界
// ---------------------------------------------------------------------------
test('target 版本与文档版本不一致时报 version_stale，不插入任何内容', () => {
  const document = doc([para('原文')], 3);
  const r = pasteDocument({
    document,
    target: target([0], caret(0), 2),
    clipboard: { html: '<p>新内容</p>', plain: '新内容' },
  });
  assert.equal(r.errors[0].code, 'version_stale');
  assert.equal(r.source, null);
  assert.deepEqual(r.document, document);
  assert.equal(allText(r.document), '原文');
});

test('路径越界与选区超范围都被拒绝，文档不变', () => {
  const document = doc([para('abc')]);
  const r1 = pasteDocument({ document, target: target([9], caret(0)), clipboard: { plain: 'x' } });
  assert.equal(r1.errors[0].code, 'bad_target');
  const r2 = pasteDocument({ document, target: target([0], { start: 0, end: 9 }), clipboard: { plain: 'x' } });
  assert.equal(r2.errors[0].code, 'selection_out_of_range');
  assert.deepEqual(r2.document, document);
});

test('成功粘贴后文档版本 +1，且按 Unicode 码点偏移处理 emoji 选区', () => {
  const document = doc([para('😀ab')]);
  const r = pasteDocument({
    document,
    target: target([0], { start: 1, end: 2 }), // 码点 1..2 即 'a'
    clipboard: { html: '<p>X</p>', plain: 'X' },
  });
  assert.deepEqual(r.errors, []);
  assert.equal(r.document.version, 2);
  assert.equal(allText(r.document), '😀Xb');
});

test('多块片段粘贴进段落时拆分目标段落，保留前后文字', () => {
  const document = doc([para('前-后')]);
  const r = pasteDocument({
    document,
    target: target([0], { start: 2, end: 2 }),
    clipboard: { html: '<ul><li>插入项</li></ul>', plain: '插入项' },
  });
  assert.deepEqual(r.errors, []);
  assert.equal(r.document.children[0].type, 'paragraph');
  assert.equal(allText(r.document.children[0]), '前-');
  assert.equal(r.document.children[1].type, 'list');
  assert.equal(allText(r.document.children[2]), '后');
});

// ---------------------------------------------------------------------------
// 真实 HTTP：保存、重载、拒绝、整次撤销（内存双工流驱动 http.Server）
// ---------------------------------------------------------------------------
function duplexPair() {
  let a;
  let b;
  a = new Duplex({ read() {}, write(chunk, _, cb) { b.push(chunk); cb(); } });
  b = new Duplex({ read() {}, write(chunk, _, cb) { a.push(chunk); cb(); } });
  return [a, b];
}

let server;
let dataDir;

function request({ method = 'GET', urlPath, body }) {
  return new Promise((resolve, reject) => {
    const [srvSock, cliSock] = duplexPair();
    server.emit('connection', srvSock);
    const payload = body === undefined ? undefined : JSON.stringify(body);
    const req = http.request({
      createConnection: () => cliSock,
      method,
      path: urlPath,
      headers: payload
        ? { 'content-type': 'application/json', 'content-length': Buffer.byteLength(payload) }
        : {},
    }, (res) => {
      const chunks = [];
      res.on('data', (c) => chunks.push(c));
      res.on('end', () => {
        const raw = Buffer.concat(chunks).toString();
        const isJson = String(res.headers['content-type'] ?? '').includes('application/json');
        resolve({ status: res.statusCode, body: raw ? (isJson ? JSON.parse(raw) : raw) : null });
      });
    });
    req.on('error', reject);
    if (payload) req.write(payload);
    req.end();
  });
}

before(() => {
  dataDir = fs.mkdtempSync(path.join(os.tmpdir(), 'paste-test-'));
  server = createServer({ dataDir });
});

after(async () => {
  await new Promise((resolve) => server.close(resolve));
  fs.rmSync(dataDir, { recursive: true, force: true });
});

test('HTTP 静态资源与核心模块可经真实服务管线取回', async () => {
  const index = await request({ urlPath: '/' });
  assert.equal(index.status, 200);
  assert.ok(typeof index.body === 'string' && index.body.includes('富文本粘贴原型'));
  const core = await request({ urlPath: '/src/core.mjs' });
  assert.equal(core.status, 200);
  assert.ok(core.body.includes('export function pasteDocument'));
  const fixture = await request({ urlPath: '/fixtures/paste.json' });
  assert.equal(fixture.status, 200);
  assert.equal(fixture.body.clipboard.fragment.version, 999);
  const missing = await request({ urlPath: '/no-such-route' });
  assert.equal(missing.status, 404);
});

test('HTTP 保存文档后重新 GET 得到完全一致的内容', async () => {
  const document = doc([para('持久化原文'), makeTable(2, 2)], 1);
  const put = await request({ method: 'PUT', urlPath: '/api/documents/roundtrip', body: { document } });
  assert.equal(put.status, 200);
  const got = await request({ urlPath: '/api/documents/roundtrip' });
  assert.equal(got.status, 200);
  assert.deepEqual(got.body.document, document);
});

test('HTTP 粘贴成功落盘并可重载，历史记录保存前后版本', async () => {
  const document = doc([para('起点')], 1);
  await request({ method: 'PUT', urlPath: '/api/documents/http-paste', body: { document } });
  const paste = await request({
    method: 'POST',
    urlPath: '/api/documents/http-paste/paste',
    body: {
      target: target([0], caret(2), 1),
      clipboard: {
        fragment: { version: 999, nodes: [] },
        html: '<p>A &amp; B</p><ul><li>嵌套<ul><li>内层</li></ul></li></ul>',
        plain: 'A & B',
      },
    },
  });
  assert.equal(paste.status, 200);
  assert.equal(paste.body.source, 'html');
  const reloaded = await request({ urlPath: '/api/documents/http-paste' });
  assert.equal(reloaded.body.document.version, 2);
  assert.ok(allText(reloaded.body.document).includes('A & B'));
  assert.equal(reloaded.body.history.length, 1);
  const h = reloaded.body.history[0];
  assert.equal(h.beforeVersion, 1);
  assert.equal(h.afterVersion, 2);
  assert.equal(h.source, 'html');
  assert.deepEqual(h.before, document);
  assert.ok(findNodes(h.after, 'list').length >= 2);
});

test('HTTP 形状不合返回 409，服务端文档与历史均不变', async () => {
  const document = doc([makeTable(3, 3)], 1);
  await request({ method: 'PUT', urlPath: '/api/documents/http-reject', body: { document } });
  const paste = await request({
    method: 'POST',
    urlPath: '/api/documents/http-reject/paste',
    body: {
      target: target([0], { start: [0, 0], end: [1, 2] }, 1),
      clipboard: { html: '<table><tr><td>a</td><td>b</td></tr><tr><td>c</td><td>d</td></tr></table>', plain: 'a\tb\nc\td' },
    },
  });
  assert.equal(paste.status, 409);
  assert.equal(paste.body.errors[0].code, 'shape_mismatch');
  const reloaded = await request({ urlPath: '/api/documents/http-reject' });
  assert.deepEqual(reloaded.document ?? reloaded.body.document, document);
  assert.equal(reloaded.body.history.length, 0);
});

test('HTTP 版本过期返回 409 且提示重试', async () => {
  await request({ method: 'PUT', urlPath: '/api/documents/http-stale', body: { document: doc([para('x')], 5) } });
  const paste = await request({
    method: 'POST',
    urlPath: '/api/documents/http-stale/paste',
    body: { target: target([0], caret(1), 4), clipboard: { plain: 'y' } },
  });
  assert.equal(paste.status, 409);
  assert.equal(paste.body.errors[0].code, 'version_stale');
  assert.ok(/重试/.test(paste.body.errors[0].message));
});

test('一次表格粘贴是一个撤销操作：单次 undo 还原整份文档，不存在逐单元格撤销', async () => {
  const original = doc([makeTable(2, 2, '原')], 1);
  await request({ method: 'PUT', urlPath: '/api/documents/http-undo', body: { document: original } });
  const paste = await request({
    method: 'POST',
    urlPath: '/api/documents/http-undo/paste',
    body: {
      target: target([0], { start: [0, 0], end: [1, 1] }, 1),
      clipboard: { html: '<p>整表替换</p>', plain: '整表替换' },
    },
  });
  assert.equal(paste.status, 200);
  const afterPaste = await request({ urlPath: '/api/documents/http-undo' });
  assert.equal(afterPaste.body.history.length, 1); // 四个单元格只产生一条历史
  assert.ok(findNodes(afterPaste.body.document, 'cell').every((c) => allText(c) === '整表替换'));

  const undo = await request({ method: 'POST', urlPath: '/api/documents/http-undo/undo', body: {} });
  assert.equal(undo.status, 200);
  assert.deepEqual(undo.body.document, original); // 一次撤销回到粘贴前
  const reloaded = await request({ urlPath: '/api/documents/http-undo' });
  assert.equal(reloaded.body.history.length, 0);

  const undoAgain = await request({ method: 'POST', urlPath: '/api/documents/http-undo/undo', body: {} });
  assert.equal(undoAgain.status, 409);
  assert.equal(undoAgain.body.error, 'nothing_to_undo');
});

test('连续两次粘贴各为一条历史，撤销一次回到第一次粘贴后的状态', async () => {
  await request({ method: 'PUT', urlPath: '/api/documents/http-two', body: { document: doc([para('s')], 1) } });
  const t1 = target([0], caret(1), 1);
  const p1 = await request({ method: 'POST', urlPath: '/api/documents/http-two/paste', body: { target: t1, clipboard: { html: '<p>一</p>', plain: '一' } } });
  assert.equal(p1.status, 200);
  const t2 = target([0], caret(1), 2);
  const p2 = await request({ method: 'POST', urlPath: '/api/documents/http-two/paste', body: { target: t2, clipboard: { html: '<p>二</p>', plain: '二' } } });
  assert.equal(p2.status, 200);
  const beforeUndo = await request({ urlPath: '/api/documents/http-two' });
  assert.equal(beforeUndo.body.history.length, 2);
  const afterFirstState = beforeUndo.body.history[1].before;
  const undo = await request({ method: 'POST', urlPath: '/api/documents/http-two/undo', body: {} });
  assert.deepEqual(undo.body.document, afterFirstState);
  assert.ok(allText(undo.body.document).includes('一'));
  assert.ok(!allText(undo.body.document).includes('二'));
});
