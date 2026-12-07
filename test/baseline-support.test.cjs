'use strict';
const { test } = require('node:test');
const assert = require('node:assert/strict');
const http = require('node:http');
const { once } = require('node:events');
const { WebSocket, WebSocketServer } = require('..');

async function listen(server) {
  server.listen(0, '127.0.0.1');
  await once(server, 'listening');
  return server.address().port;
}
function stopHttp(server) {
  return new Promise((resolve, reject) => server.close((err) => err ? reject(err) : resolve()));
}
function get(port) {
  return new Promise((resolve, reject) => {
    http.get({ host: '127.0.0.1', port, path: '/health' }, (res) => {
      let body = '';
      res.on('data', (buf) => { body += buf; });
      res.on('end', () => resolve([res.statusCode, body]));
    }).on('error', reject);
  });
}

test('baseline compressed echo and cooperative close', { timeout: 5000 }, async () => {
  const server = new WebSocketServer({ port: 0, host: '127.0.0.1', perMessageDeflate: true });
  await once(server, 'listening');
  const client = new WebSocket(`ws://127.0.0.1:${server.address().port}`);
  const accepted = once(server, 'connection');
  await once(client, 'open');
  const [peer] = await accepted;
  assert.match(client.extensions, /permessage-deflate/);
  peer.on('message', (buf) => peer.send(buf));
  const echoed = once(client, 'message');
  client.send('workspace:alpha');
  assert.equal((await echoed)[0].toString(), 'workspace:alpha');
  const ended = once(client, 'close');
  client.close(1000, 'done');
  const [code, reason] = await ended;
  assert.equal(code, 1000); assert.equal(reason.toString(), 'done');
  await new Promise((resolve) => server.close(resolve));
  console.log('BASELINE compressed echo close OK');
});

test('baseline external HTTP remains live after ws close', { timeout: 5000 }, async () => {
  const httpServer = http.createServer((req, res) => res.end('healthy'));
  const port = await listen(httpServer);
  const server = new WebSocketServer({ server: httpServer });
  await new Promise((resolve) => server.close(resolve));
  assert.deepEqual(await get(port), [200, 'healthy']);
  await stopHttp(httpServer);
  console.log('BASELINE shared HTTP ownership OK');
});

test('baseline late verification after close is rejected with 503', { timeout: 5000 }, async () => {
  const httpServer = http.createServer();
  const port = await listen(httpServer);
  let release, entered;
  const waiting = new Promise((resolve) => { entered = resolve; });
  const server = new WebSocketServer({ server: httpServer, verifyClient(info, done) { release = done; entered(); } });
  let connections = 0;
  server.on('connection', () => { connections++; });
  const client = new WebSocket(`ws://127.0.0.1:${port}`);
  client.on('error', () => {});
  const response = new Promise((resolve) => client.once('unexpected-response', (req, res) => {
    const code = res.statusCode;
    res.resume();
    req.destroy();
    resolve(code);
  }));
  await waiting;
  await new Promise((resolve) => server.close(resolve));
  release(true);
  assert.equal(await response, 503);
  assert.equal(connections, 0);
  client.terminate();
  await stopHttp(httpServer);
  console.log('BASELINE late verify existing state guard OK');
});
