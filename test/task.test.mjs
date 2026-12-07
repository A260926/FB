import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

import { Readable } from 'node:stream';

import { renderMessage, analyzeMessage, checkTranslation } from '../src/core.mjs';
import { createPreviewKeeper } from '../src/preview.mjs';
import { startServer, createApp } from '../server.mjs';

const ROOT = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const fixture = JSON.parse(readFileSync(path.join(ROOT, 'fixtures', 'messages.json'), 'utf8'));

test('fixture：英文 offset 复数 + 富文本槽，俄文 few', () => {
  const a = renderMessage({ message: fixture.messages.en, locale: 'en', values: fixture.values, slots: fixture.slots });
  assert.deepEqual(a.errors, []);
  assert.equal(a.text, 'You and 2 others');
  assert(a.nodes.some((n) => n.type === 'tag' && n.name === 'b'));

  const b = renderMessage({ message: fixture.messages.ru, locale: 'ru', values: fixture.values, slots: {} });
  assert.deepEqual(b.errors, []);
  assert.equal(b.text, '3 файла');
});

test('嵌套：select 套 plural，plural 套 select 套 plural', () => {
  const msg =
    '{g, select, f {{n, plural, one {She has # file} other {She has # files}}} ' +
    'm {{n, plural, one {He has # file} other {He has # files}}} ' +
    'other {{n, plural, other {They have # files}}}}';
  assert.equal(renderMessage({ message: msg, locale: 'en', values: { g: 'f', n: 1 } }).text, 'She has 1 file');
  assert.equal(renderMessage({ message: msg, locale: 'en', values: { g: 'm', n: 5 } }).text, 'He has 5 files');
  assert.equal(renderMessage({ message: msg, locale: 'en', values: { g: 'x', n: 2 } }).text, 'They have 2 files');

  const deep = '{a, plural, other {{g, select, x {{b, plural, other {B#}}} other {no}} A#}}';
  const r = renderMessage({ message: deep, locale: 'en', values: { a: 1, g: 'x', b: 2 } });
  assert.deepEqual(r.errors, []);
  assert.equal(r.text, 'B2 A1');
});

test('精确分支：=n 用原始 n 匹配且优先于类别分支', () => {
  const msg = '{n, plural, offset:1 =2 {exact two} one {category one} other {category other}}';
  // n=2：原始 n 命中 =2，即使 n-offset=1 属于 one
  assert.equal(renderMessage({ message: msg, locale: 'en', values: { n: 2 } }).text, 'exact two');
  // n=3：无 =3，n-offset=2 → en other
  assert.equal(renderMessage({ message: msg, locale: 'en', values: { n: 3 } }).text, 'category other');
  // n=2 无精确分支时走类别
  const noExact = '{n, plural, offset:1 one {category one} other {category other}}';
  assert.equal(renderMessage({ message: noExact, locale: 'en', values: { n: 2 } }).text, 'category one');
  // fixture 的 =0：n=0 时命中精确分支而不是按 -1 取类别
  assert.equal(
    renderMessage({ message: fixture.messages.en, locale: 'en', values: { n: 0 }, slots: fixture.slots }).text,
    'Nobody',
  );
});

test('offset：类别与 # 都按 n-offset，# 用同 locale 数字格式', () => {
  assert.equal(
    renderMessage({ message: fixture.messages.en, locale: 'en', values: { n: 2 }, slots: fixture.slots }).text,
    'You and 1 other',
  );
  assert.equal(
    renderMessage({ message: fixture.messages.en, locale: 'en', values: { n: 1 }, slots: fixture.slots }).text,
    'You and 0 others',
  );
  const big = renderMessage({ message: '{n, plural, other {# files}}', locale: 'en', values: { n: 1234 } });
  assert.equal(big.text, '1,234 files');
});

test('俄文 few/many/one/other 类别', () => {
  const ru = (n) => renderMessage({ message: fixture.messages.ru, locale: 'ru', values: { n } }).text;
  assert.equal(ru(1), '1 файл');
  assert.equal(ru(3), '3 файла');
  assert.equal(ru(5), '5 файлов');
  assert.equal(ru(21), '21 файл');
  assert.equal(ru(25), '25 файлов');
  assert.equal(ru(1.5), '1,5 файла'); // 非整数 → other，且按 ru 数字格式
});

