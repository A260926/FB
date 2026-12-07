// test/task.test.mjs
// 锁页修订客户端任务测试：
//   - src/core.mjs 锁页/分片/硬折/校验/限制的全部公开规则
//   - src/editor.mjs 撤销后页序与内容一起恢复、草稿/已存稿对比
//   - src/print.mjs 打印行序提取与转义
//   - server.mjs 的 HTTP 处理器：保存 -> 重开 -> /api/print 行序一致（进程内
//     mock req/res 走完整路由与磁盘持久化，不依赖本地端口绑定）
// 运行：node --test test/task.test.mjs（由 taskcheck.sh 调用）。

import { test, after } from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

import { layoutLockedScript, wrapHard } from '../src/core.mjs';
import { renderPrintHtml, extractPrintRowTexts, extractPrintLabels } from '../src/print.mjs';
import { createEditorState, diffScripts } from '../src/editor.mjs';
import { createStore, createRequestHandler } from '../server.mjs';

const fixture = JSON.parse(fs.readFileSync(new URL('../fixtures/locked-script.json', import.meta.url), 'utf8'));

function clone(value) {
  return structuredClone(value);
}

function flatTexts(layout) {
  return layout.pages.flatMap((p) => p.rows.map((r) => r.text));
}

function pageByLabel(layout, label) {
  return layout.pages.find((p) => p.label === label);
}

function makeInput(overrides = {}) {
  return { columns: 16, pageRows: 5, windows: [], ...overrides };
}

function singleWindow(blocks, options = {}) {
  // columns/pageRows 是顶层输入字段；number/id 及其余项属于 window。
  const { columns = 16, pageRows = 5, number = 1, id = 'w', ...windowExtra } = options;
  return { columns, pageRows, windows: [{ id, number, blocks, ...windowExtra }] };
}

// ---------------------------------------------------------------------------
// 1. 固定公开样例（与 contract-consumer.mjs 同一组事实，并补充 lineIndex/kind）
// ---------------------------------------------------------------------------

test('公开 fixture：标签序列、每页行数与逐行文本完全符合 INPUTS.md 样例', () => {
  const z = layoutLockedScript(fixture);
  assert.equal(z.status, 'ok');
  assert.deepEqual(z.errors, []);
  assert.deepEqual(z.pages.map((p) => p.label), ['1', '1A', '2', '3']);
  assert.deepEqual(z.pages.map((p) => p.rows.length), [5, 5, 1, 1]);

  assert.deepEqual(pageByLabel(z, '1').rows.map((r) => r.text), ['opening', 'ADA', 'line1', 'line2', '(MORE)']);
  assert.deepEqual(pageByLabel(z, '1A').rows.map((r) => r.text), ["ADA (CONT'D)", 'line3', 'line4', 'line5', 'tail']);
  assert.deepEqual(pageByLabel(z, '2').rows.map((r) => r.text), ['locked second']);
  const p3 = pageByLabel(z, '3');
  assert.equal(p3.omitted, true);
  assert.equal(p3.continued, false);
  assert.deepEqual(p3.rows, [{ kind: 'omitted', blockId: null, text: 'OMITTED' }]);

  // 行种类与 lineIndex 归属
  const p1 = pageByLabel(z, '1').rows;
  assert.deepEqual(p1.map((r) => r.kind), ['action', 'character', 'dialogue', 'dialogue', 'more']);
  assert.equal(p1[0].lineIndex, 0); // a1 'opening'
  assert.equal(p1[2].lineIndex, 0); // d1 正文第一条
  assert.equal(p1[3].lineIndex, 1);
  const p1a = pageByLabel(z, '1A').rows;
  assert.deepEqual(p1a[0], { kind: 'character', blockId: 'd1', text: "ADA (CONT'D)" });
  assert.equal(p1a[1].lineIndex, 2);
  assert.equal(p1a[2].lineIndex, 3);
  assert.equal(p1a[3].lineIndex, 4);
  assert.equal(p1a[4].kind, 'action');
  assert.equal(p1a[4].blockId, 'a2');
  assert.equal(p1a[4].lineIndex, 0);
  // character/more/omitted 不带 lineIndex
  assert.equal('lineIndex' in p1[1], false);
  assert.equal('lineIndex' in p1[4], false);
});

test('样例修订：w1 改短后 1A 消失，基准 2/3 页内容不动', () => {
  const shorter = clone(fixture);
  shorter.windows[0].blocks = [
    { id: 'd1', kind: 'dialogue', speaker: 'ADA', text: 'line1\nline2\nline3' },
    { id: 'a2', kind: 'action', text: 'tail' },
  ];
  const s = layoutLockedScript(shorter);
  assert.equal(s.status, 'ok');
  assert.deepEqual(s.pages.map((p) => p.label), ['1', '2', '3']);
  assert.deepEqual(pageByLabel(s, '1').rows.map((r) => r.text), ['ADA', 'line1', 'line2', 'line3', 'tail']);
  const baseline = layoutLockedScript(fixture);
  assert.deepEqual(pageByLabel(s, '2').rows, pageByLabel(baseline, '2').rows);
  assert.deepEqual(pageByLabel(s, '3').rows, pageByLabel(baseline, '3').rows);
});

