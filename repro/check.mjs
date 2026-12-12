import { Readable } from 'node:stream';
import { pipeline } from 'node:stream/promises';
import { po } from '../index.js';

const note = '# translator: dialogue preview\r\n'.repeat(80);
const src = Buffer.from(note + 'msgid ""\r\nmsgstr ""\r\n"Content-Type: text/plain; charset=UTF-8\\n"\r\n\r\nmsgid "trail"\r\nmsgstr "步道🚶"\r\n');
const expected = po.parse(src);
const output = [];
function * fragment (buf) {
  for (let i = 0; i < buf.length; i += 11) yield buf.subarray(i, i + 11);
}
await pipeline(Readable.from(fragment(src)), po.createParseStream(), async function (items) {
  for await (const item of items) output.push(item);
});
console.log('batch:', expected.charset, expected.translations[''].trail.msgstr[0]);
console.log('stream:', output[0].charset, output[0].translations[''].trail.msgstr[0]);

const header = Buffer.from('msgid ""\nmsgstr ""\n"Content-Type: text/plain; charset=UTF-8\\n"\n');
const payload = Array.from({ length: 120 }, (_, i) =>
  `\nmsgid "detail${i}"\nmsgstr "${'へようこそ🌿'.repeat(20)}"\n`).join('');
const catalog = Buffer.concat([header, Buffer.from(payload)]);
const start = process.cpuUsage();
await pipeline(Readable.from(fragment(catalog)), po.createParseStream(), async function (items) {
  for await (const item of items) { if (!item.translations[''].detail119) throw new Error('missing translated entry'); }
});
const elapsed = process.cpuUsage(start);
console.log('small-chunk CPU us:', elapsed.user + elapsed.system);
