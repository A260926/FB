'use strict';
// Shutdown checks for the upload service: drain, force and isolation groups.
// Ordering is determined with controlled Readables/Writables and a controllable
// schedule() clock instead of real timers.
const fs = require('node:fs');
const fsp = require('node:fs/promises');
const os = require('node:os');
const path = require('node:path');
const { Readable, Writable } = require('node:stream');
const { createUploadService } = require('../app/upload-service.cjs');
const store = require('../app/store.cjs');

const fixture = JSON.parse(fs.readFileSync(path.join(__dirname, '../fixtures/request.json')));
const body = fs.readFileSync(path.join(__dirname, '../fixtures/two-files.multipart'));
// Offset of the final closing boundary: everything before it carries both files.
const finalBoundary = body.indexOf(Buffer.from('\r\n--upload-boundary--'));

const tick = () => new Promise(resolve => setImmediate(resolve));

async function until(condition, message) {
  const deadline = Date.now() + 8000;
  while (!condition()) {
    if (Date.now() > deadline) throw new Error('condition not reached: ' + message);
    await tick();
  }
}

function deferred() {
  let resolve, reject;
  const promise = new Promise((res, rej) => { resolve = res; reject = rej; });
  return { promise, resolve, reject };
}

// Controlled request body: pushes the queued chunks as they are read.
// With stall the stream stays open once the chunks are exhausted.
function fakeRequest(chunks, { stall = false } = {}) {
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

class FakeResponse extends Writable {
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

// Controllable clock: records scheduled tasks, fire() triggers them explicitly.
function createClock() {
  const tasks = [];
  const schedule = (callback, milliseconds) => {
    const task = { callback, milliseconds, cancelled: false, fired: false };
    tasks.push(task);
    return () => { task.cancelled = true; };
  };
  schedule.tasks = tasks;
  schedule.fire = (index = 0) => {
    const task = tasks[index];
    if (!task || task.cancelled || task.fired) return;
    task.fired = true;
    task.callback();
  };
  return schedule;
}

// Writable sinks honouring autoDestroy/emitClose. When holdClose is set the
// _destroy callback is captured so the test decides when 'close' really happens.
function sinkFactoryFactory({ holdClose = false, failWrites = false } = {}) {
  const sinks = [];
  const factory = filename => {
    const sink = new Writable({
      autoDestroy: true,
      emitClose: true,
      write(chunk, encoding, callback) {
        if (failWrites) { callback(new Error('disk write failed')); return; }
        sink.chunks.push(Buffer.from(chunk));
        callback();
      },
      destroy(error, callback) {
        sink.destroyEntered = true;
        sink.destroyError = error || null;
        sink.releaseClose = () => callback(error);
        if (!holdClose) sink.releaseClose();
      },
    });
    sink.filename = filename;
    sink.chunks = [];
    sink.destroyEntered = false;
    sinks.push(sink);
    return sink;
  };
  factory.sinks = sinks;
  return factory;
}

async function tempRoot() {
  return fsp.mkdtemp(path.join(os.tmpdir(), 'upload-shutdown-'));
}

const cases = [
  {
    group: 'drain',
    name: 'natural drain completes in-flight upload then closes',
    async run(check) {
      const root = await tempRoot();
      try {
        const clock = createClock();
        const sinkFactory = sinkFactoryFactory({ holdClose: true });
        const service = createUploadService({ root, sinkFactory, schedule: clock });
        const req = fakeRequest([body]);
        const res = new FakeResponse();
        const work = service.handle(req, res);
        await until(() => sinkFactory.sinks.length === 2 && sinkFactory.sinks.every(s => s.destroyEntered),
          'both sinks stuck in _destroy');
        check(service.status().active === 1, 'request stays active while sinks are stuck in _destroy');
        check(res.writableFinished === false, 'response not finished before sinks close');
        const stopping = service.stop({ graceMs: 500 });
        check(service.status().phase === 'draining', 'stop switches phase to draining synchronously');
        check(clock.tasks.length === 1 && clock.tasks[0].milliseconds === 500, 'grace timer scheduled with graceMs');
        let settled = false;
        stopping.then(() => { settled = true; });
        await tick();
        check(!settled, 'stop promise pending while a sink close is outstanding');
        for (const sink of sinkFactory.sinks) sink.releaseClose();
        await work;
        const result = await stopping;
        check(result.forced === 0, 'natural drain reports zero forced requests');
        check(res.statusCode === 201, 'completed upload still returns 201');
        check(sinkFactory.sinks.every(s => s.closed), 'every sink really closed');
        check(clock.tasks[0].cancelled === true, 'pending timer cancelled when drain completes');
        check(service.status().phase === 'closed' && service.status().active === 0, 'service ends closed and idle');
        const receipt = JSON.parse(res.body.toString());
        check(receipt.files.length === 2 && receipt.fields.description === fixture.fields.description,
          'receipt keeps the existing format');
      } finally {
        await fsp.rm(root, { recursive: true, force: true });
      }
    },
  },
  {
    group: 'drain',
    name: 'stop waits for the last delayed sink close',
    async run(check) {
      const root = await tempRoot();
      try {
        const clock = createClock();
        const sinkFactory = sinkFactoryFactory({ holdClose: true });
        const service = createUploadService({ root, sinkFactory, schedule: clock });
        const req = fakeRequest([body]);
        const res = new FakeResponse();
        const work = service.handle(req, res);
        await until(() => sinkFactory.sinks.length === 2 && sinkFactory.sinks.every(s => s.destroyEntered),
          'both sinks stuck in _destroy');
        const stopping = service.stop({ graceMs: 50 });
        let settled = false;
        stopping.then(() => { settled = true; });
        sinkFactory.sinks[0].releaseClose();
        await tick(); await tick();
        check(!settled, 'first closed sink is not enough: stop still waits for the last one');
        check(service.status().active === 1, 'request still active with one sink open');
        sinkFactory.sinks[1].releaseClose();
        await work;
        const result = await stopping;
        check(settled && result.forced === 0, 'stop resolves once the last sink closed');
        check(res.statusCode === 201, 'upload completed after all sinks closed');
      } finally {
        await fsp.rm(root, { recursive: true, force: true });
      }
    },
  },
  {
    group: 'drain',
    name: 'draining refuses new uploads without touching disk',
    async run(check) {
      const root = await tempRoot();
      try {
        const clock = createClock();
        const sinkFactory = sinkFactoryFactory({ holdClose: true });
        const service = createUploadService({ root, sinkFactory, schedule: clock });
        const req = fakeRequest([body]);
        const res = new FakeResponse();
        const work = service.handle(req, res);
        await until(() => sinkFactory.sinks.length === 2, 'first upload parsed');
        const stopping = service.stop({ graceMs: 100 });
        const refusedReq = fakeRequest([body]);
        const refusedRes = new FakeResponse();
        await service.handle(refusedReq, refusedRes);
        check(refusedRes.statusCode === 503, 'late handle gets 503');
        check(refusedRes.body.length === 0, 'refusal body is empty');
        check(refusedRes.getHeader('Connection') === 'close', 'refusal carries Connection: close');
        check(sinkFactory.sinks.length === 2, 'refused request created no file sink');
        check((await fsp.readdir(root)).length === 1, 'refused request created no directory');
        check(service.status().active === 1, 'refused request never counted as active');
        for (const sink of sinkFactory.sinks) sink.releaseClose();
        await work;
        await stopping;
        const lateRes = new FakeResponse();
        await service.handle(fakeRequest([body]), lateRes);
        check(lateRes.statusCode === 503, 'closed service keeps refusing uploads');
        check(service.status().phase === 'closed', 'service does not accept work again after drain');
      } finally {
        await fsp.rm(root, { recursive: true, force: true });
      }
    },
  },
  {
    group: 'drain',
    name: 'parallel uploads all complete during drain',
    async run(check) {
      const root = await tempRoot();
      try {
        const clock = createClock();
        const sinkFactory = sinkFactoryFactory({ holdClose: true });
        const service = createUploadService({ root, sinkFactory, schedule: clock });
        const reqA = fakeRequest([body]);
        const resA = new FakeResponse();
        const reqB = fakeRequest([body]);
        const resB = new FakeResponse();
        const workA = service.handle(reqA, resA);
        const workB = service.handle(reqB, resB);
        await until(() => sinkFactory.sinks.length === 4 && sinkFactory.sinks.every(s => s.destroyEntered),
          'both uploads stuck in sink _destroy');
        check(service.status().active === 2, 'both requests active');
        const stopping = service.stop({ graceMs: 25 });
        for (const sink of sinkFactory.sinks) sink.releaseClose();
        await Promise.all([workA, workB]);
        const result = await stopping;
        check(result.forced === 0, 'no request forced when all finish in time');
        check(resA.statusCode === 201 && resB.statusCode === 201, 'both uploads returned 201');
        const receiptA = JSON.parse(resA.body.toString());
        const receiptB = JSON.parse(resB.body.toString());
        check(receiptA.directory !== receiptB.directory, 'each request gets its own directory');
        check((await fsp.readdir(root)).length === 2, 'successful uploads keep their directories');
        check(service.status().phase === 'closed' && service.status().active === 0, 'service closed after draining both');
      } finally {
        await fsp.rm(root, { recursive: true, force: true });
      }
    },
  },
  {
    group: 'drain',
    name: 'invalid graceMs throws synchronously without changing state',
    async run(check) {
      const root = await tempRoot();
      try {
        const clock = createClock();
        const sinkFactory = sinkFactoryFactory();
        const service = createUploadService({ root, sinkFactory, schedule: clock });
        for (const bad of [-1, NaN, Infinity, '100', undefined]) {
          let threw = null;
          try { service.stop(bad === undefined ? {} : { graceMs: bad }); } catch (error) { threw = error; }
          check(threw instanceof TypeError, `graceMs ${String(bad)} rejected with TypeError`);
        }
        check(service.status().phase === 'running', 'service still running after invalid stop attempts');
        check(clock.tasks.length === 0, 'no timer scheduled by invalid stop attempts');
        const req = fakeRequest([body]);
        const res = new FakeResponse();
        await service.handle(req, res);
        check(res.statusCode === 201, 'service still accepts uploads after invalid stops');
        const result = await service.stop({ graceMs: 10 });
        check(result.forced === 0 && service.status().phase === 'closed', 'valid stop drains the idle service');
      } finally {
        await fsp.rm(root, { recursive: true, force: true });
      }
    },
  },
  {
    group: 'force',
    name: 'deadline aborts stalled upload with shared drain error',
    async run(check) {
      const root = await tempRoot();
      try {
        const clock = createClock();
        const sinkFactory = sinkFactoryFactory();
        const service = createUploadService({ root, sinkFactory, schedule: clock });
        const req = fakeRequest([body.subarray(0, finalBoundary)], { stall: true });
        const reqErrors = [];
        req.on('error', error => reqErrors.push(error));
        const res = new FakeResponse();
        const work = service.handle(req, res);
        await until(() => sinkFactory.sinks.length === 2, 'both file sinks created');
        const stopping = service.stop({ graceMs: 40 });
        check(clock.tasks[0].milliseconds === 40, 'deadline scheduled with the given grace');
        clock.fire();
        const result = await stopping;
        await work;
        check(result.forced === 1, 'one request forced by the deadline');
        check(reqErrors.length === 1 && reqErrors[0].code === 'UPLOAD_DRAIN_TIMEOUT',
          'request stream failed with UPLOAD_DRAIN_TIMEOUT');
        const errored = sinkFactory.sinks.filter(s => s.destroyError);
        check(errored.length > 0 && errored[0].destroyError === reqErrors[0],
          'same Error object propagated to the cancellable streams');
        check(sinkFactory.sinks.every(s => s.closed), 'all sinks closed after the abort');
        check(res.destroyed === true && res.statusCode !== 201, 'response disconnected, no 201');
        check((await fsp.readdir(root)).length === 0, 'request directory removed after abort');
        check(service.status().phase === 'closed' && service.status().active === 0, 'service closed after forced drain');
      } finally {
        await fsp.rm(root, { recursive: true, force: true });
      }
    },
  },
  {
    group: 'force',
    name: 'zero grace runs the timeout branch immediately',
    async run(check) {
      const root = await tempRoot();
      try {
        const clock = createClock();
        const sinkFactory = sinkFactoryFactory();
        const service = createUploadService({ root, sinkFactory, schedule: clock });
        const req = fakeRequest([body.subarray(0, 100)], { stall: true });
        const res = new FakeResponse();
        const work = service.handle(req, res);
        await until(() => service.status().active === 1, 'request accepted');
        const stopping = service.stop({ graceMs: 0 });
        check(clock.tasks.length === 1 && clock.tasks[0].milliseconds === 0, 'zero grace scheduled as zero');
        clock.fire();
        const result = await stopping;
        await work;
        check(result.forced === 1, 'stalled request forced with zero grace');
        check(res.destroyed === true, 'response disconnected on immediate timeout');
        check((await fsp.readdir(root)).length === 0, 'request directory removed');
      } finally {
        await fsp.rm(root, { recursive: true, force: true });
      }
    },
  },
  {
    group: 'force',
    name: 'stop during directory creation still reclaims the directory',
    async run(check) {
      const root = await tempRoot();
      const clock = createClock();
      const sinkFactory = sinkFactoryFactory();
      const gate = deferred();
      const original = store.makeRequestDir;
      store.makeRequestDir = async target => {
        const directory = await original(target);
        await gate.promise;
        return directory;
      };
      try {
        const service = createUploadService({ root, sinkFactory, schedule: clock });
        const req = fakeRequest([body]);
        const res = new FakeResponse();
        const work = service.handle(req, res);
        await until(() => service.status().active === 1, 'pending mkdir counts as active');
        check(sinkFactory.sinks.length === 0, 'no sink created while directory is pending');
        const stopping = service.stop({ graceMs: 10 });
        clock.fire();
        gate.resolve();
        const result = await stopping;
        await work;
        check(result.forced === 1, 'request forced while its directory was being created');
        check(sinkFactory.sinks.length === 0, 'parser and sinks never created after cancel');
        check(res.destroyed === true, 'response disconnected');
        check((await fsp.readdir(root)).length === 0, 'created directory reclaimed after cancel');
        check(service.status().phase === 'closed' && service.status().active === 0, 'service closed');
      } finally {
        store.makeRequestDir = original;
        await fsp.rm(root, { recursive: true, force: true });
      }
    },
  },
  {
    group: 'force',
    name: 'cleanup failure rejects stop with AggregateError',
    async run(check) {
      const root = await tempRoot();
      const clock = createClock();
      const sinkFactory = sinkFactoryFactory();
      const original = store.removeRequest;
      const failed = [];
      store.removeRequest = async directory => {
        const error = new Error('simulated cleanup failure');
        error.code = 'EPERM';
        error.path = directory;
        failed.push(directory);
        throw error;
      };
      try {
        const service = createUploadService({ root, sinkFactory, schedule: clock });
        const req = fakeRequest([body.subarray(0, finalBoundary)], { stall: true });
        const res = new FakeResponse();
        const work = service.handle(req, res);
        await until(() => sinkFactory.sinks.length === 2, 'upload in flight');
        const stopping = service.stop({ graceMs: 5 });
        clock.fire();
        let rejection = null;
        try { await stopping; } catch (error) { rejection = error; }
        await work;
        check(rejection instanceof AggregateError, 'stop rejects with AggregateError on cleanup failure');
        check(rejection && rejection.errors.length === 1, 'one cleanup error preserved');
        check(rejection && rejection.errors[0].path === failed[0], 'cleanup error keeps the request path');
        check(rejection && rejection.errors[0].code === 'EPERM', 'original cleanup error object preserved');
        check(service.status().phase === 'closed' && service.status().active === 0,
          'service still ends closed after cleanup failure');
      } finally {
        store.removeRequest = original;
        await fsp.rm(root, { recursive: true, force: true });
      }
    },
  },
  {
    group: 'force',
    name: 'repeated stop returns the same promise and keeps the first deadline',
    async run(check) {
      const root = await tempRoot();
      try {
        const clock = createClock();
        const sinkFactory = sinkFactoryFactory({ holdClose: true });
        const service = createUploadService({ root, sinkFactory, schedule: clock });
        const req = fakeRequest([body]);
        const res = new FakeResponse();
        const work = service.handle(req, res);
        await until(() => sinkFactory.sinks.length === 2 && sinkFactory.sinks.every(s => s.destroyEntered),
          'upload stuck in sink _destroy');
        const first = service.stop({ graceMs: 300 });
        const second = service.stop({ graceMs: 0 });
        check(first === second, 'repeated stop returns the identical promise');
        check(clock.tasks.length === 1 && clock.tasks[0].milliseconds === 300,
          'first deadline kept, later arguments ignored');
        for (const sink of sinkFactory.sinks) sink.releaseClose();
        await work;
        const result = await first;
        check(result.forced === 0, 'drain completed naturally under the first deadline');
        check(clock.tasks[0].cancelled === true, 'timer cancelled exactly once');
        const third = service.stop({ graceMs: 9999 });
        check(third === first && clock.tasks.length === 1, 'no new timer or cleanup after settle');
      } finally {
        await fsp.rm(root, { recursive: true, force: true });
      }
    },
  },
  {
    group: 'isolation',
    name: 'client abort cleans up its request without touching the peer',
    async run(check) {
      const root = await tempRoot();
      try {
        const clock = createClock();
        const sinkFactory = sinkFactoryFactory();
        const service = createUploadService({ root, sinkFactory, schedule: clock });
        const reqA = fakeRequest([body.subarray(0, finalBoundary)], { stall: true });
        const resA = new FakeResponse();
        const reqB = fakeRequest([body]);
        const resB = new FakeResponse();
        const workA = service.handle(reqA, resA);
        const workB = service.handle(reqB, resB);
        await until(() => sinkFactory.sinks.length === 4, 'both uploads parsing');
        const reset = new Error('client reset');
        reqA.destroy(reset);
        await workA;
        check(resA.statusCode === 400, 'aborted request does not produce 201');
        await workB;
        check(resB.statusCode === 201, 'peer upload completes despite the abort');
        const receiptB = JSON.parse(resB.body.toString());
        check(receiptB.files.length === 2, 'peer receipt intact');
        const remaining = await fsp.readdir(root);
        check(remaining.length === 1 && remaining[0] === path.basename(receiptB.directory),
          'aborted request directory removed, peer directory kept');
        const result = await service.stop({ graceMs: 5 });
        check(result.forced === 0, 'stop after the abort drains with nothing forced');
        check(service.status().phase === 'closed', 'service closed');
      } finally {
        await fsp.rm(root, { recursive: true, force: true });
      }
    },
  },
  {
    group: 'isolation',
    name: 'disk write error fails one upload only',
    async run(check) {
      const root = await tempRoot();
      try {
        const clock = createClock();
        const good = sinkFactoryFactory();
        const bad = sinkFactoryFactory({ failWrites: true });
        let calls = 0;
        const sinkFactory = filename => (++calls === 1 ? bad : good)(filename);
        const service = createUploadService({ root, sinkFactory, schedule: clock });
        const reqA = fakeRequest([body]);
        const resA = new FakeResponse();
        const reqB = fakeRequest([body]);
        const resB = new FakeResponse();
        const workA = service.handle(reqA, resA);
        await until(() => bad.sinks.length === 1, 'first sink created');
        const workB = service.handle(reqB, resB);
        await Promise.all([workA, workB]);
        check(resA.statusCode === 400, 'failing upload gets 400, not 201');
        check(resB.statusCode === 201, 'second upload unaffected by the disk error');
        check(good.sinks.every(s => s.closed) && bad.sinks.every(s => s.closed), 'all sinks closed');
        const remaining = await fsp.readdir(root);
        const receiptB = JSON.parse(resB.body.toString());
        check(remaining.length === 1 && remaining[0] === path.basename(receiptB.directory),
          'failed request directory removed, no partial files left');
        const result = await service.stop({ graceMs: 5 });
        check(result.forced === 0 && service.status().phase === 'closed', 'service drains cleanly afterwards');
      } finally {
        await fsp.rm(root, { recursive: true, force: true });
      }
    },
  },
  {
    group: 'isolation',
    name: 'malformed body fails its request and service keeps running',
    async run(check) {
      const root = await tempRoot();
      try {
        const clock = createClock();
        const sinkFactory = sinkFactoryFactory();
        const service = createUploadService({ root, sinkFactory, schedule: clock });
        const badReq = fakeRequest([Buffer.from('this is not a multipart body at all')]);
        const badRes = new FakeResponse();
        await service.handle(badReq, badRes);
        check(badRes.statusCode === 400, 'parse error reported as 400');
        check((await fsp.readdir(root)).length === 0, 'no directory or partial files left behind');
        check(service.status().phase === 'running', 'service still running after a parse error');
        const req = fakeRequest([body]);
        const res = new FakeResponse();
        await service.handle(req, res);
        check(res.statusCode === 201, 'next well-formed upload still succeeds');
        const result = await service.stop({ graceMs: 5 });
        check(result.forced === 0 && service.status().phase === 'closed', 'service drains and closes');
      } finally {
        await fsp.rm(root, { recursive: true, force: true });
      }
    },
  },
];

module.exports = { cases };
