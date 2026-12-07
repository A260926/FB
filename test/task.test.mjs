import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { Readable } from 'node:stream';

import {
  decodeLDPC,
  initialSnapshot,
  inputSignature,
  traceMatchesInput,
  syndromeOf,
} from '../src/core.mjs';
import { handleRequest } from '../server.mjs';

const fixture = JSON.parse(readFileSync(new URL('../fixtures/ldpc.json', import.meta.url)));
const base = (over) => ({ ...fixture, ...over });

const near = (a, b) => assert.ok(Math.abs(a - b) < 1e-9, `expected ${a} ≈ ${b}`);

function edge(list, row, column) {
  return list.find((m) => m.row === row && m.column === column);
}

// ---------------------------------------------------------------------------
// Numeric policy
// ---------------------------------------------------------------------------

// The check node must exclude the edge's own q.  Row 0 of the fixture has
// columns (0, 1, 3) with q = (3, 3, -1).  For edge (0,0) the others are (3,-1):
// sign product -1, min |q| = 1, so r = -1.  Using its own q would give -3.
test('check message excludes the edge itself', () => {
  const z = decodeLDPC(base());
  assert.equal(z.status, 'converged');
  assert.equal(z.iterations, 1);
  const r00 = edge(z.trace[0].checkMessages, 0, 0);
  assert.equal(r00.value, -1);
  const r01 = edge(z.trace[0].checkMessages, 0, 1);
  assert.equal(r01.value, -1);
  // Edge (0,3) sees others (3,3): sign +1, min 3 -> +3.
  const r03 = edge(z.trace[0].checkMessages, 0, 3);
  assert.equal(r03.value, 3);
  // Sanity: using the edge's own message would be wrong.
  assert.notEqual(r03.value, -3);
});

// clip order: S = L + sum(all r) = 3 + 3 + 3 = 9 for column 2, and its only
// check r(1->2) = 3, so next q = clip(9 - 3) = 6.  If clip were applied to S
// before subtracting with clip=4, it would be clip(4 - 3) = 1.  With clip=4
// the raw S is 9 > 4, and q = clip(9 - 3) = 4, never 1.
test('clip is applied after summing, before subtracting the own edge', () => {
  const z = decodeLDPC(base({ clip: 4 }));
  const q12 = edge(z.trace[0].variableMessages, 1, 2);
  assert.equal(q12.value, 4);
  assert.notEqual(q12.value, 1);
  // Raw posterior is the unclipped 9 even though display is clipped.
  assert.equal(z.trace[0].rawPosterior[2], 9);
  assert.equal(z.trace[0].posterior[2], 4);
});

// A single negative LLR must survive across rounds: column 3's belief drifts
// in and out.  The chain must not reset messages each round.
test('messages persist across rounds (chain example)', () => {
  const input = base({
    H: [[1, 1, 0, 0], [0, 1, 1, 0], [0, 0, 1, 1]],
    llr: [10, -1, -1, -1],
  });
  const z = decodeLDPC(input);
  assert.equal(z.status, 'converged');
  assert.equal(z.iterations, 3);
  assert.deepEqual(z.bits, [0, 0, 0, 0]);
  // Hard decisions per round: 0011, 0001, 0000.
  assert.deepEqual(z.trace.map((t) => t.bits.join('')), ['0011', '0001', '0000']);
  // Flooding: round N's check nodes consume exactly round N-1's next-q
  // variableMessages, so messages are carried over rather than reset.
  assert.deepEqual(z.trace[1].checkInputs, z.trace[0].variableMessages);
  assert.deepEqual(z.trace[2].checkInputs, z.trace[1].variableMessages);
  // Column 2 is touched by rows 1 and 2; its posterior must change between
  // rounds because messages carried over from the previous round.
  assert.notEqual(z.trace[0].posterior[2], z.trace[1].posterior[2]);
});

