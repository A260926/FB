'use strict';
process.env.WS_NO_BUFFER_UTIL = '1';
process.env.WS_NO_UTF_8_VALIDATE = '1';
const http = require('node:http');
const http2 = require('node:http2');
const { once } = require('node:events');
const { WebSocketServer } = require('..');
const h1 = http.createServer((req, res) => res.end('http1-ready'));
const sockets = new Set();
h1.on('connection', socket => {
  sockets.add(socket);
  socket.on('close', () => sockets.delete(socket));
});
const wss = new WebSocketServer({
  server: h1,
  path: '/live',
  perMessageDeflate: { threshold: 0 },
  handleProtocols: protocols => protocols.has('live.v2') ? 'live.v2' : false
});
wss.on('connection', ws => {
  ws.on('error', () => {});
  ws.on('message', (data, isBinary) => {
    ws.send(data, { binary: isBinary, compress: true });
  });
});
const sessions = new Set();
const h2 = http2.createServer({ settings: { enableConnectProtocol: true } });
h2.on('session', session => {
  sessions.add(session);
  session.on('error', () => {});
  session.on('close', () => sessions.delete(session));
});
h2.on('sessionError', () => {});
h2.on('stream', (stream, headers) => {
  stream.on('error', () => {});
  if (headers[':method'] === 'CONNECT') {
    // Native HTTP/2 capability probe; this is deliberately not a WebSocket peer.
    stream.respond({ ':status': 200 });
    stream.end('native-connect-ready');
    return;
  }
  stream.respond({ ':status': 200, 'content-type': 'text/plain' });
  stream.end('http2-ready');
});
async function stop() {
  for (const ws of wss.clients) ws.terminate();
  for (const socket of sockets) socket.destroy();
  for (const session of sessions) session.destroy();
  await Promise.all([
    new Promise(resolve => h1.close(resolve)),
    new Promise(resolve => h2.close(resolve))
  ]);
  process.disconnect?.();
}
process.once('message', message => {
  if (message === 'stop') stop().catch(error => { console.error(error); process.exitCode = 1; });
});
(async () => {
  h1.listen(0, '127.0.0.1');
  h2.listen(0, '127.0.0.1');
  await Promise.all([once(h1, 'listening'), once(h2, 'listening')]);
  process.send({ h1: h1.address().port, h2: h2.address().port });
})().catch(error => { console.error(error); process.exit(1); });