// ---------------------------------------------------------------------------
// 2. 台词延续标记挤占容量 / 分片硬规则
// ---------------------------------------------------------------------------

test('MORE 与 CONT’D 人物行都先扣预算：5 行页首片 6 行正文只能放 3 行+MORE', () => {
  const input = singleWindow([{ id: 'd', kind: 'dialogue', speaker: 'ADA', text: ['l0', 'l1', 'l2', 'l3', 'l4', 'l5'].join('\n') }]);
  const z = layoutLockedScript(input);
  assert.deepEqual(z.pages.map((p) => p.label), ['1', '1A']);
  assert.equal(z.pages[0].rows.length, 5); // 人物1 + 正文3 + MORE1
  assert.deepEqual(z.pages[0].rows.map((r) => r.text), ['ADA', 'l0', 'l1', 'l2', '(MORE)']);
  assert.equal(z.pages[0].rows[1].lineIndex, 0);
  assert.equal(z.pages[0].rows[3].lineIndex, 2);
  assert.equal(z.pages[1].rows.length, 4); // CONT'D 1 + 剩余 3 正文
  assert.deepEqual(z.pages[1].rows.map((r) => r.text), ["ADA (CONT'D)", 'l3', 'l4', 'l5']);
  assert.equal(z.pages[1].rows[1].lineIndex, 3);
  assert.equal(z.pages[1].rows[3].lineIndex, 5);
  // 每条正文恰好出现一次
  assert.deepEqual(z.pages.flatMap((p) => p.rows.filter((r) => r.kind === 'dialogue').map((r) => r.lineIndex)), [0, 1, 2, 3, 4, 5]);
});

test('禁止单行尾片：容量 4、剩余 4 行时切 2+MORE，尾片至少 2 行', () => {
  const input = singleWindow([
    { id: 'a', kind: 'action', text: 'x' }, // 占 1 行 -> 当前余量 4
    { id: 'd', kind: 'dialogue', speaker: 'ADA', text: 'l1\nl2\nl3\nl4' },
  ]);
  const z = layoutLockedScript(input);
  assert.deepEqual(z.pages.map((p) => p.label), ['1', '1A']);
  assert.deepEqual(z.pages[0].rows.map((r) => r.text), ['x', 'ADA', 'l1', 'l2', '(MORE)']);
  assert.deepEqual(z.pages[1].rows.map((r) => r.text), ["ADA (CONT'D)", 'l3', 'l4']);
  // 不存在只有 1 行正文的末片
  const dialoguePages = z.pages;
  for (const p of dialoguePages) {
    const bodyCount = p.rows.filter((r) => r.kind === 'dialogue').length;
    const isLastPiece = !p.rows.some((r) => r.kind === 'more');
    if (isLastPiece && p.rows.some((r) => r.kind === 'character') && p !== z.pages[0]) {
      assert.ok(bodyCount >= 2, `末片正文至少 2 行，实际 ${bodyCount}`);
    }
  }
});

test('前页只余 2 行且来 2 行台词：不放孤立人物行，整段移到续页', () => {
  const input = singleWindow([
    { id: 'a', kind: 'action', text: 'a\nb\nc' }, // 3 行 -> 余量 2
    { id: 'd', kind: 'dialogue', speaker: 'ADA', text: 'd1\nd2' },
  ]);
  const z = layoutLockedScript(input);
  assert.equal(z.status, 'ok');
  assert.deepEqual(z.pages.map((p) => p.label), ['1', '1A']);
  assert.deepEqual(z.pages[0].rows.map((r) => r.text), ['a', 'b', 'c']); // 余量留白，无人物行
  assert.deepEqual(z.pages[1].rows.map((r) => r.text), ['ADA', 'd1', 'd2']);
  assert.deepEqual(z.pages[1].rows.filter((r) => r.kind === 'dialogue').map((r) => r.lineIndex), [0, 1]);
});

test('余量 3 放不下 3 行台词时也整段移页（避免 2+1 禁拆）', () => {
  const input = singleWindow([
    { id: 'a', kind: 'action', text: 'p1\np2' }, // 余量 3
    { id: 'd', kind: 'dialogue', speaker: 'ADA', text: 'l1\nl2\nl3' },
  ]);
  const z = layoutLockedScript(input);
  assert.deepEqual(z.pages.map((p) => p.label), ['1', '1A']);
  assert.deepEqual(z.pages[0].rows.map((r) => r.text), ['p1', 'p2']);
  assert.deepEqual(z.pages[1].rows.map((r) => r.text), ['ADA', 'l1', 'l2', 'l3']);
});

test('首片仅 1 行的短台词可与人物行完整放入余量 2', () => {
  const input = singleWindow([
    { id: 'a', kind: 'action', text: 'a\nb\nc' }, // 余量 2
    { id: 'd', kind: 'dialogue', speaker: 'ADA', text: 'hi' },
  ]);
  const z = layoutLockedScript(input);
  assert.deepEqual(z.pages.map((p) => p.label), ['1']);
  assert.deepEqual(z.pages[0].rows.map((r) => r.text), ['a', 'b', 'c', 'ADA', 'hi']);
});