// Degree-1 rows send (-1)^b * clip directly, with no alpha and no other-edge
// min.  With clip=4 and alpha=0.5 the message must still be 4 (not 2).
test('degree-1 row sends full clip without alpha', () => {
  const z = decodeLDPC({
    H: [[1, 0]],
    llr: [-2, 0],
    alpha: 0.5,
    clip: 4,
    maxIterations: 3,
    fixedBits: {},
    schedule: 'flooding',
  });
  assert.equal(z.status, 'converged');
  assert.deepEqual(z.bits, [0, 0]);
  assert.equal(edge(z.trace[0].checkMessages, 0, 0).value, 4);
});

// sign(0) = +1, but a zero makes the magnitude 0 (no NaN, no +1 fallback).
test('zero LLR and zero messages stay finite', () => {
  const z = decodeLDPC({
    H: [[1, 0]],
    llr: [-2, 0],
    alpha: 1,
    clip: 10,
    maxIterations: 2,
    fixedBits: {},
    schedule: 'flooding',
  });
  assert.deepEqual(z.bits, [0, 0]);
  // Column 1 has no check edges: posterior stays at the base L = 0.
  assert.equal(z.posterior[1], 0);

  // Two-variable check where one side is exactly zero: r for the nonzero edge
  // must be 0, and for the zero edge it takes the other magnitude.  The
  // initial hard decisions [-3, 0] -> [1, 0] do not satisfy the check, so a
  // round is actually executed and a trace exists.
  const z2 = decodeLDPC({
    H: [[1, 1]],
    llr: [-3, 0],
    alpha: 1,
    clip: 10,
    maxIterations: 1,
    fixedBits: {},
    schedule: 'flooding',
  });
  const r0 = edge(z2.trace[0].checkMessages, 0, 0);
  assert.equal(r0.value, 0);
  // The zero-side edge takes magnitude 3 from the other edge, with
  // (-1)^b = +1 and sign of the other message (-) -> -3.
  const r1 = edge(z2.trace[0].checkMessages, 0, 1);
  assert.equal(r1.value, -3);
  for (const m of z2.trace[0].checkMessages) assert.ok(Number.isFinite(m.value));
});

// Fixed bits that jointly contradict across several rows must be caught by
// GF(2) elimination before numeric decoding.
test('fixed bits can make several rows jointly inconsistent', () => {
  // x0=x1, x1=x2, x2=x3, with x0 fixed 1 and x3 fixed 0 -> 1 = 0.
  const z = decodeLDPC(base({
    H: [[1, 1, 0, 0], [0, 1, 1, 0], [0, 0, 1, 1]],
    llr: [10, -1, -1, -1],
    fixedBits: { 0: 1, 3: 0 },
  }));
  assert.equal(z.status, 'inconsistent');
  assert.equal(z.bits, null);
  assert.equal(z.syndrome, null);
  assert.equal(z.posterior, null);
  assert.equal(z.iterations, 0);
  assert.deepEqual(z.trace, []);
  assert.ok(z.errors.length > 0);

  // A consistent fixing of the same chain still decodes.
  const ok = decodeLDPC(base({
    H: [[1, 1, 0, 0], [0, 1, 1, 0], [0, 0, 1, 1]],
    llr: [10, -1, -1, -1],
    fixedBits: { 0: 0 },
  }));
  assert.equal(ok.status, 'converged');
  assert.deepEqual(ok.bits, [0, 0, 0, 0]);
});

// Two fixed bits in one row can also contradict directly.
test('fixed bits contradict within a single row', () => {
  const z = decodeLDPC({
    H: [[1, 1]],
    llr: [0, 0],
    alpha: 1,
    clip: 10,
    maxIterations: 5,
    fixedBits: { 0: 0, 1: 1 },
    schedule: 'flooding',
  });
  assert.equal(z.status, 'inconsistent');
  assert.equal(z.bits, null);
});

