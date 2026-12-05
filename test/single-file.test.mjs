/* 验证单文件离线版：从 dist HTML 提取内联脚本，在 DOM 桩里执行，
 * 确认 file:// 双击场景下的应用能启动并完成一次编辑。 */

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { execSync } from 'node:child_process';
import vm from 'node:vm';
import { installDom } from './dom-stub.mjs';

test('构建脚本生成单文件 HTML 且无模块脚本', () => {
  execSync('node tools/build-single.mjs', { cwd: new URL('..', import.meta.url) });
  const html = readFileSync(new URL('../dist/oral-motor-board.html', import.meta.url), 'utf8');
  assert.ok(!html.includes('<script type="module">'), '不应残留需要 HTTP 的模块脚本');
  assert.ok(html.includes('口腔动作教学板'));
  assert.ok(/<script>[\s\S]*boot\(\);[\s\S]*<\/script>/.test(html), '应内联打包脚本并调用 boot');
});

test('单文件脚本在 DOM 桩中可启动并切换视图', () => {
  const html = readFileSync(new URL('../dist/oral-motor-board.html', import.meta.url), 'utf8');
  const m = html.match(/<script>([\s\S]*?)<\/script>/);
  assert.ok(m, '缺少内联脚本');
  const { byId } = installDom(html);

  // 在同一个全局上下文里执行经典脚本（模拟 file:// 双击）。
  const sandbox = {
    document: globalThis.document,
    window: globalThis.window,
    localStorage: globalThis.localStorage,
    console,
    setTimeout,
    clearTimeout,
    setInterval,
    clearInterval,
    Blob: globalThis.Blob,
    URL: globalThis.URL,
    FileReader: globalThis.FileReader,
    confirm: () => true,
  };
  sandbox.window.localStorage = globalThis.localStorage;
  vm.createContext(sandbox);
  vm.runInContext(m[1], sandbox, { filename: 'oral-motor-board.inline.js' });

  const stage = byId.get('stage');
  assert.ok(stage.innerHTML.includes('<svg'), '启动后应出现 SVG 舞台');
  assert.ok(byId.get('pose-list').innerHTML.includes('[t]'));

  // 直接点按钮切换正面镜像视图
  byId.get('btn-view-front').dispatch('click');
  assert.ok(byId.get('stage').innerHTML.includes('正面镜像口部视图'));
  assert.ok(byId.get('pose-detail').innerHTML.includes('学生右'));
});