test('10 行台词在 pageRows=5 下产生 1 / 1A / 1B，末片 4 行完整收尾', () => {
  const lines = Array.from({ length: 10 }, (_, i) => `l${i}`);
  const input = singleWindow([{ id: 'd', kind: 'dialogue', speaker: 'ADA', text: lines.join('\n') }]);
  const z = layoutLockedScript(input);
  assert.deepEqual(z.pages.map((p) => p.label), ['1', '1A', '1B']);
  assert.deepEqual(z.pages.map((p) => p.rows.length), [5, 5, 5]);
  assert.equal(z.pages[0].rows.at(-1).text, '(MORE)');
  assert.equal(z.pages[1].rows.at(-1).text, '(MORE)');
  assert.deepEqual(z.pages[2].rows.map((r) => r.text), ["ADA (CONT'D)", 'l6', 'l7', 'l8', 'l9']);
});

test('相邻台词块各自从本人人物行开始，CONT’D 不会串成下一块的默认名', () => {
  // 20 行预算：两块短台词同页相邻，不自动加空行
  const samePage = layoutLockedScript(singleWindow([
    { id: 'd1', kind: 'dialogue', speaker: 'ADA', text: 'a\nb' },
    { id: 'd2', kind: 'dialogue', speaker: 'BOB', text: 'x\ny' },
  ], { pageRows: 20 }));
  assert.deepEqual(samePage.pages.map((p) => p.label), ['1']);
  assert.deepEqual(samePage.pages[0].rows.map((r) => r.text), ['ADA', 'a', 'b', 'BOB', 'x', 'y']);

  // 5 行预算：d1 占 3 行后余量 2，d2 的人物+2 正文需 3 行 -> 整段移 1A，人物仍是 BOB
  const moved = layoutLockedScript(singleWindow([
    { id: 'd1', kind: 'dialogue', speaker: 'ADA', text: 'a\nb' },
    { id: 'd2', kind: 'dialogue', speaker: 'BOB', text: 'x\ny' },
  ]));
  assert.deepEqual(moved.pages.map((p) => p.label), ['1', '1A']);
  assert.deepEqual(moved.pages[0].rows.map((r) => r.text), ['ADA', 'a', 'b']);
  assert.deepEqual(moved.pages[1].rows.map((r) => r.text), ['BOB', 'x', 'y']);
  assert.equal(moved.pages[1].rows[0].blockId, 'd2');
});

// ---------------------------------------------------------------------------
// 3. 窗口锁定：原页号不受前窗增删影响；OMITTED 与续页消失
// ---------------------------------------------------------------------------

test('前窗大幅增内容产生字母续页，后窗原页 label 与行对象逐字节不变', () => {
  const baseline = layoutLockedScript(fixture);
  const baseP2 = pageByLabel(baseline, '2');
  const baseP3 = pageByLabel(baseline, '3');

  const grown = clone(fixture);
  grown.windows[0].blocks.push({ id: 'big-action', kind: 'action', text: Array(80).fill('x').join('\n') });
  const z = layoutLockedScript(grown);
  assert.equal(z.status, 'ok');
  const labels = z.pages.map((p) => p.label);
  assert.ok(labels.includes('1'));
  assert.ok(labels.includes('1A'));
  // 前窗的字母页全部排在 2 之前，且没有侵占 2 的原页
  assert.ok(labels.indexOf('2') > labels.filter((l) => l.startsWith('1') && l !== '1' && /^1[A-Z]$/.test(l)).length);
  assert.deepEqual(pageByLabel(z, '2'), baseP2);
  assert.deepEqual(pageByLabel(z, '3'), baseP3);
  assert.deepEqual(z.pages.filter((p) => p.windowId === 'w2').map((p) => p.label), ['2']);
  assert.deepEqual(z.pages.filter((p) => p.windowId === 'w3').map((p) => p.label), ['3']);
});

test('前窗删空 -> 基准页保留 OMITTED，后窗 2/3 不动', () => {
  const baseline = layoutLockedScript(fixture);
  const emptied = clone(fixture);
  emptied.windows[0].blocks = [];
  const z = layoutLockedScript(emptied);
  assert.deepEqual(z.pages.map((p) => p.label), ['1', '2', '3']);
  const p1 = pageByLabel(z, '1');
  assert.equal(p1.omitted, true);
  assert.deepEqual(p1.rows, [{ kind: 'omitted', blockId: null, text: 'OMITTED' }]);
  assert.deepEqual(pageByLabel(z, '2'), pageByLabel(baseline, '2'));
  assert.deepEqual(pageByLabel(z, '3'), pageByLabel(baseline, '3'));
});

test('续页随内容缩短而消失，且不保留任何空续页', () => {
  const rich = makeInput({
    windows: [
      { id: 'w1', number: 1, blocks: [{ id: 'd', kind: 'dialogue', speaker: 'ADA', text: Array(10).fill('l').join('\n') }] },
      { id: 'w2', number: 2, blocks: [{ id: 'a', kind: 'action', text: 'second' }] },
    ],
  });
  const richLayout = layoutLockedScript(rich);
  assert.deepEqual(richLayout.pages.map((p) => p.label), ['1', '1A', '1B', '2']);

  const slim = clone(rich);
  slim.windows[0].blocks = [{ id: 'd', kind: 'dialogue', speaker: 'ADA', text: 'a\nb\nc' }];
  const slimLayout = layoutLockedScript(slim);
  assert.deepEqual(slimLayout.pages.map((p) => p.label), ['1', '2']);
  assert.deepEqual(pageByLabel(slimLayout, '2').rows.map((r) => r.text), ['second']);

  for (const p of richLayout.pages) assert.ok(p.rows.length > 0, '自动续页不应为空');
  for (const p of slimLayout.pages) assert.ok(p.rows.length > 0);
});

