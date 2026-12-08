// Feed an XML file to SaxesParser in one piece and in random-sized chunks,
// then compare the two event streams and the parse speed.
//
//   node scripts/split-check.mjs [--min N] [--max N] [--seed N] [--string] [file]
//
// Chunks are Buffer slices unless --string is given (then the decoded text is
// cut instead).
import { readFileSync } from "node:fs";

import { SaxesParser } from "../src/saxes.ts";

const args = process.argv.slice(2);
const opt = { min: 1, max: 512, seed: 1, string: false, file: "examples/data/feed.xml" };
for (let i = 0; i < args.length; i++) {
  const a = args[i];
  if (a === "--string") opt.string = true;
  else if (a.startsWith("--")) opt[a.slice(2)] = Number(args[++i]);
  else opt.file = a;
}

const bytes = readFileSync(opt.file);
const text = bytes.toString("utf8");

function collect(chunks) {
  const events = [];
  const parser = new SaxesParser({ xmlns: true });
  parser.on("text", t => events.push(["text", t]));
  parser.on("cdata", t => events.push(["cdata", t]));
  parser.on("comment", t => events.push(["comment", t]));
  parser.on("processinginstruction", pi => events.push(["pi", pi.target, pi.body]));
  parser.on("opentag", tag => events.push(["open", tag.name,
    Object.values(tag.attributes).map(a => [a.name, a.value])]));
  parser.on("closetag", tag => events.push(["close", tag.name]));
  parser.on("error", err => events.push(["error", err.message]));
  for (const c of chunks) parser.write(c);
  parser.close();
  return events;
}

function split(input, seed) {
  let s = seed >>> 0;
  const out = [];
  for (let i = 0; i < input.length;) {
    s = (Math.imul(s, 1103515245) + 12345) >>> 0;
    const n = opt.min + (s % (opt.max - opt.min + 1));
    out.push(input.slice(i, i + n));
    i += n;
  }
  return out;
}

function timed(chunks) {
  collect(chunks);
  const times = [];
  for (let k = 0; k < 5; k++) {
    const t0 = process.hrtime.bigint();
    collect(chunks);
    times.push(Number(process.hrtime.bigint() - t0) / 1e6);
  }
  times.sort((a, b) => a - b);
  return times[2];
}

// Time the one-piece parse first so that it runs in a clean process.
const whole = [opt.string ? text : bytes];
const pieces = split(opt.string ? text : bytes, opt.seed);
const a = collect(whole);
const tw = timed(whole);
const b = collect(pieces);
const tc = timed(pieces);
let first = -1;
for (let i = 0; i < Math.max(a.length, b.length); i++) {
  if (JSON.stringify(a[i]) !== JSON.stringify(b[i])) {
    first = i;
    break;
  }
}

const mb = bytes.length / 1e6;
console.log(`file: ${opt.file} (${bytes.length} bytes), ${pieces.length} chunks of ${opt.min}..${opt.max} ${opt.string ? "chars" : "bytes"}`);
console.log(`events: whole=${a.length} chunked=${b.length} ${first < 0 ? "identical" : "DIFFERENT"}`);
if (first >= 0) {
  console.log(`first difference at event #${first}:`);
  console.log(`  whole:   ${JSON.stringify(a[first])}`);
  console.log(`  chunked: ${JSON.stringify(b[first])}`);
}
console.log(`whole:   ${tw.toFixed(1)} ms  ${(mb / (tw / 1000)).toFixed(1)} MB/s`);
console.log(`chunked: ${tc.toFixed(1)} ms  ${(mb / (tc / 1000)).toFixed(1)} MB/s`);