test('井号作用域：最近一层 plural 生效，plural 外是字面文本', () => {
  const msg = '{a, plural, other {# x {b, plural, other {# y}} # z}}';
  const r = renderMessage({ message: msg, locale: 'en', values: { a: 2, b: 7 } });
  assert.deepEqual(r.errors, []);
  assert.equal(r.text, '2 x 7 y 2 z');

  const literal = renderMessage({ message: 'hash # here', locale: 'en', values: {} });
  assert.deepEqual(literal.errors, []);
  assert.equal(literal.text, 'hash # here');
});

test('非法标签：未声明槽、属性、未闭合、错配、孤立闭合、脚本', () => {
  const unknown = renderMessage({ message: '<x>hi</x>', locale: 'en', values: {}, slots: {} });
  assert.equal(unknown.errors.length, 1);
  assert.match(unknown.errors[0].message, /Unknown rich-text slot/);
  assert.equal(unknown.text, 'hi'); // 子内容按文本保留，不生成标签节点
  assert(unknown.nodes.every((n) => n.type === 'text'));

  const attrs = renderMessage({ message: '<b class="c">hi</b>', locale: 'en', values: {}, slots: { b: { tag: 'strong' } } });
  assert(attrs.errors.some((e) => e.message.includes('must not carry attributes')));

  const unclosed = renderMessage({ message: '<b>hi', locale: 'en', values: {}, slots: { b: { tag: 'strong' } } });
  assert(unclosed.errors.some((e) => e.message.includes('Unclosed tag')));

  const mismatched = renderMessage({ message: '<b>hi</c>', locale: 'en', values: {}, slots: { b: { tag: 'strong' } } });
  assert(mismatched.errors.some((e) => e.message.includes('Mismatched closing tag')));

  const stray = renderMessage({ message: 'hi </b>', locale: 'en', values: {}, slots: {} });
  assert(stray.errors.some((e) => e.message.includes('Unmatched closing tag')));

  const script = renderMessage({ message: '<script>alert(1)</script>', locale: 'en', values: {}, slots: {} });
  assert.equal(script.errors.length, 1);
  assert(script.nodes.every((n) => n.type === 'text')); // 绝不产生脚本节点
  assert.equal(script.text, 'alert(1)');
});

test('单引号转义：双写为字面单引号，包围内容按字面文本，未闭合报错', () => {
  assert.equal(renderMessage({ message: "it''s ok", locale: 'en', values: {} }).text, "it's ok");
  assert.equal(renderMessage({ message: "'{n}'", locale: 'en', values: { n: 5 } }).text, '{n}');
  assert.equal(renderMessage({ message: "a '{b}' c", locale: 'en', values: {} }).text, 'a {b} c');
  const unclosed = renderMessage({ message: "it 's broken", locale: 'en', values: {} });
  assert(unclosed.errors.some((e) => e.message.includes('Unclosed quote')));
  assert.equal(unclosed.errors[0].start, 3);
});

test('定位错误：缺 other、未知类别、重复选择项、未闭合、plural 用非数值变量', () => {
  const noOther = renderMessage({ message: '{n, plural, one {x}}', locale: 'en', values: { n: 1 } });
  assert(noOther.errors.some((e) => e.message.includes("Missing required 'other'")));
  assert.equal(noOther.errors[0].start, 0);

  const badCat = renderMessage({ message: '{n, plural, fewish {x} other {y}}', locale: 'en', values: { n: 1 } });
  const catErr = badCat.errors.find((e) => e.message.includes("Unknown plural category 'fewish'"));
  assert(catErr);
  assert.equal('{n, plural, fewish {x} other {y}}'.slice(catErr.start, catErr.end), 'fewish');

  const dup = renderMessage({ message: '{g, select, a {x} a {y} other {z}}', locale: 'en', values: { g: 'a' } });
  assert(dup.errors.some((e) => e.message.includes("Duplicate selector 'a'")));

  const unclosed = renderMessage({ message: '{n, plural, other {x', locale: 'en', values: { n: 1 } });
  assert(unclosed.errors.some((e) => e.message.includes('Unclosed')));

  const notNumber = renderMessage({ message: '{n, plural, other {x}}', locale: 'en', values: { n: '3' } });
  assert(notNumber.errors.some((e) => e.message.includes('must be a finite number')));
  assert.equal(notNumber.errors[0].start, 0);
  assert.equal(notNumber.errors[0].end, '{n, plural, other {x}}'.length);
});