// Fixed bits are output verbatim with a null posterior, never an infinite LLR.
test('fixed bits keep their value and have null posterior', () => {
  const z = decodeLDPC({
    H: [[1, 1, 0], [0, 1, 1]],
    llr: [3, -5, 2],
    alpha: 1,
    clip: 10,
    maxIterations: 5,
    fixedBits: { 0: 1 },
    schedule: 'flooding',
  });
  assert.notEqual(z.status, 'invalid');
  assert.equal(z.bits[0], 1);
  assert.equal(z.posterior[0], null);
  // No message edges for the fixed column.
  assert.equal(z.trace[0].checkMessages.some((m) => m.column === 0), false);
  assert.equal(z.trace[0].variableMessages.some((m) => m.column === 0), false);
  assert.equal(z.trace[0].freeColumns.includes(0), false);
  // Syndrome includes the fixed bit; it is computed on the raw H.
  assert.deepEqual(syndromeOf([[1, 1, 0]], z.bits), z.syndrome.slice(0, 1));
});

// ---------------------------------------------------------------------------
// Scheduling
// ---------------------------------------------------------------------------

test('flooding and layered differ on the synthetic fixture', () => {
  const f = decodeLDPC(base());
  const l = decodeLDPC(base({ schedule: 'layered' }));
  assert.equal(f.status, 'converged');
  assert.equal(l.status, 'converged');
  assert.equal(f.iterations, 1);
  assert.equal(l.iterations, 1);
  // The fixture is built so the two algorithms give different column-2
  // posteriors: 9 for flooding, 7 for layered.
  near(f.posterior[2], 9);
  near(l.posterior[2], 7);
  // And different next-q values (6 vs 3 for edge 1->2).
  assert.equal(edge(f.trace[0].variableMessages, 1, 2).value, 6);
  assert.equal(edge(l.trace[0].variableMessages, 1, 2).value, 3);
  // Layered's row-1 q for column 2 is clipped to 3, whereas flooding's
  // previous-round q is 3 as well, but its new r differs (3 vs 2).
  assert.equal(edge(f.trace[0].checkMessages, 1, 2).value, 3);
  assert.equal(edge(l.trace[0].checkMessages, 1, 2).value, 2);
  // Layered traces expose per-row before/after beliefs.
  assert.ok(Array.isArray(l.trace[0].rows));
  assert.equal(l.trace[0].rows.length, 3);
  assert.equal(f.trace[0].rows, undefined);
});

test('layered later rows observe earlier rows\' updates', () => {
  const l = decodeLDPC(base({ schedule: 'layered' }));
  const rows = l.trace[0].rows;
  // Row 0's after beliefs are exactly row 1's before beliefs (same round,
  // immediate sequential update within the raw B).
  assert.deepEqual(rows[0].after, rows[1].before);
  assert.deepEqual(rows[1].after, rows[2].before);
  // Every round's rows carry the free-column ordering.
  assert.deepEqual(l.trace[0].freeColumns, [0, 1, 2, 3, 4, 5]);
  assert.deepEqual(rows[0].before, [3, 3, 3, -1, 3, 3]);
});

test('layered and flooding both keep the full trace even when converging', () => {
  const f = decodeLDPC(base());
  const l = decodeLDPC(base({ schedule: 'layered' }));
  // Both converge in round 1 but still record that round's messages.
  assert.equal(f.trace.length, 1);
  assert.ok(f.trace[0].checkMessages.length > 0);
  assert.ok(f.trace[0].variableMessages.length > 0);
  assert.equal(l.trace.length, 1);
  assert.ok(l.trace[0].checkMessages.length > 0);
  assert.ok(l.trace[0].variableMessages.length > 0);
});

// ---------------------------------------------------------------------------
// Stopping
// ---------------------------------------------------------------------------

