// 预览服务器测试：不绑定套接字（沙箱内禁止 listen），
// 直接用模拟 req/res 调用导出的 handler，验证白名单路由、MIME 与目录穿越拦截。

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { resolveTarget, contentType, handler } from '../tools/preview.mjs';

function callHandler(url) {
  return new Promise((resolve) => {
    const headers = {};
    const chunks = [];
    const res = {
      statusCode: 200,
      writeHead(code, h = {}) { this.statusCode = code; Object.assign(headers, h); },
      end(body) {
        if (body) chunks.push(Buffer.from(body));
        resolve({ statusCode: this.statusCode, headers, body: Buffer.concat(chunks) });
      },
    };
    handler({ url }, res);
  });
}

test('白名单路由解析到仓库内文件', () => {
  assert.equal(resolveTarget('/'), 'web/index.html');
  assert.equal(resolveTarget('/sample.json'), 'fixtures/sample.json');
  assert.equal(resolveTarget('/request.txt'), 'REQUEST.md');
  assert.equal(resolveTarget('/web/app.mjs'), 'web/app.mjs');
  assert.equal(resolveTarget('/src/simulator.mjs'), 'src/simulator.mjs');
  assert.equal(resolveTarget('/tests/materials/period.mjs'), 'tests/materials/period.mjs');
});

test('拒绝目录穿越与非白名单路径', () => {
  for (const bad of [
    '/web/../package.json',
    '/web/../../etc/passwd',
    '/.git/config',
    '/tools/preview.mjs',
    '/fixtures/sample.json',
    '/unknown',
  ]) {
    assert.equal(resolveTarget(bad), null, `${bad} 应被拒绝`);
  }
});

test('MIME 类型映射', () => {
  assert.equal(contentType('a/app.mjs'), 'text/javascript; charset=utf-8');
  assert.equal(contentType('a/styles.css'), 'text/css; charset=utf-8');
  assert.equal(contentType('a/index.html'), 'text/html; charset=utf-8');
  assert.equal(contentType('a/sample.json'), 'application/json; charset=utf-8');
});

test('handler 对白名单文件返回 200 与正确 Content-Type', async () => {
  const cases = [
    ['/', 'text/html; charset=utf-8'],
    ['/web/app.mjs', 'text/javascript; charset=utf-8'],
    ['/web/styles.css', 'text/css; charset=utf-8'],
    ['/sample.json', 'application/json; charset=utf-8'],
  ];
  for (const [url, type] of cases) {
    const r = await callHandler(url);
    assert.equal(r.statusCode, 200, url);
    assert.equal(r.headers['Content-Type'], type, url);
    assert.ok(r.body.length > 0, `${url} 内容非空`);
  }
});

test('handler 对穿越与未知路径返回 404', async () => {
  for (const url of ['/web/../package.json', '/.git/config', '/nope']) {
    const r = await callHandler(url);
    assert.equal(r.statusCode, 404, url);
  }
});
