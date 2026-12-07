'use strict';
const path = require('node:path');
const { pipeline, finished } = require('node:stream/promises');
const busboy = require('../vendor/busboy');
const store = require('./store.cjs');

const DRAIN_TIMEOUT_CODE = 'UPLOAD_DRAIN_TIMEOUT';

function defaultSchedule(callback, milliseconds) {
  const timer = setTimeout(callback, milliseconds);
  return () => clearTimeout(timer);
}

function createUploadService({ root, sinkFactory = store.createDiskSink, schedule = defaultSchedule }) {
  if (!root) throw new TypeError('root is required');
  let phase = 'running';
  const active = new Set();
  let stopPromise = null;
  let stopSettled = false;
  let settleStop = null;
  let cancelTimer = null;
  let forced = 0;
  let drainError = null;
  const cleanupErrors = [];

  function status() {
    return { phase, active: active.size };
  }

  function finalizeStop() {
    phase = 'closed';
    stopSettled = true;
    if (cancelTimer) {
      const cancel = cancelTimer;
      cancelTimer = null;
      cancel();
    }
    const settle = settleStop;
    settleStop = null;
    if (cleanupErrors.length > 0) {
      settle.reject(new AggregateError(cleanupErrors.splice(0), 'upload service drain: request cleanup failed'));
    } else {
      settle.resolve({ forced });
    }
  }

  function maybeFinalize() {
    if (phase === 'draining' && active.size === 0 && settleStop) finalizeStop();
  }

  function onTimeout() {
    cancelTimer = null;
    if (phase !== 'draining') return;
    drainError = new Error('upload drain grace period exceeded');
    drainError.code = DRAIN_TIMEOUT_CODE;
    for (const record of active) {
      record.forced = true;
      forced += 1;
      record.req.destroy(drainError);
      if (record.parser) record.parser.destroy(drainError);
      for (const sink of record.openSinks) sink.destroy(drainError);
      record.res.destroy();
    }
  }

  function stop(options) {
    if (stopPromise) return stopPromise;
    const graceMs = options == null ? undefined : options.graceMs;
    if (typeof graceMs !== 'number' || !Number.isFinite(graceMs) || graceMs < 0) {
      throw new TypeError('stop({graceMs}) requires a finite non-negative number');
    }
    phase = 'draining';
    stopPromise = new Promise((resolve, reject) => { settleStop = { resolve, reject }; });
    if (active.size === 0) finalizeStop();
    else cancelTimer = schedule(onTimeout, graceMs);
    return stopPromise;
  }

  async function handle(req, res) {
    res.on('error', () => {});
    if (phase !== 'running') {
      // Refused before any resource is allocated: no request directory,
      // no parser, no file sink. The host server stays up for /health.
      req.on('error', () => {});
      res.statusCode = 503;
      res.setHeader('Connection', 'close');
      res.end();
      return;
    }
    const record = {
      req,
      res,
      directory: null,
      parser: null,
      openSinks: new Set(),
      sinkCloses: [],
      writes: [],
      forced: false,
      reqFailure: null,
    };
    active.add(record);
    const onReqError = (error) => {
      if (!record.reqFailure) record.reqFailure = error;
      if (record.parser) record.parser.destroy(record.reqFailure);
    };
    req.on('error', onReqError);
    req.once('aborted', () => onReqError(new Error('request aborted')));
    let cleanupError = null;
    try {
      const directory = await store.makeRequestDir(root);
      record.directory = directory;
      if (record.forced) throw drainError;
      if (record.reqFailure) throw record.reqFailure;
      const files = [], fields = {};
      let parser;
      try {
        parser = record.parser = busboy({ headers: req.headers });
        parser.on('field', (name, value) => { fields[name] = value; });
        parser.on('file', (field, source, info) => {
          const filename = path.join(directory, String(files.length));
          const sink = sinkFactory(filename);
          record.openSinks.add(sink);
          record.sinkCloses.push(new Promise((resolve) => {
            sink.once('close', () => { record.openSinks.delete(sink); resolve(); });
          }));
          files.push({ field, name: info.filename, path: filename });
          const write = pipeline(source, sink).catch((error) => { parser.destroy(error); throw error; });
          write.catch(() => {});
          record.writes.push(write);
        });
        const parsed = finished(parser);
        req.pipe(parser);
        await parsed;
        await Promise.all(record.writes);
        // A finished file stream is not enough: the disk sink may still be
        // stuck in its last write, _final or _destroy. Wait for real closes.
        await Promise.all(record.sinkCloses);
        res.setHeader('Content-Type', 'application/json');
        res.statusCode = 201;
        res.end(JSON.stringify({ directory, fields, files }));
      } catch (error) {
        if (parser) parser.destroy(error);
        for (const sink of record.openSinks) sink.destroy(error);
        await Promise.allSettled(record.writes);
        await Promise.all(record.sinkCloses);
        try {
          await store.removeRequest(directory);
        } catch (removeError) {
          cleanupError = removeError;
        }
        if (!res.destroyed) {
          res.statusCode = 400;
          res.end(JSON.stringify({ error: error.message }));
        }
      }
    } catch (error) {
      // Directory stage: creation itself failed, or the request was
      // cancelled (drain deadline / client failure) while it was pending.
      if (record.directory) {
        try {
          await store.removeRequest(record.directory);
        } catch (removeError) {
          cleanupError = removeError;
        }
      }
      if (!res.destroyed) {
        res.statusCode = 400;
        res.end(JSON.stringify({ error: error.message }));
      }
    } finally {
      active.delete(record);
      if (cleanupError && stopPromise && !stopSettled) {
        cleanupErrors.push(cleanupError);
        cleanupError = null;
      }
      maybeFinalize();
    }
    if (cleanupError) throw cleanupError;
  }

  return { handle, stop, status };
}
module.exports = { createUploadService };