test('round-0 convergence has no trace', () => {
  const z = decodeLDPC({
    H: [[1, 1, 0], [0, 1, 1]],
    llr: [1, 1, 1],
    alpha: 1,
    clip: 10,
    maxIterations: 5,
    fixedBits: {},
    schedule: 'flooding',
  });
  assert.equal(z.status, 'converged');
  assert.equal(z.iterations, 0);
  assert.deepEqual(z.bits, [0, 0, 0]);
  assert.deepEqual(z.syndrome, [0, 0]);
  assert.deepEqual(z.trace, []);
});

test('limit keeps the final candidate, syndrome and full trace', () => {
  const input = {
    H: [[1, 1]],
    llr: [1, -1],
    alpha: 0.5,
    clip: 4,
    maxIterations: 3,
    fixedBits: {},
    schedule: 'flooding',
  };
  const z = decodeLDPC(input);
  assert.equal(z.status, 'limit');
  assert.equal(z.iterations, 3);
  assert.notEqual(z.bits, null);
  assert.deepEqual(z.syndrome, [1]);
  assert.equal(z.trace.length, 3);
  assert.deepEqual(z.trace.map((t) => t.iteration), [1, 2, 3]);
  // Limit does not prove infeasibility: a legal candidate simply wasn't found.
  const post = z.posterior;
  assert.ok(post.every((v) => Number.isFinite(v)));
});

// ---------------------------------------------------------------------------
// Validation
// ---------------------------------------------------------------------------

test('invalid inputs are rejected with errors and no candidate', () => {
  const cases = [
    base({ H: [[1, 1], [1, 1, 1]] }),                 // non-rectangular
    base({ llr: [1, 2, NaN, 3, 4, 5] }),              // NaN
    base({ llr: [1, 2, Infinity, 3, 4, 5] }),         // Infinity
    base({ alpha: 0 }),                                // alpha <= 0
    base({ alpha: 1.5 }),                              // alpha > 1
    base({ clip: -1 }),                                // clip <= 0
    base({ maxIterations: 0 }),                        // below 1
    base({ maxIterations: 51 }),                       // above 50
    base({ maxIterations: 1.5 }),                      // non-integer
    base({ schedule: 'turbo' }),                       // wrong schedule
    base({ fixedBits: { 7: 1 } }),                     // out-of-range column
    base({ fixedBits: { 0: 2 } }),                     // not 0/1
    { ...fixture, alpha: undefined },                  // missing field
    (() => { const H = []; for (let i = 0; i < 9; i += 1) H.push(new Array(6).fill(0)); return base({ H }); })(), // > 8 rows
    (() => { const H = [new Array(13).fill(0)]; return base({ H, llr: new Array(13).fill(0) }); })(),             // > 12 cols
  ];
  for (const input of cases) {
    const z = decodeLDPC(input);
    assert.equal(z.status, 'invalid');
    assert.equal(z.bits, null);
    assert.equal(z.syndrome, null);
    assert.equal(z.posterior, null);
    assert.equal(z.iterations, 0);
    assert.deepEqual(z.trace, []);
    assert.ok(z.errors.length > 0);
  }
});

test('zero columns keep their base LLR', () => {
  // Column 2 appears in no row, so its belief never receives a check message.
  // Initial hard decisions [1,0,1] fail the check; after one round the first
  // column flips and the row is satisfied, while column 2 keeps the base LLR.
  const z = decodeLDPC({
    H: [[1, 1, 0]],
    llr: [-2, 3, -4],
    alpha: 1,
    clip: 10,
    maxIterations: 2,
    fixedBits: {},
    schedule: 'flooding',
  });
  assert.notEqual(z.status, 'invalid');
  assert.equal(z.posterior[2], -4);
  assert.deepEqual(z.bits, [0, 0, 1]);
  assert.equal(z.trace.length, 1);
  assert.equal(z.trace[0].checkMessages.some((m) => m.column === 2), false);
  assert.equal(z.trace[0].variableMessages.some((m) => m.column === 2), false);
});

// ---------------------------------------------------------------------------
// Trace shape / signatures
// ---------------------------------------------------------------------------

