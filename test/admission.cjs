'use strict';

const fs = require('node:fs/promises');
const os = require('node:os');
const path = require('node:path');
const stream = require('node:stream');
const {Readable} = stream;
const {Form} = require('../index.js');
const {boundary, build, parts: fixtureParts} = require('../fixtures/request.cjs');
const {withServer, post} = require('../task_support/http.cjs');

function fileParts(overrides) {
  return overrides.map((p) => ({name: 'asset', ...p}));
}

function reqFromParts(parts, chunkSize = 4096, bodyOverride) {
  const body = bodyOverride || build(parts);
  let offset = 0;
  const req = new Readable({
    read() {
      while (offset < body.length) {
        const end = Math.min(offset + chunkSize, body.length);
        const cont = this.push(body.subarray(offset, end));
        offset = end;
        if (!cont) return;
      }
      if (offset >= body.length) this.push(null);
    }
  });
  req.headers = {'content-type': 'multipart/form-data; boundary=' + boundary};
  return req;
}

async function parseWith(options, parts, chunkSize = 4096) {
  const uploadDir = await fs.mkdtemp(path.join(os.tmpdir(), 'admission-'));
  const form = new Form({uploadDir, ...options});
  const events = [];
  form.on('file', (name, file) => events.push(['file', name, file]));
  form.on('fileSkipped', (name, info) => events.push(['fileSkipped', name, info]));
  form.on('field', (name, value) => events.push(['field', name, value]));
  const req = reqFromParts(parts, chunkSize);
  const outcome = await new Promise((resolve) => {
    form.parse(req, (err, fields, files) => resolve({err, fields, files}));
  });
  return {...outcome, events, uploadDir, form};
}

const binaryBody = Buffer.from(Array.from({length: 9000}, (_, i) => i % 256));
const b64Body = Buffer.from(Array.from({length: 5000}, (_, i) => (i * 7 + 3) % 256));

exports.prefix = async function prefix(t) {
  const calls = [];
  const parts = fileParts([
    {filename: 'big.bin', body: binaryBody},
    // The on-wire body is base64 text split across chunks; admission sees
    // decoded bytes.
    {filename: 'b64.bin', body: Buffer.from(b64Body.toString('base64')), encoding: 'base64'},
    {filename: 'short.bin', body: Buffer.from('hi')},
    {filename: 'empty.bin', body: Buffer.alloc(0)}
  ]);

  const result = await parseWith({
    fileAdmission: {
      prefixBytes: 16,
      decide(info, pref, signal) {
        calls.push({
          info,
          seen: Buffer.from(pref), // independent snapshot before mutating the argument
          prefix: pref,
          signal
        });
        // Mutating the auditor's copies must not change disk content/metadata.
        pref.fill(0);
        info.originalFilename = 'tampered';
        info.headers['content-disposition'] = 'tampered';
        return true;
      }
    }
  }, parts, 513);

  t.equal(result.err, null);
  t.equal(calls.length, 4);
  t.equal(calls[0].prefix.length, 16);
  t.deepEqual(calls[0].seen, binaryBody.subarray(0, 16));
  t.deepEqual(calls[0].prefix, Buffer.alloc(16)); // only the auditor's copy changed
  t.equal(calls[0].info.fieldName, 'asset');
  t.equal(calls[1].prefix.length, 16);
  t.deepEqual(calls[1].seen, b64Body.subarray(0, 16)); // base64 decoded first
  t.equal(calls[2].prefix.length, 2); // short file: whole body
  t.deepEqual(calls[2].seen, Buffer.from('hi'));
  t.equal(calls[3].prefix.length, 0); // empty file: decide still gets an empty prefix
  t.equal(typeof calls[0].signal.aborted, 'boolean');

  const files = result.files.asset;
  t.equal(files.length, 4);
  t.deepEqual(await fs.readFile(files[0].path), binaryBody);
  t.deepEqual(await fs.readFile(files[1].path), b64Body);
  t.equal(files[0].size, binaryBody.length);
  t.equal(files[1].size, b64Body.length);
  t.equal(files[2].size, 2);
  t.equal(files[3].size, 0);
  // Real metadata is untouched by the auditor's mutations.
  t.equal(files[0].originalFilename, 'big.bin');
  t.check(files[0].headers['content-disposition'].includes('big.bin'));

  // Invalid configuration is rejected at construction time.
  const badConfigs = [
    {prefixBytes: 0, decide() {}},
    {prefixBytes: 65537, decide() {}},
    {prefixBytes: 1.5, decide() {}},
    {prefixBytes: '8', decide() {}},
    {prefixBytes: 8},
    {prefixBytes: 8, decide: 'nope'}
  ];
  for (const cfg of badConfigs) {
    let threw = false;
    try { new Form({fileAdmission: cfg}); } catch (e) { threw = e instanceof TypeError; }
    t.check(threw, 'invalid config must throw TypeError: ' + JSON.stringify(cfg.prefixBytes));
  }
  let stringThrew = false;
  try { new Form({fileAdmission: 'nope'}); } catch (e) { stringThrew = e instanceof TypeError; }
  t.check(stringThrew);
  new Form({fileAdmission: {prefixBytes: 1, decide() {}}});
  new Form({fileAdmission: {prefixBytes: 65536, decide() { return Promise.resolve(true); }}});

  // Without fileAdmission the existing behavior is fully preserved.
  const plain = await parseWith({}, parts, 513);
  t.equal(plain.err, null);
  t.equal(plain.files.asset.length, 4);
  t.equal(plain.events.some((e) => e[0] === 'fileSkipped'), false);
};

