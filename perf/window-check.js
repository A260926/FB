// Rolling-window sanity check: compares windowed aggregates against the
// same aggregate computed directly on each frame's rows, then times a
// rolling mode over a high-cardinality column.
//
//   node perf/window-check.js
import * as aq from '../src/index.js';

const { op } = aq;

function lcg(seed) {
  let s = seed >>> 0;
  return () => {
    s = (Math.imul(s, 1664525) + 1013904223) >>> 0;
    return s / 4294967296;
  };
}

// daily weather log for a few stations
function weatherTable(days, seed) {
  const rnd = lcg(seed);
  const kinds = ['sun', 'cloud', 'rain', 'fog', 'snow'];
  const station = [], day = [], sky = [];
  for (const st of ['north', 'harbor', 'ridge']) {
    for (let d = 0; d < days; ++d) {
      station.push(st);
      day.push(d);
      sky.push(kinds[Math.floor(rnd() * rnd() * kinds.length)]);
    }
  }
  return aq.table({ station, day, sky });
}

function frameRows(rows, i, frame) {
  const [a, b] = frame;
  const i0 = Math.max(0, i + a);
  const i1 = Math.min(rows.length, i + b + 1);
  return rows.slice(i0, i1);
}

function checkConsistency(table, frame) {
  const exprs = {
    mode: 'd => op.mode(d.sky)',
    kinds: 'd => op.array_agg_distinct(d.sky)',
    n_kinds: 'd => op.distinct(d.sky)'
  };
  const rolled = {};
  for (const k in exprs) rolled[k] = aq.rolling(exprs[k], frame);
  const out = table.groupby('station').orderby('day').derive(rolled);

  const parts = new Map();
  for (const r of out.objects()) {
    if (!parts.has(r.station)) parts.set(r.station, []);
    parts.get(r.station).push(r);
  }

  const bad = { mode: 0, kinds: 0, n_kinds: 0 };
  let total = 0;
  let example = null;
  for (const rows of parts.values()) {
    for (let i = 0; i < rows.length; ++i) {
      const sub = aq.from(frameRows(rows, i, frame).map(r => ({ sky: r.sky })));
      const direct = sub.rollup(exprs).object();
      ++total;
      for (const k in exprs) {
        const same = JSON.stringify(rows[i][k]) === JSON.stringify(direct[k]);
        if (!same) {
          ++bad[k];
          if (!example) {
            example = { station: rows[i].station, day: rows[i].day, field: k,
              rolling: rows[i][k], direct: direct[k] };
          }
        }
      }
    }
  }
  return { total, bad, example };
}

function timeRollingMode(n, width, cardinality, seed) {
  const rnd = lcg(seed);
  const id = Array.from({ length: n }, () => Math.floor(rnd() * cardinality));
  const t = aq.table({ ts: Array.from({ length: n }, (_, i) => i), id });
  const c0 = process.cpuUsage();
  const out = t.orderby('ts').derive({
    top: aq.rolling(d => op.mode(d.id), [-width, 0])
  });
  const c1 = process.cpuUsage(c0);
  return { rows: out.numRows(), cpu_ms: (c1.user + c1.system) / 1000 };
}

const table = weatherTable(120, 7);
for (const frame of [[-6, 0], [-3, 3]]) {
  const r = checkConsistency(table, frame);
  console.log(
    `frame [${frame}]: ${r.total} rows; rolling vs direct mismatches:` +
    ` mode=${r.bad.mode} array_agg_distinct=${r.bad.kinds} distinct=${r.bad.n_kinds}`
  );
  if (r.example) console.log('  first mismatch:', JSON.stringify(r.example));
}

const t = timeRollingMode(30000, 3000, 20000, 11);
console.log(`rolling mode, ${t.rows} rows, window 3001: cpu ${t.cpu_ms.toFixed(1)} ms`);