test('trace is ordered by row then column and edge-shaped', () => {
  const z = decodeLDPC(base());
  const cm = z.trace[0].checkMessages;
  const ordered = [...cm].sort((a, b) => (a.row - b.row) || (a.column - b.column));
  assert.deepEqual(cm, ordered);
  for (const m of cm) {
    assert.deepEqual(Object.keys(m).sort(), ['column', 'row', 'value']);
    assert.equal(fixture.H[m.row][m.column], 1);
  }
  assert.deepEqual(z.trace[0].posterior.length, 6);
});

test('input signature covers every run-affecting field', () => {
  const a = base();
  const b = base({ schedule: 'layered' });
  assert.notEqual(inputSignature(a), inputSignature(b));
  assert.notEqual(inputSignature(a), inputSignature(base({ alpha: 0.5 })));
  assert.notEqual(inputSignature(a), inputSignature(base({ clip: 7 })));
  assert.notEqual(inputSignature(a), inputSignature(base({ maxIterations: 6 })));
  assert.notEqual(inputSignature(a), inputSignature(base({ fixedBits: { 3: 0 } })));
  const H2 = fixture.H.map((r) => r.slice());
  H2[0][0] = 1 - H2[0][0];
  assert.notEqual(inputSignature(a), inputSignature(base({ H: H2 })));
  const llr2 = fixture.llr.slice();
  llr2[1] += 1;
  assert.notEqual(inputSignature(a), inputSignature(base({ llr: llr2 })));
  assert.ok(traceMatchesInput(a, base()));
  assert.ok(!traceMatchesInput(a, base({ schedule: 'layered' })));
});

test('initialSnapshot agrees with the decoder start state', () => {
  const init = initialSnapshot(base());
  assert.equal(init.status, 'ready');
  assert.deepEqual(init.bits, [0, 0, 0, 1, 0, 0]);
  const z0 = decodeLDPC(base({ fixedBits: {} }));
  // Round-1 trace is built from this start; q edges all begin at base L.
  for (const m of init.variableMessages) assert.equal(m.value, fixture.llr[m.column]);
  assert.ok(z0.trace.length >= 1);
});

// ---------------------------------------------------------------------------
// HTTP save / restore and run invalidation
// ---------------------------------------------------------------------------

// In-memory request/response harness so the API is exercised end to end
// without binding a local socket (which some sandboxes forbid).
function makeReq(method, url, payload) {
  const req = new Readable({ read() {} });
  req.method = method;
  req.url = url;
  if (payload !== undefined) req.push(JSON.stringify(payload));
  req.push(null);
  return req;
}

function makeRes() {
  const out = {
    status: 0,
    headers: {},
    body: '',
    writeHead(status, headers) { out.status = status; out.headers = headers || {}; },
    end(chunk) { if (chunk !== undefined) out.body += String(chunk); },
  };
  return out;
}

async function call(publicDir, dataDir, method, url, payload) {
  const res = makeRes();
  await handleRequest(makeReq(method, url, payload), res, { publicDir, dataDir });
  let json = null;
  try { json = JSON.parse(res.body); } catch { /* static file */ }
  return { status: res.status, json, body: res.body, headers: res.headers };
}