test('只含空动作块的窗口不是 OMITTED，空字符串明确占一行', () => {
  const input = singleWindow([{ id: 'empty-a', kind: 'action', text: '' }]);
  const z = layoutLockedScript(input);
  assert.equal(z.status, 'ok');
  assert.equal(z.pages.length, 1);
  assert.equal(z.pages[0].omitted, false);
  assert.deepEqual(z.pages[0].rows, [{ kind: 'action', blockId: 'empty-a', text: '', lineIndex: 0 }]);
});

test('原号不连续时不推测缺号，也不重编号', () => {
  // 与固定 consumer 的 move 用例同形：7 号窗内动作 3 行后台词整段移到 7A
  const input = makeInput({
    windows: [
      { id: 'wa', number: 7, blocks: [
        { id: 'a', kind: 'action', text: 'a\nb\nc' },
        { id: 'd', kind: 'dialogue', speaker: 'ADA', text: 'one\ntwo' },
      ] },
      { id: 'wb', number: 42, blocks: [] },
    ],
  });
  const z = layoutLockedScript(input);
  assert.deepEqual(z.pages.map((p) => p.label), ['7', '7A', '42']);
  assert.deepEqual(pageByLabel(z, '7A').rows.map((r) => r.text), ['ADA', 'one', 'two']);
  assert.equal(pageByLabel(z, '42').omitted, true);
});

// ---------------------------------------------------------------------------
// 4. 硬折行（Unicode 标量格）与空行
// ---------------------------------------------------------------------------

test('超长行按标量硬折：16 个 emoji + x 在 columns=16 下折成 16 emoji 与 x', () => {
  const z = layoutLockedScript(singleWindow([{ id: 'a', kind: 'action', text: '😀'.repeat(16) + 'x' }]));
  assert.deepEqual(z.pages[0].rows.map((r) => r.text), ['😀'.repeat(16), 'x']);
  assert.deepEqual(z.pages[0].rows.map((r) => r.lineIndex), [0, 1]);
});

test('硬折按 Unicode 标量而非 UTF-16 单元或词（wrapHard 单元 + 合法 columns 布局）', () => {
  // 小列宽直接测折行原语（公开输入 columns 合法范围为 16..40）
  assert.deepEqual(wrapHard('abcde', 4), ['abcd', 'e']);
  assert.deepEqual(wrapHard('😀😀😀', 2), ['😀😀', '😀']);
  assert.deepEqual(wrapHard('a😀b', 2), ['a😀', 'b']);
  assert.deepEqual(wrapHard('a\n\nb\n', 16), ['a', '', 'b', '']);

  // 经由 layoutLockedScript：17 个 ASCII 标量在 columns=16 下硬折为 16+1
  const z = layoutLockedScript(singleWindow([{ id: 'a', kind: 'action', text: 'a'.repeat(17) }]));
  assert.equal(z.status, 'ok');
  assert.deepEqual(z.pages[0].rows.map((r) => r.text), ['a'.repeat(16), 'a']);
});

test('LF 先分逻辑行：空逻辑行与末尾 LF 保留为空行', () => {
  const z = layoutLockedScript(singleWindow([{ id: 'a', kind: 'action', text: 'a\n\nb\n' }], { pageRows: 20 }));
  assert.deepEqual(z.pages[0].rows.map((r) => r.text), ['a', '', 'b', '']);
  assert.deepEqual(z.pages[0].rows.map((r) => r.lineIndex), [0, 1, 2, 3]);

  const d = layoutLockedScript(singleWindow([{ id: 'd', kind: 'dialogue', speaker: 'ADA', text: 'l1\n' }], { pageRows: 20 }));
  const body = d.pages[0].rows.filter((r) => r.kind === 'dialogue');
  assert.deepEqual(body.map((r) => r.text), ['l1', '']);
  assert.deepEqual(body.map((r) => r.lineIndex), [0, 1]);

  const blankInDialogue = layoutLockedScript(singleWindow([{ id: 'd', kind: 'dialogue', speaker: 'ADA', text: 'a\n\nb' }], { pageRows: 20 }));
  assert.deepEqual(blankInDialogue.pages[0].rows.filter((r) => r.kind === 'dialogue').map((r) => r.text), ['a', '', 'b']);
});

test('speaker 长度按 columns-9 约束，续人物行恰好不超 columns 格', () => {
  const ok = layoutLockedScript(singleWindow([
    { id: 'd', kind: 'dialogue', speaker: 'ABCDEFG', text: Array(6).fill('l').join('\n') }, // 6 行 -> 分片到续页
  ]));
  assert.equal(ok.status, 'ok');
  const cont = ok.pages[1].rows.find((r) => r.kind === 'character');
  assert.equal(cont.text, "ABCDEFG (CONT'D)");
  assert.equal([...cont.text].length, 16);

  const bad = layoutLockedScript(singleWindow([{ id: 'd', kind: 'dialogue', speaker: 'ABCDEFGH', text: 'x' }]));
  assert.equal(bad.status, 'invalid');
  assert.ok(bad.errors.some((e) => e.path === 'windows[0].blocks[0].speaker'));
});

