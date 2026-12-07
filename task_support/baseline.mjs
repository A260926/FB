import assert from 'node:assert/strict';
import {createRequire} from 'node:module';
import {spawnSync} from 'node:child_process';
const require = createRequire(import.meta.url);
const busboy = require('../lib/index.js');

function body(boundary, parts) {
  const buffers = [];
  for (const part of parts) {
    buffers.push(Buffer.from(`--${boundary}\r\n${part.headers.join('\r\n')}\r\n\r\n`));
    buffers.push(Buffer.isBuffer(part.data) ? part.data : Buffer.from(part.data));
    buffers.push(Buffer.from('\r\n'));
  }
  buffers.push(Buffer.from(`--${boundary}--\r\n`));
  return Buffer.concat(buffers);
}

function parse(input, config = {}, stride = 7) {
  return new Promise((resolve, reject) => {
    const parser = busboy({headers: {'content-type': 'multipart/form-data; boundary=outer'}, ...config});
    const files = [], fields = [], limits = [];
    parser.on('field', (name, value, info) => fields.push({name, value, info}));
    parser.on('file', (name, stream, info) => {
      const file = {name, ...info, chunks: [], limited: 0};
      files.push(file);
      stream.on('data', chunk => file.chunks.push(chunk));
      stream.on('limit', () => file.limited++);
      stream.on('error', reject);
      stream.on('end', () => {
        file.bytes = Buffer.concat(file.chunks);
        delete file.chunks;
        file.truncated = stream.truncated;
      });
    });
    for (const event of ['filesLimit', 'fieldsLimit', 'partsLimit'])
      parser.on(event, () => limits.push(event));
    parser.once('error', reject);
    parser.once('close', () => resolve({files, fields, limits}));
    for (let offset = 0; offset < input.length; offset += stride)
      parser.write(input.subarray(offset, offset + stride));
    parser.end();
  });
}

const flat = body('outer', [
  {headers: ['Content-Disposition: form-data; name="title"'], data: '问候'},
  {headers: ['Content-Disposition: form-data; name="docs"; filename="a.bin"', 'Content-Type: application/octet-stream'], data: Buffer.from([0, 255, 13, 10, 65, 66])},
  {headers: ['Content-Disposition: form-data; name="docs"; filename="b.txt"'], data: 'second'},
]);
const normal = await parse(flat);
assert.deepEqual(normal.fields.map(({name, value}) => [name, value]), [['title', '问候']]);
assert.deepEqual(normal.files.map(({name, filename}) => [name, filename]), [['docs', 'a.bin'], ['docs', 'b.txt']]);
assert.deepEqual(normal.files[0].bytes, Buffer.from([0, 255, 13, 10, 65, 66]));
assert.equal(normal.files[1].bytes.toString(), 'second');
assert.deepEqual(normal.limits, []);
const truncated = await parse(flat, {limits: {fileSize: 3, files: 1}}, 1);
assert.equal(truncated.files.length, 1);
assert.deepEqual(truncated.files[0].bytes, Buffer.from([0, 255, 13]));
assert.equal(truncated.files[0].truncated, true);
assert.equal(truncated.files[0].limited, 1);
assert.deepEqual(truncated.limits, ['filesLimit']);

const inner = body('inner', [
  {headers: ['Content-Disposition: attachment; filename="nested.txt"', 'Content-Type: text/plain'], data: 'nested payload'},
]);
const nested = body('outer', [
  {headers: ['Content-Disposition: form-data; name="docs"', 'Content-Type: multipart/mixed; boundary=inner'], data: inner},
]);
const legacy = await parse(nested);
assert.equal(legacy.files.length, 0);
assert.equal(legacy.fields.length, 1);
assert.equal(legacy.fields[0].name, 'docs');
assert.equal(legacy.fields[0].value, inner.toString());
const probe = await parse(nested, {nestedMultipart: true});
console.log(`CAPABILITY configuredNestedFiles=${probe.files.length} mixedReturnedAsField=${probe.fields.length === 1}`);

const upstream = spawnSync(process.execPath, ['test/test.js'], {encoding: 'utf8', timeout: 30000});
assert.equal(upstream.status, 0, upstream.stdout + upstream.stderr);
console.log(`UPSTREAM_OK suites=${(upstream.stdout.match(/> Running /g) || []).length}`);
console.log('BASELINE_OK flat-files=2 unicode-field=true binary-bytes=true fileSize=3 filesLimit=once legacy-mixed=raw-field');
