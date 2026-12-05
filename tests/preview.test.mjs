// 预览服务器路由测试：只暴露应用页面与开发输入，拒绝目录穿越。
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { resolveRoute, createPreviewServer } from '../tools/preview.mjs';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

test('应用页面与开发输入都有路由，且文件确实存在', async () => {
  const ok = [
    ['/', 'index.html'],
    ['/src/app.js', 'src/app.js'],
    ['/src/chemistry.js', 'src/chemistry.js'],
    ['/src/solver.js', 'src/solver.js'],
    ['/src/project.js', 'src/project.js'],
    ['/src/examples-data.js', 'src/examples-data.js'],
    ['/css/style.css', 'css/style.css'],
    ['/examples/resource-competition.json', 'examples/resource-competition.json'],
    ['/examples/serial-dilution.json', 'examples/serial-dilution.json'],
    ['/sample.json', 'fixtures/sample.json'],
    ['/request.txt', 'REQUEST.md'],
  ];
  for (const [url, rel] of ok) {
    const route = resolveRoute(url);
    assert.ok(route, `缺少路由 ${url}`);
    assert.equal(route[0], rel);
    await readFile(path.join(root, route[0])); // 文件必须可读
  }
});

test('目录穿越与未授权路径被拒绝', () => {
  for (const bad of ['/../etc/passwd', '/src/../package.json', '/package.json', '/tests/helpers.mjs', '/../..']) {
    assert.equal(resolveRoute(bad), null, `应拒绝 ${bad}`);
  }
});

test('服务器工厂返回 http.Server（不监听端口）', () => {
  const srv = createPreviewServer();
  assert.equal(typeof srv.listen, 'function');
  assert.equal(typeof srv.close, 'function');
});