// ---------------------------------------------------------------------------
// 5. limit 与 invalid 边界
// ---------------------------------------------------------------------------

test('136 个动作行在 pageRows=5 下需要第 27 张续页 -> status=limit 且不发布页', () => {
  const over = layoutLockedScript({
    columns: 16, pageRows: 5,
    windows: [{ id: 'w', number: 1, blocks: [{ id: 'a', kind: 'action', text: Array(136).fill('x').join('\n') }] }],
  });
  assert.equal(over.status, 'limit');
  assert.deepEqual(over.pages, []);
  assert.ok(over.errors[0].message.includes('w'));
  assert.ok(over.errors[0].path.includes('windows[0]'));
});

test('校验失败覆盖字段/尺寸/ID/文本/数量边界，且不修改输入', () => {
  const cases = [
    ['pageRows 下限', { ...fixture, pageRows: 3 }, 'pageRows'],
    ['pageRows 上限', { ...fixture, pageRows: 21 }, 'pageRows'],
    ['columns 下限', { ...fixture, columns: 15 }, 'columns'],
    ['columns 上限', { ...fixture, columns: 41 }, 'columns'],
    ['windows 空', makeInput({ windows: [] }), 'windows'],
    ['windows 过多', makeInput({ windows: Array.from({ length: 9 }, (_, i) => ({ id: `w${i}`, number: i + 1, blocks: [] })) }), 'windows'],
    ['number 越界', singleWindow([], { number: 1000 }), 'number'],
    ['number 重复', makeInput({ windows: [{ id: 'w1', number: 1, blocks: [] }, { id: 'w2', number: 1, blocks: [] }] }), 'number'],
    ['number 非递增', makeInput({ windows: [{ id: 'w1', number: 1, blocks: [] }, { id: 'w2', number: 3, blocks: [] }, { id: 'w3', number: 2, blocks: [] }] }), 'number'],
    ['window id 重复', makeInput({ windows: [{ id: 'dup', number: 1, blocks: [] }, { id: 'dup', number: 2, blocks: [] }] }), 'windows[1].id'],
    ['block id 重复', makeInput({ windows: [{ id: 'w1', number: 1, blocks: [{ id: 'dup', kind: 'action', text: 'a' }] }, { id: 'w2', number: 2, blocks: [{ id: 'dup', kind: 'action', text: 'b' }] }] }), 'windows[1].blocks[0].id'],
    ['未知 kind', singleWindow([{ id: 'b', kind: 'scene', text: 'x' }]), 'kind'],
    ['台词 text 空', singleWindow([{ id: 'd', kind: 'dialogue', speaker: 'ADA', text: '' }]), 'text'],
    ['speaker 空', singleWindow([{ id: 'd', kind: 'dialogue', speaker: '', text: 'hi' }]), 'speaker'],
    ['TAB 非法', singleWindow([{ id: 'a', kind: 'action', text: 'a\tb' }]), 'text'],
    ['CR 非法', singleWindow([{ id: 'a', kind: 'action', text: 'a\rb' }]), 'text'],
    ['NUL 非法', singleWindow([{ id: 'a', kind: 'action', text: 'a\0b' }]), 'text'],
    ['孤立代理项', singleWindow([{ id: 'a', kind: 'action', text: 'a\uD800b' }]), 'text'],
    ['块数超 16', singleWindow(Array.from({ length: 17 }, (_, i) => ({ id: `b${i}`, kind: 'action', text: 'x' }))), 'blocks'],
    ['文本标量超 4096', singleWindow([{ id: 'a', kind: 'action', text: 'x'.repeat(4097) }]), 'windows'],
  ];

  for (const [name, input, pathFragment] of cases) {
    const snapshot = clone(input);
    const r = layoutLockedScript(input);
    assert.equal(r.status, 'invalid', `应判 invalid: ${name}`);
    assert.deepEqual(r.pages, [], `invalid 不发布页: ${name}`);
    assert.ok(r.errors.length > 0, `${name}: 应有 errors`);
    assert.ok(r.errors.some((e) => e.path.includes(pathFragment)), `${name}: errors 路径应包含 ${pathFragment}，实际 ${JSON.stringify(r.errors.map((e) => e.path))}`);
    assert.deepEqual(input, snapshot, `${name}: 布局不得修改输入`);
  }

  assert.equal(layoutLockedScript(null).status, 'invalid');
  assert.equal(layoutLockedScript([1, 2, 3]).status, 'invalid');
  assert.equal(layoutLockedScript({ columns: 16, pageRows: 5 }).status, 'invalid');
});

