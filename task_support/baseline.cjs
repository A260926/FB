'use strict';
process.env.WS_NO_BUFFER_UTIL = '1';
process.env.WS_NO_UTF_8_VALIDATE = '1';
const assert = require('node:assert/strict');
const { fork } = require('node:child_process');
const { once } = require('node:events');
const http2 = require('node:http2');
const path = require('node:path');
const WebSocket = require('..');
function collect(stream) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    stream.on('data', chunk => chunks.push(chunk));
    stream.on('error', reject);
    stream.on('end', () => resolve(Buffer.concat(chunks).toString()));
  });
}
async function main() {
  const child = fork(path.join(__dirname, 'baseline-server.cjs'), [], {
    stdio: ['ignore', 'inherit', 'inherit', 'ipc']
  });
  const exited = new Promise(resolve => child.once('exit', (code, signal) => resolve({ code, signal })));
  const timeout = setTimeout(() => child.kill('SIGKILL'), 12000);
  let session, ws, failed;
  try {
    const ports = await Promise.race([
      once(child, 'message').then(([message]) => message),
      exited.then(result => { throw Error('Server exited before ready: ' + JSON.stringify(result)); })
    ]);
    ws = new WebSocket(`ws://127.0.0.1:${ports.h1}/live`, ['live.v1', 'live.v2'], {
      perMessageDeflate: { threshold: 0 }
    });
    await once(ws, 'open');
    assert.equal(ws.protocol, 'live.v2');
    assert.equal(ws.extensions, 'permessage-deflate');
    const message = once(ws, 'message');
    await new Promise((resolve, reject) => ws.send('hello ', { fin: false, compress: true }, error => error ? reject(error) : resolve()));
    await new Promise((resolve, reject) => ws.send('world', { fin: true, compress: true }, error => error ? reject(error) : resolve()));
    const [data, binary] = await message;
    assert.equal(data.toString(), 'hello world');
    assert.equal(binary, false);
    const pong = once(ws, 'pong');
    ws.ping('probe');
    assert.equal((await pong)[0].toString(), 'probe');
    const closed = once(ws, 'close');
    ws.close(1000, 'done');
    const [code, reason] = await closed;
    assert.equal(code, 1000);
    assert.equal(reason.toString(), 'done');
    console.log('BASELINE_H1_OK protocol=live.v2 compression=permessage-deflate fragmented-echo=hello-world ping=pong close=1000');
    session = http2.connect(`http://127.0.0.1:${ports.h2}`);
    session.on('error', () => {});
    await once(session, 'remoteSettings');
    assert.equal(session.remoteSettings.enableConnectProtocol, true);
    const request = session.request({ ':path': '/health' });
    const result = collect(request);
    request.end();
    assert.equal(await result, 'http2-ready');
    const native = session.request({
      ':method': 'CONNECT', ':protocol': 'websocket', ':scheme': 'http',
      ':authority': `127.0.0.1:${ports.h2}`, ':path': '/native',
      'sec-websocket-version': '13'
    }, { endStream: false });
    const nativeResult = collect(native);
    native.end();
    assert.equal(await nativeResult, 'native-connect-ready');
    console.log('BASELINE_H2_RUNTIME_OK extended-connect=200 ordinary-request=200');
    assert.equal(typeof WebSocket.Server.prototype.handleConnect, 'undefined');
    failed = new WebSocket(`ws://127.0.0.1:${ports.h2}/live`, {
      http2Session: session, handshakeTimeout: 2000
    });
    let errors = 0, opens = 0, failure;
    failed.on('error', error => { errors++; failure = error; });
    failed.on('open', () => { opens++; failed.terminate(); });
    const failureCode = await new Promise(resolve => failed.once('close', resolve));
    assert.equal(opens, 0);
    assert.equal(errors, 1);
    assert.ok(failure instanceof Error);
    assert.equal(failureCode, 1006);
    const after = session.request({ ':path': '/after' });
    const afterResult = collect(after);
    after.end();
    assert.equal(await afterResult, 'http2-ready');
    assert.equal(session.destroyed, false);
    console.log('BASELINE_GAP_CONFIRMED handleConnect=missing http2Session=ignored open=0 error=1 close=1006 borrowed-session=usable');
  } finally {
    if (failed && failed.readyState !== WebSocket.CLOSED) failed.terminate();
    if (ws && ws.readyState !== WebSocket.CLOSED) ws.terminate();
    session?.destroy();
    if (child.connected) child.send('stop');
    const result = await exited;
    clearTimeout(timeout);
    assert.equal(result.code, 0, 'Child cleanup: ' + JSON.stringify(result));
    assert.equal(result.signal, null);
  }
}
main().catch(error => { console.error(error); process.exitCode = 1; });
