'use strict';
// Rolling-maintenance demo: stop() lets an in-flight upload finish while a
// stalled one is aborted once the grace period expires.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const fsp = require('node:fs/promises');
const os = require('node:os');
const path = require('node:path');
const { Readable, Writable } = require('node:stream');
const { createUploadService } = require('../app/upload-service.cjs');

const fixture = JSON.parse(fs.readFileSync(path.join(__dirname, '../fixtures/request.json')));

class Reply extends Writable {
  constructor() {
    super();
    this.statusCode = 200;
    this.headers = {};
    this.chunks = [];
    this.on('error', () => {});
  }
  setHeader(name, value) { this.headers[name.toLowerCase()] = value; }
  getHeader(name) { return this.headers[name.toLowerCase()]; }
  _write(chunk, encoding, callback) { this.chunks.push(Buffer.from(chunk)); callback(); }
  get body() { return Buffer.concat(this.chunks); }
}

function uploadRequest(chunks, { stall = false } = {}) {
  const rest = chunks.slice();
  const req = new Readable({
    read() {
      if (rest.length === 0) {
        if (!stall) this.push(null);
        return;
      }
      this.push(rest.shift());
    },
  });
  req.headers = { 'content-type': fixture.contentType };
  return req;
}

(async () => {
  const root = await fsp.mkdtemp(path.join(os.tmpdir(), 'upload-drain-example-'));
  try {
    const body = await fsp.readFile(path.join(__dirname, '../fixtures/two-files.multipart'));
    const finalBoundary = body.indexOf(Buffer.from('\r\n--upload-boundary--'));
    const service = createUploadService({ root });

    // A well-behaved upload: the whole body arrives at once.
    const doneReq = uploadRequest([body]);
    const doneRes = new Reply();
    const doneWork = service.handle(doneReq, doneRes);

    // A stalled upload: both files start, the closing boundary never comes.
    const stuckReq = uploadRequest([body.subarray(0, finalBoundary)], { stall: true });
    const stuckRes = new Reply();
    const stuckWork = service.handle(stuckReq, stuckRes);

    console.log(`phase=${service.status().phase} active=${service.status().active} -> stop({graceMs: 100})`);
    const stopping = service.stop({ graceMs: 100 });
    console.log(`phase=${service.status().phase} active=${service.status().active} (in-flight uploads keep going)`);

    const [result] = await Promise.all([stopping, doneWork, stuckWork]);

    const receipt = JSON.parse(doneRes.body.toString());
    console.log(`completed upload: status=${doneRes.statusCode} files=${receipt.files.length} directory kept=${path.basename(receipt.directory)}`);
    console.log(`stalled upload: status=${stuckRes.statusCode} destroyed=${stuckRes.destroyed} (aborted by the drain deadline)`);
    console.log(`drain result: forced=${result.forced} phase=${service.status().phase} active=${service.status().active}`);

    assert.equal(doneRes.statusCode, 201);
    assert.equal(receipt.files.length, 2);
    for (let i = 0; i < 2; i++) {
      const written = await fsp.readFile(receipt.files[i].path);
      assert.equal(written.toString('hex'), fixture.files[i].hex);
    }
    assert.equal(stuckRes.destroyed, true);
    assert.equal(result.forced, 1);
    assert.deepEqual(service.status(), { phase: 'closed', active: 0 });
    assert.equal((await fsp.readdir(root)).length, 1, 'only the completed upload directory remains');
    console.log('drain example ok');
  } finally {
    await fsp.rm(root, { recursive: true, force: true });
  }
})().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
