/**
 * Tests for the local static preview server. The server is exercised through
 * `server.listen(0)` on a loopback port; if the environment forbids binding
 * (EPERM), the tests skip instead of failing.
 */
import test from 'node:test';
import assert from 'node:assert/strict';
import { createServer, resolveAsset, routeTable } from '../tools/preview.mjs';

function listen(server) {
  return new Promise((resolve, reject) => {
    server.once('error', reject);
    server.listen(0, '127.0.0.1', () => {
      server.off('error', reject);
      resolve(server.address().port);
    });
  });
}

async function request(port, pathname) {
  const response = await fetch(`http://127.0.0.1:${port}${pathname}`);
  return { status: response.status, type: response.headers.get('content-type'), body: await response.text() };
}

test('preview server exposes the app and blocks unknown paths', async (t) => {
  const server = createServer();
  let port;
  try {
    port = await listen(server);
  } catch (error) {
    if (error.code === 'EPERM') {
      t.skip('local port binding is not permitted in this environment');
      return;
    }
    throw error;
  }
  try {
    assert.equal(resolveAsset('/'), routeTable.get('/'));
    assert.equal(resolveAsset('/../etc/passwd'), null);
    assert.equal(resolveAsset('/ui.js'), routeTable.get('/ui.js'));

    const home = await request(port, '/');
    assert.equal(home.status, 200);
    assert.match(home.type, /text\/html/);
    assert.match(home.body, /Savi/);

    const ui = await request(port, '/ui.js');
    assert.equal(ui.status, 200);
    assert.match(ui.type, /javascript/);
    assert.match(ui.body, /src\/engine\.js/);

    const engine = await request(port, '/src/engine.js');
    assert.equal(engine.status, 200);
    assert.match(engine.body, /export function analyze/);

    const data = await request(port, '/data/savi.json');
    assert.equal(data.status, 200);
    assert.match(data.type, /application\/json/);
    assert.equal(JSON.parse(data.body).id, 'savi');

    const missing = await request(port, '/nope');
    assert.equal(missing.status, 404);
  } finally {
    await new Promise((resolve) => server.close(resolve));
  }
});