test('select 缺项取 other；未知变量报错并保留占位文本', () => {
  const sel = '{g, select, a {A} other {O}}';
  assert.equal(renderMessage({ message: sel, locale: 'en', values: { g: 'zzz' } }).text, 'O');
  const r = renderMessage({ message: 'Hi {x}', locale: 'en', values: {} });
  assert.equal(r.errors.length, 1);
  assert.match(r.errors[0].message, /Unknown variable 'x'/);
  assert.equal(r.text, 'Hi {x}');
});

test('渲染节点结构：text 与 tag 节点组成，text 为纯文本拼接', () => {
  const r = renderMessage({
    message: 'click <b>here {n}</b> now',
    locale: 'en',
    values: { n: 2 },
    slots: { b: { tag: 'strong' } },
  });
  assert.deepEqual(r.errors, []);
  assert.equal(r.text, 'click here 2 now');
  assert.deepEqual(r.nodes, [
    { type: 'text', text: 'click ' },
    { type: 'tag', name: 'b', children: [{ type: 'text', text: 'here 2' }] },
    { type: 'text', text: ' now' },
  ]);
});

test('翻译契约：未知变量、数字变量当槽、数字变量驱动 select', () => {
  const source = '{n, plural, other {# files}}';
  const variableTypes = { n: 'number' };

  const asSlot = checkTranslation({ source, translation: '<n>{n, plural, other {#}}</n>', variableTypes });
  assert(asSlot.some((e) => e.message.includes('rich-text slot')));

  const unknown = checkTranslation({ source, translation: '{m, plural, other {#}}', variableTypes });
  assert(unknown.some((e) => e.message.includes("Variable 'm' is not part of the source message contract")));

  const asSelect = checkTranslation({ source, translation: '{n, select, a {x} other {y}}', variableTypes });
  assert(asSelect.some((e) => e.message.includes('cannot drive a select')));

  const ok = checkTranslation({ source, translation: '{n, plural, one {# файл} other {# файла}}', variableTypes });
  assert.deepEqual(ok, []);

  // 契约错误带可定位范围
  assert(asSlot[0].end > asSlot[0].start);
});

test('analyzeMessage：变量用法与槽范围', () => {
  const info = analyzeMessage('{n, plural, other {<b>#</b> and {m}}}');
  assert.deepEqual(info.errors, []);
  assert.deepEqual(info.variables.n.kinds, ['plural']);
  assert.deepEqual(info.variables.m.kinds, ['value']);
  assert.equal(info.tags.b.length, 1);
});

test('失败旧预览：草稿无效时保留上一版成功预览并标注来源版本', () => {
  const keeper = createPreviewKeeper();

  const good = renderMessage({ message: 'Hi {who}', locale: 'en', values: { who: 'Ann' } });
  let view = keeper.update(1, good);
  assert.equal(view.stale, false);
  assert.equal(view.text, 'Hi Ann');
  assert.equal(view.sourceVersion, 1);

  // 草稿变无效：保留 v1 的渲染结果
  const bad = renderMessage({ message: 'Hi {who', locale: 'en', values: { who: 'Bob' } });
  view = keeper.update(2, bad);
  assert.equal(view.stale, true);
  assert.equal(view.text, 'Hi Ann');
  assert.equal(view.sourceVersion, 1);
  assert(view.errors.length > 0);

  // 变量变了但草稿仍无效：不能把当前变量套进旧语法
  const bad2 = renderMessage({ message: 'Hi {who', locale: 'en', values: { who: 'Zoe' } });
  view = keeper.update(3, bad2);
  assert.equal(view.text, 'Hi Ann');
  assert.equal(view.sourceVersion, 1);

  // 草稿恢复有效：切换到新预览
  const good2 = renderMessage({ message: 'Yo {who}', locale: 'en', values: { who: 'Zoe' } });
  view = keeper.update(4, good2);
  assert.equal(view.stale, false);
  assert.equal(view.text, 'Yo Zoe');
  assert.equal(view.sourceVersion, 4);

  // 从未成功过：stale 且没有来源版本
  const fresh = createPreviewKeeper();
  const only = fresh.update(1, bad);
  assert.equal(only.stale, true);
  assert.equal(only.sourceVersion, null);
  assert.equal(only.text, '');
});

