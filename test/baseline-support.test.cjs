'use strict';
const {test} = require('node:test');
const assert = require('node:assert/strict');
const http = require('node:http');
const net = require('node:net');
const proxyLib = require('..');

async function serve(t, server) {
  const sockets = new Set();
  server.on('connection', s => { sockets.add(s); s.on('close', () => sockets.delete(s)); });
  await new Promise((resolve, reject) => {
    server.once('error', reject);
    server.listen(0, '127.0.0.1', resolve);
  });
  t.after(() => { for (const s of sockets) s.destroy(); server.close(); });
  return server.address().port;
}
function get(port, agent, path) {
  return new Promise((resolve, reject) => {
    const req = http.get({host:'127.0.0.1', port, path, agent}, res => {
      const parts = [];
      res.on('data', b => parts.push(b));
      res.on('error', reject);
      res.on('end', () => resolve({status:res.statusCode, body:Buffer.concat(parts).toString()}));
    });
    req.on('error', reject);
  });
}

test('default HTTP proxy preserves bytes and opens independent upstream connections', {timeout:5000}, async t => {
  let seq = 0, reqEvents = 0, resEvents = 0;
  const ids = new WeakMap();
  const origin = http.createServer((req, res) => {
    res.setHeader('Content-Type', 'application/json');
    res.setHeader('Connection', 'keep-alive');
    res.end(JSON.stringify({id:ids.get(req.socket), path:req.url, host:req.headers.host}));
  });
  origin.on('connection', s => ids.set(s, ++seq));
  const originPort = await serve(t, origin);
  const proxy = proxyLib.createProxyServer({target:`http://127.0.0.1:${originPort}/root`, changeOrigin:true});
  proxy.on('proxyReq', () => reqEvents++);
  proxy.on('proxyRes', () => resEvents++);
  let downstream;
  const front = http.createServer((req, res) => {
    if (downstream) assert.equal(req.socket, downstream);
    downstream = req.socket;
    proxy.web(req, res);
  });
  const port = await serve(t, front);
  const agent = new http.Agent({keepAlive:true, maxSockets:1});
  t.after(() => agent.destroy());
  const a = JSON.parse((await get(port, agent, '/first?q=1')).body);
  const b = JSON.parse((await get(port, agent, '/second')).body);
  assert.notEqual(a.id, b.id);
  assert.equal(a.path, '/root/first?q=1');
  assert.equal(b.path, '/root/second');
  assert.equal(a.host, `127.0.0.1:${originPort}`);
  assert.equal(reqEvents, 2); assert.equal(resEvents, 2);
  console.log('BASELINE_HTTP same_downstream=true upstream_connections=2 path_and_host=ok');
});

test('default raw upgrade passes both head buffers once', {timeout:5000}, async t => {
  let received = '', opens = 0;
  const origin = http.createServer();
  origin.on('upgrade', (req, socket, head) => {
    received += head.toString();
    socket.write('HTTP/1.1 101 Switching Protocols\r\nConnection: Upgrade\r\nUpgrade: websocket\r\n\r\nORIGIN-HEAD');
    if (head.length) socket.write(Buffer.concat([Buffer.from('ECHO:'), head]));
    socket.on('data', b => { received += b.toString(); socket.write(Buffer.concat([Buffer.from('ECHO:'), b])); });
  });
  const originPort = await serve(t, origin);
  const proxy = proxyLib.createProxyServer({target:`http://127.0.0.1:${originPort}`});
  proxy.on('open', () => opens++);
  const front = http.createServer();
  front.on('upgrade', (req, socket, head) => proxy.ws(req, socket, head));
  const port = await serve(t, front);
  const result = await new Promise((resolve, reject) => {
    const socket = net.connect(port, '127.0.0.1');
    let data = '';
    t.after(() => socket.destroy());
    socket.on('error', reject);
    socket.on('connect', () => socket.write('GET /socket HTTP/1.1\r\nHost: localhost\r\nConnection: Upgrade\r\nUpgrade: websocket\r\n\r\nCLIENT-HEAD'));
    socket.on('data', b => {
      data += b.toString();
      if (data.includes('ORIGIN-HEAD') && data.includes('ECHO:CLIENT-HEAD')) { socket.destroy(); resolve(data); }
    });
  });
  assert.match(result, /^HTTP\/1\.1 101/);
  assert.equal(result.split('ORIGIN-HEAD').length - 1, 1);
  assert.equal(result.split('ECHO:CLIENT-HEAD').length - 1, 1);
  assert.equal(received, 'CLIENT-HEAD'); assert.equal(opens, 1);
  console.log('BASELINE_UPGRADE client_head=once origin_head=once open=1');
});

test('ordinary upstream failure reaches supplied callback once', {timeout:5000}, async t => {
  const temporary = net.createServer();
  await new Promise(resolve => temporary.listen(0, '127.0.0.1', resolve));
  const closedPort = temporary.address().port;
  await new Promise(resolve => temporary.close(resolve));
  let callbacks = 0;
  const proxy = proxyLib.createProxyServer({target:`http://127.0.0.1:${closedPort}`});
  const front = http.createServer((req, res) => proxy.web(req, res, err => {
    callbacks++; assert.equal(err.code, 'ECONNREFUSED'); res.writeHead(502); res.end('unavailable');
  }));
  const port = await serve(t, front);
  const got = await get(port, false, '/failed');
  assert.equal(got.status, 502); assert.equal(got.body, 'unavailable'); assert.equal(callbacks, 1);
  console.log('BASELINE_FAILURE callback=1 status=502');
});