test('invalid 之后改回合法输入可正常布局（编辑不被错误状态锁死）', () => {
  const state = createEditorState(clone(fixture));
  const good = layoutLockedScript(state.draft);
  assert.equal(good.status, 'ok');

  state.setSetting('pageRows', 3);
  assert.equal(layoutLockedScript(state.draft).status, 'invalid');
  state.setSetting('pageRows', 5);
  const again = layoutLockedScript(state.draft);
  assert.equal(again.status, 'ok');
  assert.deepEqual(again.pages, good.pages);

  // 即使草稿带非法字段，继续编辑段落也不抛异常，修正后恢复
  state.checkpoint();
  state.setBlockField('w1', 'a1', 'text', 'revised opening');
  assert.equal(layoutLockedScript(state.draft).status, 'ok');
  state.undo();
  assert.deepEqual(layoutLockedScript(state.draft).pages, good.pages);
});

// ---------------------------------------------------------------------------
// 6. 编辑状态：撤销后页序与内容一起恢复；对比
// ---------------------------------------------------------------------------

test('撤销段落删除/长文编辑后，布局页序与行内容整体回到快照', () => {
  const state = createEditorState(clone(fixture));
  const before = layoutLockedScript(state.draft);

  // 删除 a1（opening）：首页第一行变为 ADA
  state.removeBlock('w1', 'a1');
  const removed = layoutLockedScript(state.draft);
  assert.notDeepEqual(removed.pages, before.pages);
  assert.equal(removed.pages[0].rows[0].text, 'ADA');

  assert.equal(state.undo(), true);
  assert.deepEqual(layoutLockedScript(state.draft).pages, before.pages, '撤销删除必须连页序一起恢复');
  assert.equal(state.view().canRedo, true);
  assert.equal(state.redo(), true);
  assert.deepEqual(layoutLockedScript(state.draft).pages, removed.pages);
  state.undo(); // 回到 before

  // 实时把 a1 改成超长动作（focus 时已 checkpoint 的等价路径）
  state.checkpoint();
  state.setBlockField('w1', 'a1', 'text', Array(60).fill('x').join('\n'));
  const grown = layoutLockedScript(state.draft);
  assert.ok(grown.pages.length > before.pages.length, '长文应产生更多页');
  state.undo();
  assert.deepEqual(layoutLockedScript(state.draft).pages, before.pages, '撤销长文编辑后页序与内容恢复');
});

test('动作逐行拆分是一个撤销步；再撤销新增块回到初始', () => {
  const state = createEditorState(clone(fixture));
  const before = layoutLockedScript(state.draft);
  const newId = state.addBlock('w1', 'action');
  state.setBlockField('w1', newId, 'text', 'x\ny\nz');
  const withBlock = layoutLockedScript(state.draft);
  assert.ok(state.draft.windows[0].blocks.some((b) => b.id === newId && b.text === 'x\ny\nz'));

  state.splitActionIntoLines('w1', newId);
  const win = state.draft.windows[0];
  const splitBlocks = win.blocks.filter((b) => ['x', 'y', 'z'].includes(b.text) && b.kind === 'action');
  assert.equal(splitBlocks.length, 3);
  // 行文本序列不变（归属块变细）
  const afterSplit = layoutLockedScript(state.draft);
  assert.deepEqual(afterSplit.pages.map((p) => p.rows.map((r) => r.text)).flat(), withBlock.pages.map((p) => p.rows.map((r) => r.text)).flat());

  state.undo(); // 撤销拆分 -> 单个多行块
  const restoredBlock = state.draft.windows[0].blocks.find((b) => b.id === newId);
  assert.ok(restoredBlock && restoredBlock.text === 'x\ny\nz');

  state.undo(); // 撤销新增 -> 初始
  assert.deepEqual(layoutLockedScript(state.draft).pages, before.pages);
  assert.equal(state.undo(), false);
});

test('diffScripts 能识别设置/增删改；markSaved/reopen 更新比较基线', () => {
  const state = createEditorState(clone(fixture));
  assert.equal(state.view().dirty, false);

  state.setSetting('columns', 20);
  state.setBlockField('w1', 'd1', 'speaker', 'ADA2');
  const addedId = state.addBlock('w2', 'action');
  state.removeBlock('w2', 'a3'); // 删除 w2 原有动作段 'locked second'
  const changes = diffScripts(state.draft, state.saved);
  assert.ok(changes.some((c) => c.type === 'setting' && c.field === 'columns' && c.to === 20));
  assert.ok(changes.some((c) => c.type === 'block-change' && c.blockId === 'd1' && c.fields.some((f) => f.field === 'speaker' && f.to === 'ADA2')));
  assert.ok(changes.some((c) => c.type === 'block-add' && c.blockId === addedId && c.windowId === 'w2'));
  assert.ok(changes.some((c) => c.type === 'block-remove' && c.blockId === 'a3' && c.windowId === 'w2'));
  assert.equal(state.view().dirty, true);

  const savedInput = clone(state.draft);
  const savedLayout = layoutLockedScript(savedInput);
  assert.equal(savedLayout.status, 'ok'); // columns=20 合法
  state.markSaved(savedInput, 7);
  assert.equal(state.view().dirty, false);
  assert.equal(state.revision, 7);
  assert.deepEqual(diffScripts(state.draft, state.saved), []);

  // reopen 丢弃草稿与历史
  state.setSetting('pageRows', 9);
  assert.equal(state.view().canUndo, true);
  state.reopen(clone(fixture), 8);
  assert.equal(state.revision, 8);
  assert.equal(state.view().canUndo, false);
  assert.deepEqual(state.draft, fixture);
});

