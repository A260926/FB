#!/usr/bin/env node
// Adversarial split verification: feed the same manifest through
// LineStream/ParseStream/Parser under many chunking strategies and require
// byte-identical event sequences and manifests versus a one-shot parse.
// Also verifies per-push delivery timing: an event may only fire in the push
// that contains the newline terminating its line (or in end() for a trailing
// line without a newline).
import { LineStream, ParseStream, Parser } from '../src/index.js';

const stringify = (v) => JSON.stringify(v, (k, x) => (ArrayBuffer.isView(x) ? Array.from(x) : x));

function rng(seed) {
  let s = seed >>> 0 || 1;

  return () => {
    s ^= s << 13;
    s ^= s >>> 17;
    s ^= s << 5;
    return (s >>> 0) / 4294967296;
  };
}
const hex = (r, n) => Array.from({length: n}, () => Math.floor(r() * 16).toString(16)).join('');

function livePlaylist(segments, seed, eol = '\n') {
  const r = rng(seed);
  const lines = [
    '#EXTM3U',
    '#EXT-X-VERSION:9',
    '#EXT-X-TARGETDURATION:4',
    '#EXT-X-SERVER-CONTROL:CAN-BLOCK-RELOAD=YES,PART-HOLD-BACK=1.0,CAN-SKIP-UNTIL=24.0',
    '#EXT-X-PART-INF:PART-TARGET=0.33334',
    '#EXT-X-MEDIA-SEQUENCE:1000',
    '#EXT-X-MAP:URI="init.mp4",BYTERANGE="720@0"'
  ];

  for (let i = 0; i < segments; i++) {
    const n = 1000 + i;

    if (i % 8 === 0) {
      lines.push(`#EXT-X-KEY:METHOD=AES-128,URI="https://keys.example.com/k?id=${n},rot=${i / 8}",IV=0x${hex(r, 32)}`);
    }
    if (i % 25 === 24) {
      lines.push('#EXT-X-DISCONTINUITY');
      lines.push(`#EXT-X-DISCONTINUITY-SEQUENCE:${(i + 1) / 25}`);
    }
    lines.push(`#EXT-X-PROGRAM-DATE-TIME:2026-12-09T08:${String(Math.floor(i / 15) % 60).padStart(2, '0')}:${String((i * 4) % 60).padStart(2, '0')}.000Z`);
    for (let p = 0; p < 3; p++) {
      lines.push(`#EXT-X-PART:DURATION=0.33334,URI="seg${n}.part${p}.m4s"${p === 0 ? ',INDEPENDENT=YES' : ''}`);
    }
    if (i % 10 === 3) {
      lines.push(`#EXT-X-DATERANGE:ID="ad-${n}",CLASS="com.example.ad",START-DATE="2026-12-09T08:00:${String(i % 60).padStart(2, '0')}Z",DURATION=15.0,X-AD-TAGS="pre,mid,post"`);
    }
    lines.push(`#EXTINF:${(3.9 + r() * 0.2).toFixed(5)},live`);
    lines.push(i % 3 ? `seg${n}.m4s` : `seg${n}.m4s?token=${hex(r, 12)}&exp=${1765000000 + i}`);
  }
  lines.push(`#EXT-X-PRELOAD-HINT:TYPE=PART,URI="seg${1000 + segments}.part0.m4s"`);
  return lines.join(eol) + eol;
}

const master = [
  '#EXTM3U',
  '#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID="aud",NAME="en",DEFAULT=YES,URI="aud.m3u8?token=ab,cd"',
  '#EXT-X-STREAM-INF:BANDWIDTH=1280000,AVERAGE-BANDWIDTH=1200000,RESOLUTION=1280x720,FRAME-RATE=29.97,CODECS="avc1.64001f,mp4a.40.2"',
  'v720/index.m3u8?token=xyz&exp=1765000000',
  '#EXT-X-STREAM-INF:BANDWIDTH=640000,RESOLUTION=640x360',
  'v360/index.m3u8',
  '#EXT-X-I-FRAME-STREAM-INF:BANDWIDTH=100000,RESOLUTION=1280x720,URI="iframe.m3u8"',
  ''
].join('\n');

