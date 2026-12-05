// 主控制器集成测试：在 DOM/fetch/localStorage 模拟下走完整工作台流程。

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { createCanvas, installWindow, createDocument, createLocalStorage, installBrowserMocks } from './mocks/dom.js';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const fixture = JSON.parse(await readFile(path.join(root, 'fixtures', 'workbench.json'), 'utf8'));

installWindow();
const glCanvas = createCanvas();
const c2dCanvas = createCanvas();
const document = createDocument(glCanvas, c2dCanvas);
const localStorage = createLocalStorage();
installBrowserMocks(fixture, { document, localStorage });

const { app, appReady } = await import('../src/ui/app.js');
await appReady;

test('init：三个裁片全部展开，接缝与翻转高亮已建立', () => {
  assert.equal(app.posed.size, 3);
  assert.equal(app.seams.length, 1);
  const sIntr = app.intrinsics.get('S');
  assert.ok(sIntr.triReport.some((r) => r.flip));
  // 默认活动片是 A；切到翻转片后侧栏应显示翻转统计。
  app.setActivePanel('S');
  assert.ok(document.getElementById('sidebar').innerHTML.includes('翻转三角形：1'));
  // 标签按钮由 appendChild 注入（模拟环境不渲染子节点），这里直接核对应用侧裁片数据。
  assert.ok(app.fixture.panels.some((p) => p.id === 'S'));
  app.setActivePanel('A');
});

test('移动 B 的锚点：只重算 B，A 坐标逐点不变，接缝差异更新', () => {
  const beforeA = new Map([...app.posed.get('A').positions].map(([k, v]) => [k, v.slice()]));
  const gapBefore = app.seamReport.mean;
  const psB = app.state.panels.find((p) => p.id === 'B');
  // 锚点 0 不动时 t=0 偏差恒定，旋转改变的是中段/均值，故比对 mean。
  const target = [psB.anchorTargets[1][0] + 20, psB.anchorTargets[1][1] + 30];
  app.moveAnchor('B', 1, target);
  let untouched = true;
  for (const [k, v] of beforeA) {
    const w = app.posed.get('A').positions.get(k);
    if (Math.abs(v[0] - w[0]) > 1e-12 || Math.abs(v[1] - w[1]) > 1e-12) untouched = false;
  }
  assert.ok(untouched);
  assert.notEqual(app.seamReport.mean, gapBefore);
  // 已自动持久化到 localStorage。
  assert.ok(localStorage.getItem('shoe-last-workbench-v1').includes('"id": "B"'));
});

test('锚1 拖动是平移：两个锚点目标同步移动', () => {
  const ps = app.state.panels.find((p) => p.id === 'A');
  const old = ps.anchorTargets.map((t) => t.slice());
  app.moveAnchor('A', 0, [old[0][0] + 15, old[0][1] - 10]);
  assert.ok(Math.abs(ps.anchorTargets[0][0] - (old[0][0] + 15)) < 1e-12);
  assert.ok(Math.abs(ps.anchorTargets[1][0] - (old[1][0] + 15)) < 1e-12);
  assert.ok(Math.abs(ps.anchorTargets[1][1] - (old[1][1] - 10)) < 1e-12);
});

test('翻片：标记切换、材料面显示反面，二维裁片数据带 turnedOver', () => {
  app.setActivePanel('B');
  app.toggleTurnOver();
  const psB = app.state.panels.find((p) => p.id === 'B');
  assert.equal(psB.turnedOver, true);
  assert.ok(document.getElementById('sidebar').innerHTML.includes('反面（翻片）'));
});

test('保存到文件序列化的工作区可重新载入，接缝差异完全复现', async () => {
  const gapNow = app.seamReport;
  // saveToFile 依赖 Blob/URL（已模拟），确保不抛错。
  assert.doesNotThrow(() => app.saveToFile());
  const saved = localStorage.getItem('shoe-last-workbench-v1');
  const fileInput = document.getElementById('fileInput');
  Object.assign(fileInput, { files: [{ text: async () => saved }], value: '' });
  await app.loadFromFile({ target: fileInput });
  assert.equal(app.state.panels.find((p) => p.id === 'B').turnedOver, true);
  assert.ok(Math.abs(app.seamReport.max - gapNow.max) < 1e-12);
});

test('切换活动裁片会更新二维活动态与三维高亮', () => {
  app.setActivePanel('S');
  assert.equal(app.activePanelId, 'S');
  const flipCount = app.intrinsics.get('S').triReport.filter((r) => r.flip || r.conflict).length;
  assert.equal(glCanvas.getContext('webgl').drawCalls.filter((d) => d.what === 'elements').length >= 2, true);
  assert.ok(flipCount >= 1);
});
