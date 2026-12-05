import { test } from 'node:test';
import assert from 'node:assert/strict';
import { handler } from '../tools/preview.mjs';

function mockRes() {
  return {
    status: null, headers: null, body: '',
    writeHead(status, headers) { this.status = status; this.headers = headers; },
    end(chunk = '') { this.body += chunk; }
  };
}

test('预览处理器：返回页面与 ES 模块，MIME 正确', async () => {
  for (const [url, mime, contains] of [
    ['/', 'text/html; charset=utf-8', '离线眼图试验台'],
    ['/index.html', 'text/html; charset=utf-8', 'js/app.mjs'],
    ['/js/app.mjs', 'text/javascript; charset=utf-8', 'runSimulation'],
    ['/src/sim.mjs', 'text/javascript; charset=utf-8', 'eyeFolds'],
    ['/css/styles.css', 'text/css; charset=utf-8', '--accent'],
    ['/fixtures/sample.json', 'application/json; charset=utf-8', 'expectedConvolution']
  ]) {
    const res = mockRes();
    await handler({ url }, res);
    assert.equal(res.status, 200, url);
    assert.equal(res.headers['Content-Type'], mime, url);
    assert.ok(res.body.includes(contains), url);
  }
});

test('预览处理器：未知路径 404，目录穿越被拒绝', async () => {
  const missing = mockRes();
  await handler({ url: '/nope.js' }, missing);
  assert.equal(missing.status, 404);

  const traversal = mockRes();
  await handler({ url: '/../../etc/passwd' }, traversal);
  assert.ok(traversal.status === 403 || traversal.status === 404);
});