test('HTTP version store round-trips the full input and schedule', async () => {
  const dir = mkdtempSync(path.join(tmpdir(), 'ldpc-http-'));
  try {
    const publicDir = path.resolve(new URL('../public', import.meta.url).pathname);
    const save = await call(publicDir, dir, 'POST', '/api/versions', {
      name: 'flooding experiment',
      input: base({ schedule: 'flooding' }),
    });
    assert.equal(save.status, 201);
    assert.ok(save.json.version.id);
    assert.equal(save.json.version.input.schedule, 'flooding');

    const list = await call(publicDir, dir, 'GET', '/api/versions');
    assert.equal(list.status, 200);
    assert.equal(list.json.versions.length, 1);
    assert.equal(list.json.versions[0].id, save.json.version.id);

    const got = await call(publicDir, dir, 'GET', `/api/versions/${save.json.version.id}`);
    assert.equal(got.status, 200);
    assert.deepEqual(got.json.version.input.H, fixture.H);
    assert.deepEqual(got.json.version.input.llr, fixture.llr);
    assert.deepEqual(got.json.version.input.fixedBits, {});
    assert.equal(got.json.version.input.alpha, fixture.alpha);
    assert.equal(got.json.version.input.clip, fixture.clip);
    assert.equal(got.json.version.input.maxIterations, fixture.maxIterations);
    assert.equal(got.json.version.input.schedule, 'flooding');

    // A second version differing only in scheduling stays distinct.
    const save2 = await call(publicDir, dir, 'POST', '/api/versions', {
      name: 'layered experiment',
      input: base({ schedule: 'layered' }),
    });
    assert.equal(save2.status, 201);
    const get2 = await call(publicDir, dir, 'GET', `/api/versions/${save2.json.version.id}`);
    assert.equal(get2.json.version.input.schedule, 'layered');
    assert.notEqual(save.json.version.id, save2.json.version.id);

    // Restoring a version yields the exact input, so its trace recomputes.
    const loaded = get2.json.version.input;
    assert.equal(decodeLDPC(loaded).status, 'converged');

    const del = await call(publicDir, dir, 'DELETE', `/api/versions/${save.json.version.id}`);
    assert.equal(del.status, 200);
    const after = await call(publicDir, dir, 'GET', '/api/versions');
    assert.equal(after.json.versions.length, 1);
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

test('HTTP rejects invalid input on save', async () => {
  const dir = mkdtempSync(path.join(tmpdir(), 'ldpc-http-bad-'));
  try {
    const publicDir = path.resolve(new URL('../public', import.meta.url).pathname);
    const res = await call(publicDir, dir, 'POST', '/api/versions', {
      name: 'bad',
      input: base({ alpha: 0 }),
    });
    assert.equal(res.status, 400);
    assert.ok(res.json.errors.length > 0);
    const list = await call(publicDir, dir, 'GET', '/api/versions');
    assert.equal(list.json.versions.length, 0);
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

test('editing the matrix invalidates the old trace binding', () => {
  const input = base();
  const frozenInput = JSON.parse(JSON.stringify(input));
  const run = decodeLDPC(frozenInput);
  assert.equal(run.status, 'converged');
  // Simulate a matrix edit after the run: the old trace no longer matches.
  const editedH = input.H.map((r) => r.slice());
  editedH[0][0] = 1 - editedH[0][0];
  const edited = base({ H: editedH });
  assert.ok(!traceMatchesInput(frozenInput, edited));
  // And the decoder for the edited matrix is a fresh, independent run.
  const fresh = decodeLDPC(edited);
  assert.notDeepEqual(fresh.trace, run.trace);
});

test('saved versions bind schedule; loading the other schedule retraces', async () => {
  const dir = mkdtempSync(path.join(tmpdir(), 'ldpc-http-sched-'));
  try {
    const publicDir = path.resolve(new URL('../public', import.meta.url).pathname);
    const a = await call(publicDir, dir, 'POST', '/api/versions', {
      name: 'f', input: base({ schedule: 'flooding' }),
    });
    const b = await call(publicDir, dir, 'POST', '/api/versions', {
      name: 'l', input: base({ schedule: 'layered' }),
    });
    const fa = await call(publicDir, dir, 'GET', `/api/versions/${a.json.version.id}`);
    const lb = await call(publicDir, dir, 'GET', `/api/versions/${b.json.version.id}`);
    const rf = decodeLDPC(fa.json.version.input);
    const rl = decodeLDPC(lb.json.version.input);
    near(rf.posterior[2], 9);
    near(rl.posterior[2], 7);
    assert.ok(!traceMatchesInput(fa.json.version.input, lb.json.version.input));
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});