// 打开一个客户端：优先真实 TCP HTTP 往返；仅当环境禁止绑定端口（沙箱 EPERM）
// 时回退到进程内驱动同一请求处理器，保证保存/重载逻辑仍被完整验证。
async function openClient(dataDir) {
  try {
    const app = await startServer({ port: 0, dataDir });
    const base = `http://127.0.0.1:${app.port}`;
    return {
      mode: 'tcp',
      async request(method, p, body) {
        const res = await fetch(base + p, {
          method,
          headers: { 'content-type': 'application/json' },
          body: body === undefined ? undefined : JSON.stringify(body),
        });
        return { status: res.status, json: () => res.json(), text: () => res.text() };
      },
      close: () => app.close(),
    };
  } catch (err) {
    assert.equal(err.code, 'EPERM', '只允许在沙箱禁止绑定时回退，其他启动错误必须暴露');
    const app = await createApp({ dataDir });
    return {
      mode: 'in-process',
      async request(method, p, body) {
        const req = Readable.from(body === undefined ? [] : [Buffer.from(JSON.stringify(body))]);
        req.method = method;
        req.url = p;
        const chunks = [];
        const res = {
          status: 0,
          writeHead(status) {
            this.status = status;
          },
          end(data) {
            if (data) chunks.push(Buffer.from(data));
          },
        };
        await app.handler(req, res);
        const text = Buffer.concat(chunks).toString('utf8');
        return { status: res.status, json: async () => JSON.parse(text), text: async () => text };
      },
      close: async () => {},
    };
  }
}

test('HTTP：保存项目、重载、版本历史与重启持久化', async () => {
  const dir = await mkdtemp(path.join(tmpdir(), 'i18n-workbench-'));
  try {
    const client1 = await openClient(dir);

    let res = await client1.request('GET', '/api/state');
    assert.equal(res.status, 200);
    const state1 = await res.json();
    assert.equal(state1.project.messages.demo.en, fixture.messages.en);
    assert.deepEqual(state1.versions, []);

    const project = structuredClone(state1.project);
    project.messages.demo.ru = '{n, plural, one {# день} few {# дня} many {# дней} other {# дня}}';
    project.values.n = 5;
    res = await client1.request('PUT', '/api/project', project);
    assert.equal(res.status, 200);
    const saved = await res.json();
    assert.equal(saved.ok, true);
    assert.equal(saved.version.id, 1);

    // 重载：状态包含保存后的项目与版本记录
    res = await client1.request('GET', '/api/state');
    const state2 = await res.json();
    assert.equal(state2.project.values.n, 5);
    assert.equal(state2.versions.length, 1);

    res = await client1.request('GET', '/api/version?id=1');
    assert.equal(res.status, 200);
    const v1 = await res.json();
    assert.equal(v1.project.messages.demo.ru, project.messages.demo.ru);

    // 页面与模块可访问
    res = await client1.request('GET', '/');
    assert.equal(res.status, 200);
    assert((await res.text()).includes('国际化消息工作台'));
    res = await client1.request('GET', '/src/core.mjs');
    assert.equal(res.status, 200);

    await client1.close();

    // 重启后数据仍在
    const client2 = await openClient(dir);
    res = await client2.request('GET', '/api/state');
    const state3 = await res.json();
    assert.equal(state3.project.messages.demo.ru, project.messages.demo.ru);
    assert.equal(state3.versions.length, 1);
    await client2.close();
  } finally {
    await rm(dir, { recursive: true, force: true });
  }
});