exports.flow = async function flow(t) {
  // Reject first, accept second, with fields interleaved around both files.
  const parts = [
    {name: 'before', body: 'one'},
    {name: 'asset', filename: 'no.bin', body: Buffer.from('REJECT-' + 'x'.repeat(100))},
    {name: 'middle', body: 'two'},
    {name: 'asset', filename: 'yes.bin', body: Buffer.from('ACCEPT-' + 'y'.repeat(100))},
    {name: 'after', body: 'three'}
  ];
  const result = await parseWith({
    fileAdmission: {
      prefixBytes: 6,
      decide(info, pref) {
        return pref.toString('binary').startsWith('ACCEPT');
      }
    }
  }, parts, 37);

  t.equal(result.err, null);
  t.equal(result.files.asset.length, 1);
  t.equal(result.files.asset[0].originalFilename, 'yes.bin');
  t.deepEqual(await fs.readFile(result.files.asset[0].path),
    Buffer.from('ACCEPT-' + 'y'.repeat(100)));
  t.deepEqual(result.fields.before, ['one']);
  t.deepEqual(result.fields.middle, ['two']);
  t.deepEqual(result.fields.after, ['three']);

  // file/fileSkipped follow request order, and field order is preserved.
  t.deepEqual(result.events.map((e) => e[0] + ':' + e[1]), [
    'field:before',
    'fileSkipped:asset',
    'field:middle',
    'file:asset',
    'field:after'
  ]);
  const skipped = result.events.find((e) => e[0] === 'fileSkipped')[2];
  t.equal(skipped.originalFilename, 'no.bin');
  t.equal(skipped.fieldName, 'asset');

  // Flow control: while the first file's decide hangs, a backpressure-respecting
  // producer must stall within prefix + multipart header + 256 KiB.
  const big = Buffer.from(Array.from({length: 400 * 1024}, (_, i) => i % 256));
  const headerLen = build([{name: 'asset', filename: 'hung.bin', body: Buffer.alloc(0)}]).length;
  let supplied = 0;
  let release;
  const gate = new Promise((r) => { release = r; });
  const body = build([{name: 'asset', filename: 'hung.bin', body: big}]);
  let offset = 0;
  const req = new Readable({
    read() {
      while (offset < body.length) {
        const end = Math.min(offset + 4096, body.length);
        supplied += end - offset;
        const cont = this.push(body.subarray(offset, end));
        offset = end;
        if (!cont) return;
      }
      if (offset >= body.length) this.push(null);
    }
  });
  req.headers = {'content-type': 'multipart/form-data; boundary=' + boundary};

  const uploadDir = await fs.mkdtemp(path.join(os.tmpdir(), 'admission-flow-'));
  const hung = new Promise((resolve) => {
    const form = new Form({
      uploadDir,
      fileAdmission: {prefixBytes: 32, decide: () => gate}
    });
    form.parse(req, (err, fields, files) => resolve({err, files}));
  });
  await new Promise((r) => setTimeout(r, 300));
  t.check(supplied <= 32 + headerLen + 256 * 1024,
    'producer overran while decision pending: ' + supplied);
  t.check(supplied < body.length, 'whole request was swallowed during pending decision');
  release(true);
  const done = await hung;
  t.equal(done.err, null);
  t.deepEqual(await fs.readFile(done.files.asset[0].path), big);

  // maxFilesSize counts every decoded byte, rejected files included.
  const limitParts = fileParts([
    {filename: 'a.bin', body: Buffer.alloc(10, 1)},
    {filename: 'b.bin', body: Buffer.alloc(10, 2)}
  ]);
  const exact = await parseWith({
    maxFilesSize: 20,
    fileAdmission: {prefixBytes: 4, decide: (info) => info.originalFilename === 'b.bin'}
  }, limitParts, 7);
  t.equal(exact.err, null); // exactly the limit succeeds
  t.equal(exact.files.asset.length, 1);

  const over = await parseWith({
    maxFilesSize: 19,
    fileAdmission: {prefixBytes: 4, decide: () => false}
  }, limitParts, 7);
  t.equal(over.err && over.err.status, 413); // one byte over fails the usual way
  t.equal(over.err && over.err.code, 'ETOOBIG');
  t.equal(over.files, undefined);
};