const edgeCases = [
  // CRLF everywhere, including a blank line and uri without newline at end
  '#EXTM3U\r\n#EXT-X-TARGETDURATION:4\r\n\r\n#EXTINF:4.0,t,r\r\na.ts?x=1,2\r\n#EXT-X-KEY:METHOD=AES-128,URI="k.bin",IV=0x0123456789ABCDEF0123456789ABCDEF\r\nb.ts\r\n',
  // quoted value containing commas, split bait
  '#EXTM3U\n#EXT-X-DATERANGE:ID="x",X-CSV="a,b,c",START-DATE="2026-12-09T08:00:00Z"\n#EXTINF:1,\nx.ts\n',
  // bare tag last, no trailing newline
  '#EXTM3U\n#EXT-X-TARGETDURATION:2\n#EXT-X-DISCONTINUITY',
  // comment and unknown tag, no trailing newline
  '#EXTM3U\n# a comment\n#EXT-X-WEIRD:foo=bar,baz="q"',
  master
].join('');

// exhaustive single-cut plans run against the smaller manifests
const cutManifests = [];

for (let seed = 1; seed <= 3; seed++) {
  cutManifests.push([`live-lf-seed${seed}`, livePlaylist(15, seed, '\n')]);
  cutManifests.push([`live-crlf-seed${seed}`, livePlaylist(15, seed, '\r\n')]);
}
cutManifests.push(['master+edge', edgeCases]);

// random/fixed plans run against bigger ones too
const allManifests = cutManifests.slice();

for (let seed = 4; seed <= 5; seed++) {
  allManifests.push([`live-lf-seed${seed}`, livePlaylist(40, seed, '\n')]);
  allManifests.push([`live-crlf-seed${seed}`, livePlaylist(40, seed, '\r\n')]);
}

function randomPlan(text, seed, min, max) {
  const r = rng(seed);
  const out = [];

  for (let i = 0; i < text.length;) {
    const k = min + Math.floor(r() * (max - min + 1));

    out.push(text.slice(i, i + k));
    i += k;
  }
  return out;
}

function fixedPlan(text, size) {
  const out = [];

  for (let i = 0; i < text.length; i += size) {
    out.push(text.slice(i, i + size));
  }
  return out;
}

function collectEvents(chunks) {
  const lines = new LineStream();
  const parse = new ParseStream();
  const out = [];
  const perPush = [];

  lines.pipe(parse);
  parse.on('data', (e) => out.push(stringify(e)));
  chunks.forEach((c) => {
    const before = out.length;

    lines.push(c);
    perPush.push(out.length - before);
  });
  return {out, perPush};
}

function collectLines(chunks) {
  const lines = new LineStream();
  const out = [];

  lines.on('data', (l) => out.push(l));
  chunks.forEach((c) => lines.push(c));
  return out;
}

// cumulative ParseStream event count after each newline, in one linear pass
function eventCountsByNewline(text) {
  const parse = new ParseStream();
  const counts = [0];
  let total = 0;
  let lineStart = 0;

  parse.on('data', () => total++);
  for (let i = 0; i < text.length; i++) {
    if (text[i] === '\n') {
      parse.push(text.slice(lineStart, i + 1));
      lineStart = i + 1;
      counts.push(total);
    }
  }
  return counts;
}

function parseManifest(chunks, callEnd) {
  const parser = new Parser();

  chunks.forEach((c) => parser.push(c));
  if (callEnd) {
    parser.end();
  }
  return stringify(parser.manifest);
}

let failures = 0;
let plansRun = 0;

function check(name, text, chunks, opts = {}) {
  plansRun++;
  const baseline = check.baseline || (check.baseline = new Map());
  let want = baseline.get(text);

  if (!want) {
    want = {
      events: collectEvents([text]).out,
      lines: collectLines([text]),
      manifestEnd: parseManifest([text], true),
      manifestNoEnd: parseManifest([text], false),
      counts: eventCountsByNewline(text)
    };
    baseline.set(text, want);
  }

  const got = collectEvents(chunks);

  if (got.out.length !== want.events.length || got.out.some((e, i) => e !== want.events[i])) {
    const diff = got.out.findIndex((e, i) => e !== want.events[i]);

    failures++;
    console.log(`FAIL events ${name}: first diff #${diff} got=${(got.out[diff] || '<none>').slice(0, 100)} want=${(want.events[diff] || '<none>').slice(0, 100)}`);
    return;
  }

  // timing: events delivered in push p must be exactly those whose newline is
  // in chunk p
  let consumed = 0;
  let newlineCount = 0;
  let delivered = 0;

  for (let p = 0; p < chunks.length; p++) {
    const chunk = chunks[p];

    for (let i = 0; i < chunk.length; i++) {
      if (chunk[i] === '\n') {
        newlineCount++;
      }
    }
    consumed += chunk.length;
    delivered += got.perPush[p];
    if (delivered !== want.counts[newlineCount]) {
      failures++;
      console.log(`FAIL timing ${name} push#${p}: delivered ${delivered} events, expected ${want.counts[newlineCount]}`);
      return;
    }
  }

  const gotLines = collectLines(chunks);

  if (gotLines.length !== want.lines.length || gotLines.some((l, i) => l !== want.lines[i])) {
    failures++;
    console.log(`FAIL lines ${name}`);
    return;
  }

  if (parseManifest(chunks, true) !== want.manifestEnd) {
    failures++;
    console.log(`FAIL manifest(end) ${name}`);
    return;
  }
  if (!opts.trailingLine && parseManifest(chunks, false) !== want.manifestNoEnd) {
    failures++;
    console.log(`FAIL manifest(no-end) ${name}`);
  }
}