// ---------------------------------------------------------------------------
// 7. 打印 HTML 与 core 同序、转义安全
// ---------------------------------------------------------------------------

test('renderPrintHtml 的行序与 layout.pages 完全一致，标签按页序', () => {
  const layout = layoutLockedScript(fixture);
  const html = renderPrintHtml(layout, { title: 't' });
  assert.deepEqual(extractPrintLabels(html), ['1', '1A', '2', '3']);
  assert.deepEqual(extractPrintRowTexts(html), flatTexts(layout));
  assert.ok(html.includes('data-window-id="w1"'));
  assert.ok(html.includes('data-omitted="1"'));
  assert.ok(html.includes("CONT&#39;D")); // 撇号被 HTML 转义，提取时还原
  assert.ok(extractPrintRowTexts(html).some((t) => t === "ADA (CONT'D)"));
});

test('打印 HTML 转义危险文本且提取后还原原文', () => {
  const input = singleWindow([{ id: 'a', kind: 'action', text: '<script>alert(1)</script> & "q"' }], { columns: 40, pageRows: 20 });
  const layout = layoutLockedScript(input);
  const html = renderPrintHtml(layout);
  assert.ok(!html.includes('<script>alert(1)</script>'));
  assert.ok(html.includes('&lt;script&gt;'));
  assert.deepEqual(extractPrintRowTexts(html), flatTexts(layout));
});

// ---------------------------------------------------------------------------
// 8. HTTP 处理器：保存 / 重开 / 打印行序一致（进程内，无需端口）
// ---------------------------------------------------------------------------

const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'locked-task-'));
after(() => {
  fs.rmSync(tmpDir, { recursive: true, force: true });
});

function mockRequest({ method = 'GET', url = '/', body } = {}) {
  const listeners = { data: [], end: [], error: [] };
  const req = {
    method,
    url,
    headers: { 'content-type': 'application/json' },
    on(event, fn) {
      (listeners[event] ??= []).push(fn);
      return req;
    },
    destroy() {},
  };
  queueMicrotask(() => {
    if (body !== undefined) {
      const payload = Buffer.from(typeof body === 'string' ? body : JSON.stringify(body), 'utf8');
      for (const fn of listeners.data) fn(payload);
    }
    for (const fn of listeners.end) fn();
  });
  return req;
}

function mockResponse() {
  return {
    statusCode: 200,
    headers: {},
    headersSent: false,
    chunks: [],
    writeHead(status, headers = {}) {
      this.statusCode = status;
      Object.assign(this.headers, headers);
      this.headersSent = true;
    },
    setHeader(key, value) {
      this.headers[key] = value;
    },
    end(chunk) {
      if (chunk != null) this.chunks.push(Buffer.isBuffer(chunk) ? chunk : Buffer.from(String(chunk), 'utf8'));
      this.ended = true;
    },
  };
}

async function callHandler(handler, options) {
  const req = mockRequest(options);
  const res = mockResponse();
  await handler(req, res);
  await new Promise((resolve) => setImmediate(resolve));
  const raw = Buffer.concat(res.chunks).toString('utf8');
  let json = null;
  try {
    json = JSON.parse(raw);
  } catch {
    /* 非 JSON（如打印 HTML / 静态文件） */
  }
  return { status: res.statusCode, headers: res.headers, raw, json };
}

test('HTTP 保存 -> 重开 -> /api/print 行序与 core 布局一致；无效保存不落盘', async () => {
  const store = createStore(tmpDir, { seed: clone(fixture) });
  const handler = createRequestHandler(store);

  // 初始读取（服务端用公开 fixture 播种，修订号 1）
  const initial = await callHandler(handler, { method: 'GET', url: '/api/script' });
  assert.equal(initial.status, 200);
  assert.equal(initial.json.revision, 1);
  assert.deepEqual(initial.json.input, fixture);

  // 保存修订 2：consumer 中的缩短稿
  const shorter = clone(fixture);
  shorter.windows[0].blocks = [
    { id: 'd1', kind: 'dialogue', speaker: 'ADA', text: 'line1\nline2\nline3' },
    { id: 'a2', kind: 'action', text: 'tail' },
  ];
  const saved = await callHandler(handler, { method: 'PUT', url: '/api/script', body: { input: shorter } });
  assert.equal(saved.status, 200);
  assert.equal(saved.json.ok, true);
  assert.equal(saved.json.revision, 2);
  assert.deepEqual(saved.json.input, shorter);

  // 重新打开：从“服务端”再读一次
  const reopened = await callHandler(handler, { method: 'GET', url: '/api/script' });
  assert.equal(reopened.json.revision, 2);
  assert.deepEqual(reopened.json.input, shorter);

  // 打印路由：行序必须等于对重开稿跑 core 的结果
  const print = await callHandler(handler, { method: 'GET', url: '/api/print' });
  assert.equal(print.status, 200);
  assert.ok(print.headers['content-type'].includes('text/html'));
  const expectedLayout = layoutLockedScript(reopened.json.input);
  assert.equal(expectedLayout.status, 'ok');
  assert.deepEqual(extractPrintLabels(print.raw), expectedLayout.pages.map((p) => p.label));
  assert.deepEqual(extractPrintRowTexts(print.raw), flatTexts(expectedLayout));

  // 无效草稿被拒：422 + errors，当前版本仍是修订 2
  const bad = await callHandler(handler, { method: 'PUT', url: '/api/script', body: { input: { ...fixture, pageRows: 3 } } });
  assert.equal(bad.status, 422);
  assert.equal(bad.json.ok, false);
  assert.ok(bad.json.errors.some((e) => e.path === 'pageRows'));
  const still = await callHandler(handler, { method: 'GET', url: '/api/script' });
  assert.equal(still.json.revision, 2);
  assert.deepEqual(still.json.input, shorter);

  // 保存回完整 fixture -> 打印行序恢复为样例四页
  const restored = await callHandler(handler, { method: 'PUT', url: '/api/script', body: { input: clone(fixture) } });
  assert.equal(restored.json.revision, 3);
  const print2 = await callHandler(handler, { method: 'GET', url: '/api/print' });
  const layout2 = layoutLockedScript(fixture);
  assert.deepEqual(extractPrintLabels(print2.raw), ['1', '1A', '2', '3']);
  assert.deepEqual(extractPrintRowTexts(print2.raw), flatTexts(layout2));
  assert.ok(print2.raw.includes('OMITTED'));
});