exports.failure = async function failure(t) {
  const boom = new Error('auditor said no');
  const cases = [
    {name: 'throw', decide() { throw boom; }},
    {name: 'reject', decide() { return Promise.reject(boom); }},
    {name: 'nonboolean', decide() { return 'yes'; }},
    {name: 'nonboolean-promise', decide() { return Promise.resolve(1); }}
  ];
  const parts = fileParts([
    {filename: 'a.bin', body: Buffer.from('AAAA' + 'a'.repeat(100))},
    {filename: 'b.bin', body: Buffer.from('BBBB')}
  ]);

  for (const c of cases) {
    const result = await parseWith({
      fileAdmission: {prefixBytes: 4, decide: c.decide}
    }, parts, 33);
    t.check(result.err !== null, c.name + ' should fail');
    if (c.name === 'throw' || c.name === 'reject') {
      t.equal(result.err, boom, c.name + ' preserves the original error object');
    } else {
      t.equal(result.err instanceof TypeError, true, c.name);
    }
    t.equal(result.files, undefined, c.name + ' has no success callback files');
    t.equal(result.events.filter((e) => e[0] === 'file').length, 0, c.name);
    t.equal(result.events.filter((e) => e[0] === 'fileSkipped').length, 0, c.name);
    t.equal(result.form.openedFiles.length, 0, c.name + ' leaves no open files');
  }

  // Abort while the decision is pending: signal cancels, one error only, and the
  // late decision must not create a file or emit file/fileSkipped.
  let signal;
  let releaseDecision;
  const req = reqFromParts(parts, 64);
  const uploadDir = await fs.mkdtemp(path.join(os.tmpdir(), 'admission-abort-'));
  const form = new Form({
    uploadDir,
    fileAdmission: {
      prefixBytes: 4,
      decide(info, pref, sig) {
        signal = sig;
        return new Promise((r) => { releaseDecision = r; });
      }
    }
  });
  let errorCount = 0;
  let abortedSeen = false;
  form.on('aborted', () => { abortedSeen = true; });
  form.on('error', () => { errorCount++; });
  const outcome = new Promise((resolve) => {
    form.parse(req, (err, fields, files) => resolve({err, files}));
  });
  await new Promise((r) => setTimeout(r, 50));
  req.emit('aborted');
  req.destroy();
  await new Promise((r) => setTimeout(r, 20));
  t.equal(signal && signal.aborted, true);
  t.equal(abortedSeen, true);
  releaseDecision(true); // late acceptance must be ignored
  await new Promise((r) => setTimeout(r, 50));
  const aborted = await outcome;
  t.check(aborted.err instanceof Error);
  t.equal(aborted.files, undefined);
  t.equal(errorCount, 1);
  t.equal(form.openedFiles.length, 0);

  // A truncated request (parse failure) while a decision hangs also cancels it.
  const tparts = fileParts([{filename: 'a.bin', body: Buffer.from('AAAA' + 'a'.repeat(200))}]);
  const fullBody = build(tparts);
  const prefixAt = fullBody.indexOf(Buffer.from('AAAA'));
  const truncated = fullBody.subarray(0, prefixAt + 8); // prefix delivered, body cut
  const treq = new Readable({read() { this.push(truncated); this.push(null); }});
  treq.headers = {'content-type': 'multipart/form-data; boundary=' + boundary};
  let tSignal;
  const tdir = await fs.mkdtemp(path.join(os.tmpdir(), 'admission-parse-'));
  const tform = new Form({
    uploadDir: tdir,
    fileAdmission: {
      prefixBytes: 4,
      decide(i, p, sig) { tSignal = sig; return new Promise(() => {}); }
    }
  });
  const terr = await new Promise((resolve) => {
    tform.parse(treq, (err) => resolve(err));
  });
  t.check(terr instanceof Error);
  t.equal(tSignal && tSignal.aborted, true);
};

exports.http = async function http(t) {
  const signals = [];
  await withServer({
    fileAdmission: {
      prefixBytes: 5,
      decide(info, pref, signal) {
        signals.push(signal);
        return pref.toString('binary') === 'ASSET';
      }
    }
  }, async (url) => {
    const single = await post(url, fixtureParts);
    t.equal(single.status, 200);
    t.deepEqual(single.body.files.asset.map((f) => f.originalFilename),
      ['keep.bin', 'tail.bin']);
    t.deepEqual(single.body.skipped,
      [{name: 'asset', originalFilename: 'reject.bin'}]);
    t.deepEqual(single.body.fields, {label: ['summer']});
    for (const f of single.body.files.asset) {
      const src = fixtureParts.find((p) => p.filename === f.originalFilename);
      t.deepEqual(await fs.readFile(f.path), Buffer.from(src.body));
    }
    t.equal(signals.length, 3);
    t.equal(signals.every((s) => s.aborted === false), true);

    // Two interleaved requests on the same server stay independent.
    const [a, b] = await Promise.all([post(url, fixtureParts), post(url, fixtureParts)]);
    t.equal(a.status, 200);
    t.equal(b.status, 200);
    t.equal(a.body.files.asset.length, 2);
    t.equal(b.body.files.asset.length, 2);
    t.equal(signals.length, 9);
    t.equal(new Set(signals).size, 9); // one distinct AbortSignal per file

    await withServer({
      fileAdmission: {prefixBytes: 2, decide() { throw new Error('boom'); }}
    }, async (badUrl) => {
      const failed = await post(badUrl, fixtureParts);
      t.equal(failed.status >= 400, true);
      t.equal(failed.body.error, 'boom');
    });
  });
};