for (const [name, text] of cutManifests) {
  // every single cut point, including cuts between \r and \n
  for (let i = 0; i <= text.length; i++) {
    check(`${name}/cut@${i}`, text, [text.slice(0, i), text.slice(i)]);
  }
  // byte by byte
  check(`${name}/bytes`, text, text.split(''));
  // targeted cuts around split-bait characters
  const bait = new Set();

  for (let i = 0; i < text.length; i++) {
    if ('",\r\n'.includes(text[i])) {
      bait.add(Math.max(0, i - 1));
      bait.add(i);
      bait.add(Math.min(text.length, i + 1));
    }
  }
  let bi = 0;
  for (const i of bait) {
    check(`${name}/bait${bi++}@${i}`, text, [text.slice(0, i), text.slice(i)]);
  }
}

for (const [name, text] of allManifests) {
  for (const size of [2, 3, 5, 7, 13, 31, 64, 257, 1024]) {
    check(`${name}/fixed${size}`, text, fixedPlan(text, size));
  }
  for (let seed = 1; seed <= 12; seed++) {
    check(`${name}/rand${seed}-1-8`, text, randomPlan(text, seed, 1, 8));
    check(`${name}/rand${seed}-1-64`, text, randomPlan(text, seed, 1, 64));
    check(`${name}/rand${seed}-128-1024`, text, randomPlan(text, seed, 128, 1024));
  }
}

// end() semantics: trailing line without a newline
{
  const text = '#EXTM3U\n#EXT-X-TARGETDURATION:2\n#EXTINF:2,\nlast.ts';
  const chunks = randomPlan(text, 99, 1, 5);
  const lines = new LineStream();
  const parse = new ParseStream();
  const out = [];

  lines.pipe(parse);
  parse.on('data', (e) => out.push(e));
  chunks.forEach((c) => lines.push(c));
  const beforeEnd = out.length;
  const wantBeforeEnd = eventCountsByNewline(text).at(-1);

  if (beforeEnd !== wantBeforeEnd) {
    failures++;
    console.log(`FAIL end(): ${beforeEnd} events before end, expected ${wantBeforeEnd}`);
  }
  lines.end();
  const wantAll = collectEvents([text + '\n']).out;

  if (out.length !== wantAll.length || stringify(out[out.length - 1]) !== wantAll[wantAll.length - 1]) {
    failures++;
    console.log('FAIL end(): trailing line not flushed correctly');
  }
  // a second end() must not re-emit
  lines.end();
  if (out.length !== wantAll.length) {
    failures++;
    console.log('FAIL end(): re-emitted on second end()');
  }
  // end() with an empty buffer is a no-op
  const empty = new LineStream();
  let emitted = 0;

  empty.on('data', () => emitted++);
  empty.end();
  if (emitted !== 0) {
    failures++;
    console.log('FAIL end(): emitted with empty buffer');
  }
}

// end() on Parser: a partial last line reaches the manifest only after end()
{
  const text = '#EXTM3U\n#EXT-X-TARGETDURATION:2\n#EXT-X-PRELOAD-HINT:TYPE=PART,URI="seg.part0.m4s"';
  const p1 = new Parser();
  const p2 = new Parser();

  p1.push(text);
  p1.end();
  text.split('').forEach((c) => p2.push(c));
  if (p2.manifest.preloadSegment) {
    failures++;
    console.log('FAIL Parser: trailing line delivered before end()');
  }
  p2.end();
  if (stringify(p1.manifest) !== stringify(p2.manifest) || !p1.manifest.preloadSegment) {
    failures++;
    console.log('FAIL Parser end() preload segment');
  }
}

// push("") and non-string pushes must be no-ops
{
  const lines = new LineStream();
  let count = 0;

  lines.on('data', () => count++);
  lines.push('');
  lines.push();
  lines.push(null);
  if (count !== 0) {
    failures++;
    console.log('FAIL empty/non-string push produced events');
  }
}

console.log(`plans=${plansRun} ${failures ? `FAILURES=${failures}` : 'ALL OK'}`);
process.exit(failures ? 1 : 0);
