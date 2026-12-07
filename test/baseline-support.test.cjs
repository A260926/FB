'use strict';
// Baseline for existing CONNECT and authentication, not the requested UDP feature.
const { test } = require('node:test');
const assert = require('node:assert/strict');
const net = require('node:net');
const { spawn } = require('node:child_process');
const { once } = require('node:events');
const path = require('node:path');

function listen(server) {
  return new Promise((resolve, reject) => {
    server.once('error', reject);
    server.listen(0, '127.0.0.1', () => resolve(server.address().port));
  });
}
async function connect(port) {
  const s = net.connect(port, '127.0.0.1');
  await once(s, 'connect');
  return s;
}
function reader(s) {
  let buf = Buffer.alloc(0), pending;
  s.on('data', data => { buf = Buffer.concat([buf, data]); drain(); });
  s.on('error', err => { if (pending) { pending.reject(err); pending = null; } });
  s.on('end', () => { if (pending) { pending.reject(new Error('early EOF')); pending = null; } });
  function drain() {
    if (pending && buf.length >= pending.n) {
      const p = pending; pending = null;
      const out = buf.subarray(0, p.n); buf = buf.subarray(p.n); p.resolve(out);
    }
  }
  return n => new Promise((resolve, reject) => { assert.ok(pending == null); pending = {n,resolve,reject}; drain(); });
}
async function proxy(t, args=[]) {
  const reservation = net.createServer();
  const port = await listen(reservation);
  await new Promise(resolve => reservation.close(resolve));
  const child = spawn(path.resolve('microsocks'), ['-q','-i','127.0.0.1','-p',String(port), ...args], {stdio:['ignore','pipe','pipe']});
  let stderr=''; child.stderr.on('data', b => stderr+=b);
  t.after(async () => { if (child.exitCode === null && child.signalCode === null) { child.kill('SIGTERM'); await once(child,'exit'); } });
  for (let i=0;i<100;i++) {
    if (child.exitCode !== null) throw new Error('microsocks startup: '+stderr);
    try { const s=await connect(port); s.destroy(); return port; }
    catch { await new Promise(resolve => setTimeout(resolve,10)); }
  }
  throw new Error('microsocks startup deadline: '+stderr);
}
test('existing CONNECT forwards binary data', {timeout:5000}, async t => {
  const sockets=new Set();
  const echo=net.createServer(s => { sockets.add(s); s.on('close',()=>sockets.delete(s)); s.pipe(s); });
  const target=await listen(echo);
  t.after(async()=>{for(const s of sockets)s.destroy(); await new Promise(resolve=>echo.close(resolve));});
  const port=await proxy(t);
  const s=await connect(port); t.after(()=>s.destroy()); const read=reader(s);
  s.write(Buffer.from([5,1,0])); assert.deepEqual([...await read(2)],[5,0]);
  s.write(Buffer.from([5,1,0,1,127,0,0,1,target>>8,target&255]));
  assert.deepEqual([...await read(10)],[5,0,0,1,0,0,0,0,0,0]);
  const payload=Buffer.from([0,1,127,128,255,37]); s.write(payload);
  assert.deepEqual(await read(payload.length),payload);
});
test('existing username authentication rejects wrong password', {timeout:5000}, async t => {
  const port=await proxy(t,['-u','baseline-user','-P','fixture-only']);
  const s=await connect(port); t.after(()=>s.destroy()); const read=reader(s);
  s.write(Buffer.from([5,1,2])); assert.deepEqual([...await read(2)],[5,2]);
  const user=Buffer.from('baseline-user'), password=Buffer.from('wrong');
  s.write(Buffer.concat([Buffer.from([1,user.length]),user,Buffer.from([password.length]),password]));
  assert.deepEqual([...await read(2)],[1,2]);
});
