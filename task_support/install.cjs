'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
assert.ok(Number(process.versions.node.split('.')[0])>=18,'Node >=18 required');
for(const name of ['index.js','lib/websocket.js','lib/websocket-server.js','lib/sender.js','lib/receiver.js'])assert.ok(fs.statSync(name).isFile(),name);
assert.ok(!fs.existsSync('node_modules'),'Seed must not contain node_modules');
console.log('INSTALL_OK built-in Node runtime; no package downloads');