test('持久化跨存储实例：重新 createStore 从磁盘读回修订', () => {
  const anotherDir = fs.mkdtempSync(path.join(os.tmpdir(), 'locked-store-'));
  after(() => fs.rmSync(anotherDir, { recursive: true, force: true }));
  const s1 = createStore(anotherDir, { seed: clone(fixture) });
  const r = s1.save({ ...clone(fixture), columns: 24 });
  assert.equal(r.ok, true);
  assert.equal(r.revision, 2);
  const s2 = createStore(anotherDir); // 无 seed：文件已存在，必须读盘而非重新播种
  assert.equal(s2.revision, 2);
  assert.equal(s2.input.columns, 24);
});

test('静态路由与模块路由可由同一处理器提供，未知路由 404', async () => {
  const store = createStore(tmpDir, { seed: clone(fixture) });
  const handler = createRequestHandler(store);

  const index = await callHandler(handler, { method: 'GET', url: '/' });
  assert.equal(index.status, 200);
  assert.ok(index.headers['content-type'].includes('text/html'));
  assert.ok(index.raw.includes('id="papers"'));
  assert.ok(index.raw.includes('/app.js'));

  const core = await callHandler(handler, { method: 'GET', url: '/core.mjs' });
  assert.equal(core.status, 200);
  assert.ok(core.headers['content-type'].includes('javascript'));
  assert.ok(core.raw.includes('export function layoutLockedScript'));

  const app = await callHandler(handler, { method: 'GET', url: '/app.js' });
  assert.equal(app.status, 200);
  assert.ok(app.raw.includes("from '/core.mjs'"));

  const editorMod = await callHandler(handler, { method: 'GET', url: '/editor.mjs' });
  assert.equal(editorMod.status, 200);
  assert.ok(editorMod.headers['content-type'].includes('javascript'));
  assert.ok(editorMod.raw.includes('createEditorState'));

  const printMod = await callHandler(handler, { method: 'GET', url: '/print.mjs' });
  assert.equal(printMod.status, 200);
  assert.ok(printMod.raw.includes('renderPrintHtml'));

  const css = await callHandler(handler, { method: 'GET', url: '/styles.css' });
  assert.equal(css.status, 200);
  assert.ok(css.headers['content-type'].includes('text/css'));

  const missing = await callHandler(handler, { method: 'GET', url: '/no-such-route' });
  assert.equal(missing.status, 404);

  const badJson = await callHandler(handler, { method: 'PUT', url: '/api/script', body: '{not json' });
  assert.equal(badJson.status, 400);
});

test('/api/layout 暴露派生布局；limit 版本返回 422 而非半套页', async () => {
  const store = createStore(tmpDir, { seed: clone(fixture) });
  const handler = createRequestHandler(store);
  const layoutResp = await callHandler(handler, { method: 'GET', url: '/api/layout' });
  assert.equal(layoutResp.status, 200);
  assert.equal(layoutResp.json.layout.status, 'ok');
  assert.deepEqual(layoutResp.json.layout.pages.map((p) => p.label), ['1', '1A', '2', '3']);

  const limitInput = {
    columns: 16, pageRows: 5,
    windows: [{ id: 'w', number: 1, blocks: [{ id: 'a', kind: 'action', text: Array(136).fill('x').join('\n') }] }],
  };
  const saveLimit = await callHandler(handler, { method: 'PUT', url: '/api/script', body: { input: limitInput } });
  // 输入本身合法（数量边界内），保存成功；布局阶段才 limit
  assert.equal(saveLimit.status, 200);
  const printLimit = await callHandler(handler, { method: 'GET', url: '/api/print' });
  assert.equal(printLimit.status, 422);
  assert.equal(printLimit.json.status, 'limit');
  assert.deepEqual(printLimit.json.layout?.pages ?? [], []);
});
