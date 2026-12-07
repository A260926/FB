// Runs existing production code with deterministic browser I/O substitutes.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const requests = [], tasks = [];
class XHR {
  constructor() { this.readyState = 0; this.status = 0; this.responseText = ''; this.events = {}; this.upload = { addEventListener: (n, f) => { this.events['upload:' + n] = f; } }; requests.push(this); }
  addEventListener(n, f) { this.events[n] = f; }
  open(method, url) { this.method = method; this.url = url; this.readyState = 1; }
  setRequestHeader() {}
  send(data) { this.data = data; }
  abort() { this.aborted = true; this.readyState = 0; }
  respond(status) { this.status = status; this.readyState = 4; this.events.load.call(this, {}); }
  progress(loaded, total) { this.events['upload:progress']({ loaded, total, lengthComputable: true }); }
}
const document = { createElement: () => ({ webkitdirectory: true }) };
const window = { navigator: {}, document };
const context = { window, document, navigator: window.navigator, File, Blob, FileList: function(){}, XMLHttpRequest: XHR, FormData, setTimeout: (f) => { tasks.push(f); return tasks.length; }, clearTimeout() {}, console, module: { exports: {} }, exports: {} };
vm.runInNewContext(fs.readFileSync('src/flow.js', 'utf8'), context, { filename: 'src/flow.js' });
const Flow = context.module.exports;
function makeFlow() { return new Flow({ chunkSize: 2, forceChunkSize: true, simultaneousUploads: 1, testChunks: false, method: 'octet', progressCallbacksInterval: 0 }); }
function file(name, bytes, path) { const f = new File([bytes], name); f.relativePath = path; return f; }
const flow = makeFlow();
const events = []; flow.on('catchAll', (name) => events.push(name));
flow.addFile(file('a.txt', 'abcd', 'album/a.txt'));
const f = flow.files[0]; assert.equal(f.relativePath, 'album/a.txt'); assert.equal(f.chunks.length, 2);
flow.upload();
assert.equal(requests.length, 1); requests[0].progress(1, 2); assert.equal(f.progress(), 0.25);
requests[0].respond(200); assert.equal(f.progress(), 0.5); assert.equal(requests.length, 2);
requests[1].respond(500); assert.equal(f.error, true); assert.equal(f.progress(), 1); assert.equal(f.chunks.length, 0);
assert.ok(events.includes('fileError'));
console.log('BASELINE_FLOW_OK chunk-success=2/4 permanent-error-progress=1 chunks-cleared=0');
f.retry(); assert.equal(f.error, false); assert.equal(f.chunks.length, 2); assert.equal(f.progress(), 0);
requests[2].respond(200); requests[3].respond(200); assert.equal(f.isComplete(), true); assert.equal(flow.progress(), 1);
assert.ok(events.includes('fileSuccess'));
const filtered = makeFlow(); filtered.on('fileAdded', (f) => f.name !== 'reject');
filtered.addFiles([file('reject', 'no', 'x/reject'), file('keep', '', 'x/keep')]);
assert.equal(filtered.files.length, 1); assert.equal(filtered.files[0].size, 0); assert.equal(filtered.files[0].chunks.length, 1);
filtered.removeFile(filtered.files[0]); assert.equal(filtered.files.length, 0);
const dropped = makeFlow();
let reads = 0;
const entry = { isFile: true, isDirectory: false, fullPath: '/album/z.txt', file: (cb) => cb(file('z.txt', 'z', 'ignored')) };
const dir = { isFile: false, isDirectory: true, createReader: () => ({ readEntries: (cb) => cb(reads++ === 0 ? [entry] : []) }) };
dropped.webkitReadDataTransfer({ dataTransfer: { items: [{ webkitGetAsEntry: () => dir }] } });
assert.equal(dropped.files.length, 1); assert.equal(dropped.files[0].relativePath, 'album/z.txt'); assert.equal(reads, 2);
console.log('BASELINE_FLOW_RETRY_OK reset=0 success=1 rejected-omitted zero-byte-chunk=1 drop-path=album/z.txt');
console.log('LIMITATION fake XHR and synchronous directory reader; no real server/browser or requested directory summary');
