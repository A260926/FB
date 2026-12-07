'use strict';
const path = require('node:path');
const { pipeline, finished } = require('node:stream/promises');
const busboy = require('../vendor/busboy');
const store = require('./store.cjs');

function createUploadService({ root, sinkFactory = store.createDiskSink }) {
  if (!root) throw new TypeError('root is required');
  async function handle(req, res) {
    const directory = await store.makeRequestDir(root);
    const writes = [], sinks = [], files = [], fields = {};
    let parser;
    try {
      parser = busboy({ headers: req.headers });
      parser.on('field', (name, value) => { fields[name] = value; });
      parser.on('file', (field, source, info) => {
        const filename = path.join(directory, String(files.length));
        const sink = sinkFactory(filename);
        sinks.push(sink);
        files.push({ field, name: info.filename, path: filename });
        const write = pipeline(source, sink).catch(error => { parser.destroy(error); throw error; });
        write.catch(() => {});
        writes.push(write);
      });
      const parsed = finished(parser);
      req.pipe(parser);
      await parsed;
      await Promise.all(writes);
      res.setHeader('Content-Type', 'application/json');
      res.statusCode = 201;
      res.end(JSON.stringify({ directory, fields, files }));
    } catch (error) {
      if (parser) parser.destroy(error);
      for (const sink of sinks) sink.destroy(error);
      await Promise.allSettled(writes);
      await store.removeRequest(directory);
      if (!res.destroyed) {
        res.statusCode = 400;
        res.end(JSON.stringify({ error: error.message }));
      }
    }
  }
  return { handle };
}
module.exports = { createUploadService };
