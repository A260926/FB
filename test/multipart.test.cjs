'use strict';
// Multipart range regression cases. The fixed driver in
// task_support/multipart-regression.cjs registers these under the
// "multipart regression" suite and owns the assertion counts; this
// file only exports the case registry and never registers node:test
// cases itself.
const fs = require('node:fs');
const path = require('node:path');
const os = require('node:os');
const { Writable } = require('node:stream');
const { EventEmitter, once } = require('node:events');
const send = require('../vendor/send');

const fixtureRoot = path.join(__dirname, '../fixtures');
const entity = fs.readFileSync(path.join(fixtureRoot, 'asset.bin')); // 21 literal bytes
const TYPE = 'application/octet-stream';
const BOUNDARY_RE = /^multipart\/byteranges; boundary=([!#$%&'*+.^_`|~0-9A-Za-z-]+)$/;

// A response stream with the header API SendStream uses. Writes are
// held (or, with auto, released on a later tick) so a case can step
// the response through deterministic backpressure instead of
// guessing timings.
class ControlledResponse extends Writable {
  constructor (options) {
    super({ highWaterMark: 1 });
    this.chunks = [];
    this.held = [];
    this.waiters = [];
    this.headers = Object.create(null);
    this.statusCode = 200;
    this.auto = Boolean(options && options.auto);
    this.bodyEnded = false;
    this.socket = new EventEmitter();
    this.socket.writable = true;
  }

  get headersSent () {
    return this.chunks.length > 0;
  }

  setHeader (name, value) {
    this.headers[String(name).toLowerCase()] = value;
  }

  getHeader (name) {
    return this.headers[String(name).toLowerCase()];
  }

  getHeaderNames () {
    return Object.keys(this.headers);
  }

  removeHeader (name) {
    delete this.headers[String(name).toLowerCase()];
  }

  _write (chunk, encoding, callback) {
    this.chunks.push(Buffer.from(chunk));
    if (this.auto) {
      setImmediate(callback);
    } else {
      this.held.push(callback);
    }
    this.poke();
  }

  _final (callback) {
    this.bodyEnded = true;
    callback();
  }

  release () {
    const held = this.held.splice(0);
    for (const callback of held) callback();
  }

  waitForChunks (count) {
    return new Promise((resolve) => {
      this.waiters.push({ count, resolve });
      this.poke();
    });
  }

  poke () {
    const ready = this.waiters.filter((waiter) => this.chunks.length >= waiter.count);
    this.waiters = this.waiters.filter((waiter) => this.chunks.length < waiter.count);
    for (const waiter of ready) waiter.resolve();
  }

  body () {
    return Buffer.concat(this.chunks);
  }
}

// Pipe a send() response into res and record stream/end events.
function pipe (options, reqInit, res, on) {
  reqInit = reqInit || {};
  const events = { streams: 0, ends: 0 };
  const sender = send(
    { headers: reqInit.headers || {}, method: reqInit.method || 'GET' },
    reqInit.path || '/asset.bin',
    options
  );
  sender.on('stream', () => { events.streams++; });
  sender.on('end', () => { events.ends++; });
  if (on && on.headers) sender.on('headers', on.headers);
  sender.pipe(res);
  return events;
}

// Run one request to completion against an auto-draining response.
async function deliver (options, reqInit) {
  const res = new ControlledResponse({ auto: true });
  const finished = once(res, 'finish');
  const events = pipe(options, reqInit, res);
  await finished;
  return { res, events };
}

// Watch fds opened below dir through the real fs module.
function trackFds (dir) {
  const prefix = dir + path.sep;
  const opened = [];
  const state = { opened, closes: 0, onclose: null };
  const origOpen = fs.open;
  const origClose = fs.close;
  fs.open = function (target, flags, callback) {
    const watch = String(target).startsWith(prefix) || String(target) === dir;
    return origOpen.call(this, target, flags, function (err, fd) {
      if (!err && watch && typeof fd === 'number') opened.push(fd);
      return callback.apply(this, arguments);
    });
  };
  fs.close = function (fd, callback) {
    if (opened.includes(fd)) {
      state.closes++;
      if (state.onclose) state.onclose();
    }
    return origClose.apply(this, arguments);
  };
  state.waitForClose = () => new Promise((resolve) => {
    if (state.closes > 0) return resolve();
    state.onclose = resolve;
  });
  state.restore = () => {
    fs.open = origOpen;
    fs.close = origClose;
  };
  return state;
}

function boundaryOf (headers) {
  const match = BOUNDARY_RE.exec(headers['content-type'] || '');
  return match && match[1];
}

// Exact expected multipart/byteranges body bytes.
function expectedMultipart (boundary, ranges, length, source) {
  const chunks = [];
  for (const [start, end] of ranges) {
    chunks.push(Buffer.from(
      '--' + boundary + '\r\n' +
      'Content-Type: ' + TYPE + '\r\n' +
      'Content-Range: bytes ' + start + '-' + end + '/' + length + '\r\n' +
      '\r\n'
    ));
    chunks.push(source.subarray(start, end + 1));
    chunks.push(Buffer.from('\r\n'));
  }
  chunks.push(Buffer.from('--' + boundary + '--\r\n'));
  return Buffer.concat(chunks);
}

const cases = [
  {
    name: 'start/end window scopes logical ranges and exact MIME bytes',
    async run (check) {
      const { res, events } = await deliver(
        { root: fixtureRoot, multiRanges: true, start: 4, end: 15 },
        { headers: { range: 'bytes=8-9,0-1' } }
      );
      check.equal(res.statusCode, 206, 'status is 206');
      const boundary = boundaryOf(res.headers);
      check(boundary, 'content-type carries a valid boundary token');
      check(!('content-range' in res.headers), 'no top-level Content-Range');
      const expected = expectedMultipart(boundary, [[0, 1], [8, 9]], 12, entity.subarray(4, 16));
      check.equal(Number(res.headers['content-length']), expected.length, 'content-length is the byte total');
      check.deepEqual(res.body(), expected, 'exact multipart framing and bytes');
      check.equal(events.streams, 2, 'one file stream per part');
      check.equal(events.ends, 1, 'end fires once');
    }
  },
  {
    name: 'overlapping and adjacent ranges merge into a single 206',
    async run (check) {
      const adjacent = await deliver(
        { root: fixtureRoot, multiRanges: true, start: 4, end: 15 },
        { headers: { range: 'bytes=0-1,2-3' } }
      );
      check.equal(adjacent.res.statusCode, 206, 'adjacent merge stays 206');
      check.equal(adjacent.res.headers['content-range'], 'bytes 0-3/12', 'merged Content-Range');
      check.equal(adjacent.res.headers['content-type'], TYPE, 'single range keeps the file media type');
      check.equal(adjacent.res.body().toString(), '4567', 'merged body bytes');
      check.equal(adjacent.events.streams, 1, 'single range uses one stream');

      const overlap = await deliver(
        { root: fixtureRoot, multiRanges: true, start: 4, end: 15 },
        { headers: { range: 'bytes=0-3,2-5' } }
      );
      check.equal(overlap.res.statusCode, 206, 'overlap merge stays 206');
      check.equal(overlap.res.headers['content-range'], 'bytes 0-5/12', 'overlap Content-Range');
      check.equal(overlap.res.body().toString(), '456789', 'overlap body bytes');
    }
  },
  {
    name: 'merged ranges beyond eight fall back to the full body',
    async run (check) {
      const nine = await deliver(
        { root: fixtureRoot, multiRanges: true },
        { headers: { range: 'bytes=0-0,2-2,4-4,6-6,8-8,10-10,12-12,14-14,16-16' } }
      );
      check.equal(nine.res.statusCode, 200, 'nine merged ranges fall back to 200');
      check.equal(nine.res.headers['content-type'], TYPE, 'fallback keeps the file media type');
      check.deepEqual(nine.res.body(), entity, 'fallback sends the whole file');

      const eight = await deliver(
        { root: fixtureRoot, multiRanges: true },
        { headers: { range: 'bytes=0-0,2-2,4-4,6-6,8-8,10-10,12-12,14-14' } }
      );
      check.equal(eight.res.statusCode, 206, 'eight merged ranges stay multipart');
      const boundary = boundaryOf(eight.res.headers);
      check(boundary, 'eight part response has a boundary');
      const singles = [[0, 0], [2, 2], [4, 4], [6, 6], [8, 8], [10, 10], [12, 12], [14, 14]];
      check.deepEqual(eight.res.body(), expectedMultipart(boundary, singles, 21, entity), 'eight exact parts');
    }
  },
  {
    name: 'conditional requests keep their original ordering',
    async run (check) {
      const range = 'bytes=0-1,8-9';
      const base = await deliver({ root: fixtureRoot, multiRanges: true });
      check.equal(base.res.statusCode, 200, 'plain GET is 200');
      check.deepEqual(base.res.body(), entity, 'plain GET body');
      const etag = base.res.headers.etag;
      check(etag, 'etag is issued');

      const pre = await deliver(
        { root: fixtureRoot, multiRanges: true },
        { headers: { range, 'if-match': '"not-the-version"' } }
      );
      check.equal(pre.res.statusCode, 412, 'if-match failure is 412');
      check.match(pre.res.body().toString(), /Precondition Failed/, '412 error document');

      const unmodified = await deliver(
        { root: fixtureRoot, multiRanges: true },
        { headers: { range, 'if-unmodified-since': 'Wed, 01 Jan 2020 00:00:00 GMT' } }
      );
      check.equal(unmodified.res.statusCode, 412, 'if-unmodified-since failure is 412');

      const fresh = await deliver(
        { root: fixtureRoot, multiRanges: true },
        { headers: { range, 'if-none-match': etag } }
      );
      check.equal(fresh.res.statusCode, 304, 'fresh cache is 304');
      check.equal(fresh.res.body().length, 0, '304 has no body');
      check(!('content-type' in fresh.res.headers), '304 strips content headers');

      const freshDate = await deliver(
        { root: fixtureRoot, multiRanges: true },
        { headers: { range, 'if-modified-since': new Date(Date.now() + 60000).toUTCString() } }
      );
      check.equal(freshDate.res.statusCode, 304, 'fresh date is 304');

      const stale = await deliver(
        { root: fixtureRoot, multiRanges: true },
        { headers: { range, 'if-range': '"not-the-version"' } }
      );
      check.equal(stale.res.statusCode, 200, 'stale if-range falls back to 200');
      check.deepEqual(stale.res.body(), entity, 'stale if-range sends the whole file');

      const matching = await deliver(
        { root: fixtureRoot, multiRanges: true },
        { headers: { range, 'if-range': etag } }
      );
      check.equal(matching.res.statusCode, 206, 'matching if-range keeps 206');
      check(boundaryOf(matching.res.headers), 'matching if-range stays multipart');
    }
  },
  {
    name: 'unsatisfiable invalid and disabled ranges keep legacy responses',
    async run (check) {
      const unsat = await deliver(
        { root: fixtureRoot, multiRanges: true },
        { headers: { range: 'bytes=42-50' } }
      );
      check.equal(unsat.res.statusCode, 416, 'unsatisfiable is 416');
      check.equal(unsat.res.headers['content-range'], 'bytes */21', '416 Content-Range');

      const invalid = await deliver(
        { root: fixtureRoot, multiRanges: true },
        { headers: { range: 'bytes=banana' } }
      );
      check.equal(invalid.res.statusCode, 200, 'invalid syntax falls back to 200');
      check.deepEqual(invalid.res.body(), entity, 'invalid syntax sends the whole file');

      const disabled = await deliver(
        { root: fixtureRoot, multiRanges: true, acceptRanges: false },
        { headers: { range: 'bytes=0-1,8-9' } }
      );
      check.equal(disabled.res.statusCode, 200, 'acceptRanges:false ignores ranges');
      check.deepEqual(disabled.res.body(), entity, 'acceptRanges:false sends the whole file');

      const legacy = await deliver(
        { root: fixtureRoot },
        { headers: { range: 'bytes=0-1,8-9' } }
      );
      check.equal(legacy.res.statusCode, 200, 'multiRanges off keeps the old fallback');
      check.deepEqual(legacy.res.body(), entity, 'legacy fallback body');
      check.equal(legacy.events.streams, 1, 'legacy fallback uses one stream');

      const missing = await deliver(
        { root: fixtureRoot, multiRanges: true },
        { path: '/missing.bin' }
      );
      check.equal(missing.res.statusCode, 404, 'missing file is 404');
    }
  },
  {
    name: 'HEAD computes the multipart length without streaming',
    async run (check) {
      const get = await deliver(
        { root: fixtureRoot, multiRanges: true },
        { headers: { range: 'bytes=0-1,8-9' } }
      );
      check.equal(get.res.statusCode, 206, 'GET is 206');
      check.equal(get.events.streams, 2, 'GET streams both parts');
      check.equal(get.events.ends, 1, 'GET ends once');

      const head = await deliver(
        { root: fixtureRoot, multiRanges: true },
        { method: 'HEAD', headers: { range: 'bytes=0-1,8-9' } }
      );
      check.equal(head.res.statusCode, 206, 'HEAD is 206');
      check.match(head.res.headers['content-type'], /^multipart\/byteranges; boundary=/, 'HEAD multipart type');
      check.equal(head.res.headers['content-length'], get.res.headers['content-length'], 'HEAD uses the GET length');
      check.equal(head.res.body().length, 0, 'HEAD has no body');
      check.equal(head.events.streams, 0, 'HEAD creates no file stream');
      check.equal(head.events.ends, 0, 'HEAD emits no end');

      const headSingle = await deliver(
        { root: fixtureRoot, multiRanges: true },
        { method: 'HEAD', headers: { range: 'bytes=2-4' } }
      );
      check.equal(headSingle.res.statusCode, 206, 'HEAD single range is 206');
      check.equal(headSingle.res.headers['content-range'], 'bytes 2-4/21', 'HEAD single Content-Range');
      check.equal(Number(headSingle.res.headers['content-length']), 3, 'HEAD single length');
      check.equal(headSingle.res.body().length, 0, 'HEAD single has no body');
    }
  },
  {
    name: 'backpressure holds the next part until the response drains',
    async run (check) {
      const track = trackFds(fixtureRoot);
      try {
        const res = new ControlledResponse();
        const events = pipe(
          { root: fixtureRoot, multiRanges: true },
          { headers: { range: 'bytes=0-1,8-9' } },
          res
        );

        await res.waitForChunks(1); // first part header, held
        check.equal(events.streams, 0, 'no file stream before the header drains');
        res.release();
        await res.waitForChunks(2); // first part bytes
        check.equal(events.streams, 1, 'first part stream started after drain');
        res.release();
        await res.waitForChunks(3); // CRLF after first part
        res.release();
        await res.waitForChunks(4); // second part header, held
        check.equal(events.streams, 1, 'next part waits for drain');
        res.release();
        await res.waitForChunks(5); // second part bytes
        check.equal(events.streams, 2, 'second part stream started after drain');
        res.release();
        await res.waitForChunks(6); // CRLF after second part
        res.release();
        await res.waitForChunks(7); // closing boundary

        const finished = once(res, 'finish');
        res.release();
        await finished;

        check.equal(events.ends, 1, 'end fires once');
        check.equal(events.streams, 2, 'one stream per part');
        check.equal(track.opened.length, 1, 'file opened once');
        check.equal(track.closes, 1, 'handle closed once');

        const boundary = boundaryOf(res.headers);
        check(boundary, 'boundary token present');
        const expected = expectedMultipart(boundary, [[0, 1], [8, 9]], 21, entity);
        check.equal(Number(res.headers['content-length']), expected.length, 'content-length is the byte total');
        check.deepEqual(res.body(), expected, 'exact multipart body under backpressure');
      } finally {
        track.restore();
      }
    }
  },
  {
    name: 'atomic replacement after headers keeps the opened file',
    async run (check) {
      const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'multipart-replace-'));
      const oldBytes = Buffer.from('0123456789abcdefghij');
      fs.writeFileSync(path.join(dir, 'asset.bin'), oldBytes);
      fs.writeFileSync(path.join(dir, 'next.bin'), Buffer.from('ABCDEFGHIJKLMNOPQRST'));
      const track = trackFds(dir);
      try {
        const res = new ControlledResponse({ auto: true });
        const finished = once(res, 'finish');
        let replaced = false;
        const events = pipe(
          { root: dir, multiRanges: true },
          { headers: { range: 'bytes=0-1,18-19' } },
          res,
          {
            headers: () => {
              if (!replaced) {
                fs.renameSync(path.join(dir, 'next.bin'), path.join(dir, 'asset.bin'));
                replaced = true;
              }
            }
          }
        );
        await finished;
        check(replaced, 'path was replaced at the headers event');
        check.equal(res.statusCode, 206, 'status is 206');
        const boundary = boundaryOf(res.headers);
        check(boundary, 'boundary token present');
        check.deepEqual(
          res.body(),
          expectedMultipart(boundary, [[0, 1], [18, 19]], 20, oldBytes),
          'all parts come from the already opened file'
        );
        check.equal(events.streams, 2, 'one stream per part');
        check.equal(events.ends, 1, 'end fires once');
        check.equal(track.opened.length, 1, 'file opened once');
        check.equal(track.closes, 1, 'handle closed once');
      } finally {
        track.restore();
        fs.rmSync(dir, { recursive: true, force: true });
      }
    }
  },
  {
    name: 'read failure after headers aborts without an error document',
    async run (check) {
      const track = trackFds(fixtureRoot);
      const origRead = fs.read;
      // fail the second part's positioned read through the fs barrier
      fs.read = function (fd, buffer, offset, length, position, callback) {
        if (track.opened.includes(fd) && typeof position === 'number' && position >= 8) {
          process.nextTick(callback, new Error('injected read failure'));
          return;
        }
        return origRead.apply(this, arguments);
      };
      try {
        const res = new ControlledResponse({ auto: true });
        const events = pipe(
          { root: fixtureRoot, multiRanges: true },
          { headers: { range: 'bytes=0-1,8-9' } },
          res
        );
        await track.waitForClose();
        check.equal(events.streams, 2, 'second part stream was created');
        check.equal(events.ends, 0, 'no successful end after a read failure');
        check.equal(track.closes, 1, 'handle closed once');
        check.equal(res.chunks.length, 4, 'no error document is written after headers');
        check(!res.bodyEnded, 'response is not ended normally');
        check(res.destroyed, 'response is destroyed');
      } finally {
        fs.read = origRead;
        track.restore();
      }
    }
  },
  {
    name: 'client disconnect stops parts and closes the handle once',
    async run (check) {
      const track = trackFds(fixtureRoot);
      try {
        const res = new ControlledResponse();
        const events = pipe(
          { root: fixtureRoot, multiRanges: true },
          { headers: { range: 'bytes=0-1,8-9' } },
          res
        );

        await res.waitForChunks(1); // first part header, held
        res.release();
        await res.waitForChunks(2); // first part bytes
        res.release();
        await res.waitForChunks(3); // CRLF after first part
        res.release();
        await res.waitForChunks(4); // second part header, held
        check.equal(events.streams, 1, 'second part not started yet');

        // the client goes away while the response is backpressured
        res.socket.emit('close');
        res.destroy();

        check.equal(track.closes, 1, 'handle closed once');
        check.equal(track.opened.length, 1, 'file opened once');
        check.equal(events.ends, 0, 'no successful end after disconnect');
        check.equal(events.streams, 1, 'no further part stream is created');
        check.equal(res.chunks.length, 4, 'no further bytes are written');

        await res.waitForChunks(4); // barrier: state is settled
        check.equal(events.streams, 1, 'still no further part stream');
        check.equal(track.closes, 1, 'handle still closed exactly once');
      } finally {
        track.restore();
      }
    }
  },
  {
    name: 'every response kind closes the opened handle exactly once',
    async run (check) {
      const track = trackFds(fixtureRoot);
      try {
        const base = await deliver({ root: fixtureRoot, multiRanges: true });
        check.equal(base.res.statusCode, 200, 'full body is 200');
        const etag = base.res.headers.etag;

        const kinds = [
          ['full 200', { root: fixtureRoot, multiRanges: true }, null],
          ['single 206', { root: fixtureRoot, multiRanges: true }, { headers: { range: 'bytes=2-4' } }],
          ['multipart 206', { root: fixtureRoot, multiRanges: true }, { headers: { range: 'bytes=0-1,8-9' } }],
          ['HEAD', { root: fixtureRoot, multiRanges: true }, { method: 'HEAD', headers: { range: 'bytes=0-1,8-9' } }],
          ['304', { root: fixtureRoot, multiRanges: true }, { headers: { 'if-none-match': etag } }],
          ['412', { root: fixtureRoot, multiRanges: true }, { headers: { 'if-match': '"not-the-version"' } }],
          ['416', { root: fixtureRoot, multiRanges: true }, { headers: { range: 'bytes=42-50' } }]
        ];

        let expected = 1; // base request above already opened one
        check.equal(track.opened.length, 1, 'base request opened one handle');
        check.equal(track.closes, 1, 'base request closed one handle');

        for (const [label, options, reqInit] of kinds) {
          const { res } = await deliver(options, reqInit);
          expected++;
          check(res.statusCode > 0, label + ' produced a response');
          check.equal(track.opened.length, expected, label + ' opened one handle');
          check.equal(track.closes, expected, label + ' closed one handle');
        }
      } finally {
        track.restore();
      }
    }
  }
];

module.exports = { cases };
