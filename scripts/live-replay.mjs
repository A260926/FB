#!/usr/bin/env node
// Replays a low-latency live playlist the way our packager pushes it to the
// player-side parser, and compares the result with parsing the final text in
// one go.
//
//   npm run replay:live              # chunked replay, event/manifest comparison
//   npm run replay:live -- --mem 20000   # long-running stream, retained heap
import { spawnSync } from 'node:child_process';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const { LineStream, ParseStream, Parser } = await import(join(here, '..', 'src', 'index.js'));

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

// One update per segment: what the origin appends to the playlist each time.
function liveUpdates(segments, seed) {
  const r = rng(seed);
  const updates = [[
    '#EXTM3U',
    '#EXT-X-VERSION:9',
    '#EXT-X-TARGETDURATION:4',
    '#EXT-X-SERVER-CONTROL:CAN-BLOCK-RELOAD=YES,PART-HOLD-BACK=1.0,CAN-SKIP-UNTIL=24.0',
    '#EXT-X-PART-INF:PART-TARGET=0.33334',
    '#EXT-X-MEDIA-SEQUENCE:1000',
    '#EXT-X-MAP:URI="init.mp4",BYTERANGE="720@0"'
  ].join('\n')];

  for (let i = 0; i < segments; i++) {
    const n = 1000 + i;
    const lines = [];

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
    updates.push(lines.join('\n'));
  }
  updates.push(`#EXT-X-PRELOAD-HINT:TYPE=PART,URI="seg${1000 + segments}.part0.m4s"`);
  return updates;
}

// The origin writes each update without the trailing newline; the newline
// goes out in front of the next update.
function pushPlan(updates) {
  return updates.map((u, i) => (i ? '\n' : '') + u).concat(['\n']);
}

function networkPlan(text, seed, min, max) {
  const r = rng(seed);
  const out = [];

  for (let i = 0; i < text.length;) {
    const k = min + Math.floor(r() * (max - min + 1));

    out.push(text.slice(i, i + k));
    i += k;
  }
  return out;
}

const stringify = (v) => JSON.stringify(v, (k, x) => (ArrayBuffer.isView(x) ? Array.from(x) : x));

function events(chunks) {
  const lines = new LineStream();
  const parse = new ParseStream();
  const out = [];

  lines.pipe(parse);
  parse.on('data', (e) => out.push(stringify(e)));
  chunks.forEach((c) => lines.push(c));
  return out;
}

function manifest(chunks) {
  const parser = new Parser();

  chunks.forEach((c) => parser.push(c));
  parser.end();
  return stringify(parser.manifest);
}

function replay() {
  let bad = 0;

  for (let seed = 1; seed <= 5; seed++) {
    const updates = liveUpdates(60, seed);
    const text = pushPlan(updates).join('');
    const wantEvents = events([text]);
    const wantManifest = manifest([text]);
    const plans = {
      'origin-push': pushPlan(updates),
      'net-1-64': networkPlan(text, seed, 1, 64),
      'net-512-4096': networkPlan(text, seed, 512, 4096)
    };

    for (const [name, chunks] of Object.entries(plans)) {
      const got = events(chunks);
      let firstDiff = got.findIndex((e, i) => e !== wantEvents[i]);

      if (firstDiff === -1 && got.length !== wantEvents.length) {
        firstDiff = Math.min(got.length, wantEvents.length);
      }
      const sameManifest = manifest(chunks) === wantManifest;

      if (firstDiff !== -1 || !sameManifest) {
        bad++;
      }
      console.log(`seed=${seed} ${name.padEnd(13)} events=${got.length}/${wantEvents.length} ` +
        `manifest=${sameManifest ? 'same' : 'DIFFERENT'}` +
        (firstDiff === -1 ? '' : `  first diff #${firstDiff}: got ${(got[firstDiff] || '<none>').slice(0, 110)}`));
    }
  }
  console.log(bad ? `replay: ${bad} of 15 runs differ from the one-shot parse` : 'replay: OK');
}

function mem(segments) {
  if (typeof globalThis.gc !== 'function') {
    const res = spawnSync(process.execPath, ['--expose-gc', '--disable-warning=MODULE_TYPELESS_PACKAGE_JSON', '--import', join(here, 'esm-resolve.mjs'),
      fileURLToPath(import.meta.url), '--mem', String(segments)], {stdio: 'inherit'});

    process.exit(res.status ?? 1);
  }
  const lines = new LineStream();
  const parse = new ParseStream();
  let count = 0;

  lines.pipe(parse);
  parse.on('data', () => count++);
  const updates = liveUpdates(segments, 7);

  globalThis.gc();
  const base = process.memoryUsage().heapUsed;
  let peak = 0;

  updates.forEach((u, i) => {
    lines.push(u + '\n');
    if (i % 2000 === 0) {
      globalThis.gc();
      peak = Math.max(peak, process.memoryUsage().heapUsed - base);
    }
  });
  globalThis.gc();
  peak = Math.max(peak, process.memoryUsage().heapUsed - base);
  console.log(`segments=${segments} events=${count} retainedHeapPeakMiB=${(peak / 1048576).toFixed(2)}`);
}

const at = process.argv.indexOf('--mem');

if (at !== -1) {
  mem(Number(process.argv[at + 1] || 20000));
} else {
  replay();
}
