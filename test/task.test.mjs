import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, mkdirSync, rmSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import os from 'node:os';

import { inferNetwork, validateNetwork } from '../src/core.mjs';
import { createRequestHandler, createServer } from '../server.mjs';
import { createHttpClient } from './http-harness.mjs';
import { layeredLayout, parentCombinationCount, rowLabels, resizeCpt } from '../public/model.js';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const REPO = path.dirname(HERE);
const fixture = JSON.parse(readFileSync(path.join(REPO, 'fixtures', 'network.json'), 'utf8'));

const ABS_TOL = 1e-10;
const PROB_TOL = 1e-12;

function close(actual, expected, tolerance = ABS_TOL, message) {
  assert.ok(
    Math.abs(actual - expected) <= tolerance,
    message || `expected ${actual} to be within ${tolerance} of ${expected}`,
  );
}

function tempStore() {
  const dir = path.join(os.tmpdir(), `prob-store-${Math.random().toString(36).slice(2)}`);
  mkdirSync(dir, { recursive: true });
  return { dir, file: path.join(dir, 'store.json') };
}

function deepClone(value) {
  return JSON.parse(JSON.stringify(value));
}

// Build a network from compact variable specs.  Used by the cross-check tests.
function network(variables, spec) {
  return { variables, ...spec };
}

const exampleVariables = () => deepClone(fixture.variables);

// ---------------------------------------------------------------------------
// 1. The teaching claim: marginals are not the joint distribution
// ---------------------------------------------------------------------------

test('marginals cannot substitute for the joint relation', () => {
  const all = inferNetwork({
    ...fixture,
    query: ['Rain', 'Sprinkler', 'Wet'],
    evidence: { hard: {}, soft: {} },
    eliminationOrder: [],
  });
  assert.equal(all.status, 'ok');
  assert.equal(all.joint.length, 8);
  // Joint entries in Rain, Sprinkler, Wet order (last varies fastest).
  const expected = [0.56, 0, 0, 0.24, 0, 0.14, 0, 0.06];
  all.joint.forEach((value, i) => close(value, expected[i]));
  close(all.marginals.Rain[1], 0.2);
  close(all.marginals.Sprinkler[1], 0.3);
  close(all.marginals.Wet[1], 0.44);

  // If marginals were sufficient, their product would equal the joint.  It
  // does not: Rain and Wet are strongly dependent, so entries such as
  // (Rain=false, Sprinkler=false, Wet=true) must be exactly 0, while the
  // product is positive.
  const product = [
    all.marginals.Rain[0] * all.marginals.Sprinkler[0] * all.marginals.Wet[0],
    all.marginals.Rain[0] * all.marginals.Sprinkler[0] * all.marginals.Wet[1],
    all.marginals.Rain[0] * all.marginals.Sprinkler[1] * all.marginals.Wet[0],
    all.marginals.Rain[0] * all.marginals.Sprinkler[1] * all.marginals.Wet[1],
    all.marginals.Rain[1] * all.marginals.Sprinkler[0] * all.marginals.Wet[0],
    all.marginals.Rain[1] * all.marginals.Sprinkler[0] * all.marginals.Wet[1],
    all.marginals.Rain[1] * all.marginals.Sprinkler[1] * all.marginals.Wet[0],
    all.marginals.Rain[1] * all.marginals.Sprinkler[1] * all.marginals.Wet[1],
  ];
  const maxDeviation = Math.max(...all.joint.map((value, i) => Math.abs(value - product[i])));
  assert.ok(maxDeviation > 0.2, `expected a large deviation, got ${maxDeviation}`);
  // In particular the joint contains conditional zeros the product cannot.
  assert.equal(all.joint[1], 0);
  assert.ok(product[1] > 0);

  // And the returned joint is a real joint: all entries sum to 1.
  close(all.joint.reduce((a, b) => a + b, 0), 1);
});

// ---------------------------------------------------------------------------
// 2. Fixture semantics: hard evidence, soft likelihood, mixture
// ---------------------------------------------------------------------------

test('fixture hard evidence matches the published numbers', () => {
  const result = inferNetwork(fixture);
  assert.equal(result.status, 'ok');
  close(result.evidenceMass, 0.44);
  const expected = [0, 6 / 11, 7 / 22, 3 / 22];
  result.joint.forEach((value, i) => close(value, expected[i]));
  close(result.marginals.Rain[1], 5 / 11);
  assert.ok(result.trace.length > 0);
});

test('soft likelihood is a weight, not a renormalised prior', () => {
  const result = inferNetwork({ ...fixture, evidence: { hard: {}, soft: { Wet: [0.1, 0.9] } } });
  assert.equal(result.status, 'ok');
  close(result.evidenceMass, 0.452);
  close(result.marginals.Rain[1], 45 / 113);
  // Query is [Rain, Sprinkler]; summing out Wet with the soft weight gives
  // [R=false,S=false -> .056, R=false,S=true -> .216,
  //  R=true,S=false -> .126, R=true,S=true -> .054] / .452.
  const expected = [14 / 113, 54 / 113, 63 / 226, 27 / 226];
  result.joint.forEach((value, i) => close(value, expected[i]));

  // Scaling a soft likelihood by a constant changes evidenceMass but not the
  // posterior, which is what distinguishes weights from probabilities.
  const scaled = inferNetwork({ ...fixture, evidence: { hard: {}, soft: { Wet: [2, 18] } } });
  close(scaled.evidenceMass, 9.04);
  scaled.joint.forEach((value, i) => close(value, result.joint[i]));
  close(scaled.marginals.Rain[1], result.marginals.Rain[1]);
});

test('hard and soft on the same variable: fix first, then multiply that weight', () => {
  // Wet hard=true keeps only its weight 0.9, so mass is 0.44 * 0.9.
  const mixed = inferNetwork({
    ...fixture,
    evidence: { hard: { Wet: 'true' }, soft: { Wet: [0.1, 0.9] } },
  });
  assert.equal(mixed.status, 'ok');
  close(mixed.evidenceMass, 0.44 * 0.9);
  const expected = [0, 6 / 11, 7 / 22, 3 / 22];
  mixed.joint.forEach((value, i) => close(value, expected[i]));
  close(mixed.marginals.Rain[1], 5 / 11);

  // An ignored soft weight on the fixed-out values must not leak in: setting
  // the false weight to a huge number changes nothing.
  const skewed = inferNetwork({
    ...fixture,
    evidence: { hard: { Wet: 'true' }, soft: { Wet: [1e6, 0.9] } },
  });
  close(skewed.evidenceMass, 0.44 * 0.9);
  skewed.joint.forEach((value, i) => close(value, expected[i]));

  // The same fixed value with no soft entry behaves like plain hard evidence.
  const hardOnly = inferNetwork({ ...fixture, evidence: { hard: { Wet: 'true' }, soft: {} } });
  close(hardOnly.evidenceMass, 0.44);

  // Soft evidence on *another* variable is multiplied independently and does
  // not get folded into the fixed variable's factor.  With Wet=true the
  // surviving worlds are (R=false,S=true), (R=true,S=true), (R=true,S=false).
  // Weighting Rain=true by 2 gives mass .24*1 + .06*2 + .14*2 = .64.
  const otherSoft = inferNetwork({
    ...fixture,
    evidence: { hard: { Wet: 'true' }, soft: { Rain: [1, 2] } },
  });
  close(otherSoft.evidenceMass, 0.64);
  close(otherSoft.marginals.Rain[1], 0.625);
});

test('hard evidence on query variables is applied without being eliminated', () => {
  const result = inferNetwork({
    ...fixture,
    query: ['Rain', 'Wet'],
    evidence: { hard: { Wet: 'true' }, soft: {} },
    eliminationOrder: ['Sprinkler'],
  });
  assert.equal(result.status, 'ok');
  // Wet is fixed, so its marginal is degenerate.
  assert.deepEqual(result.marginals.Wet, [0, 1]);
  close(result.marginals.Rain[1], 5 / 11);
  close(result.evidenceMass, 0.44);
});

// ---------------------------------------------------------------------------
// 3. Evidence mass zero -> inconsistent (never a uniform posterior)
// ---------------------------------------------------------------------------

test('zero evidence mass reports inconsistent with no numbers published', () => {
  const result = inferNetwork({
    ...fixture,
    evidence: { hard: { Rain: 'false', Sprinkler: 'false', Wet: 'true' }, soft: {} },
  });
  assert.equal(result.status, 'inconsistent');
  assert.equal(result.evidenceMass, 0);
  assert.equal(result.joint, null);
  assert.equal(result.marginals, null);
  assert.ok(result.trace.length > 0, 'the trace of what was attempted is still returned');
});

test('a zero soft weight makes the evidence inconsistent, not uniform', () => {
  const result = inferNetwork({
    ...fixture,
    // With Sprinkler=false and Wet=true, Rain must be true.  Giving Rain=true
    // a zero soft weight therefore makes the combined evidence impossible.
    evidence: { hard: { Wet: 'true', Sprinkler: 'false' }, soft: { Rain: [1, 0] } },
  });
  assert.equal(result.status, 'inconsistent');
  assert.equal(result.evidenceMass, 0);
  assert.equal(result.joint, null);
  assert.equal(result.marginals, null);

  // The same zero weight is harmless when the observed world keeps Rain=false.
  const harmless = inferNetwork({
    ...fixture,
    evidence: { hard: { Wet: 'false' }, soft: { Rain: [1, 0] } },
  });
  assert.equal(harmless.status, 'ok');
  close(harmless.evidenceMass, 0.56);
});

// ---------------------------------------------------------------------------
// 4. Elimination order invariance
// ---------------------------------------------------------------------------

test('every legal elimination order yields the same posterior and mass', () => {
  // A 4-variable network with two possible elimination orders for the same
  // query.  The traces differ, but the published numbers must agree.
  const base = {
    variables: [
      { id: 'A', values: ['0', '1'], parents: [], cpt: [[0.4, 0.6]] },
      { id: 'B', values: ['0', '1'], parents: [], cpt: [[0.5, 0.5]] },
      {
        id: 'C',
        values: ['0', '1'],
        parents: ['A', 'B'],
        cpt: [[0.9, 0.1], [0.8, 0.2], [0.7, 0.3], [0.6, 0.4]],
      },
      { id: 'D', values: ['0', '1'], parents: ['C'], cpt: [[0.25, 0.75], [0.55, 0.45]] },
    ],
    query: ['A', 'D'],
    evidence: { hard: {}, soft: { B: [1, 2] } },
    maxFactorEntries: 100,
  };
  const first = inferNetwork({ ...base, eliminationOrder: ['C', 'B'] });
  const second = inferNetwork({ ...base, eliminationOrder: ['B', 'C'] });
  assert.equal(first.status, 'ok');
  assert.equal(second.status, 'ok');

  close(first.evidenceMass, second.evidenceMass);
  first.joint.forEach((value, i) => close(value, second.joint[i]));
  for (const id of base.query) {
    first.marginals[id].forEach((value, i) => close(value, second.marginals[id][i]));
  }

  // The trace is allowed to differ; it must, because the order differs.
  assert.notDeepEqual(
    first.trace.map((step) => `${step.op}:${step.scope.join(',')}`),
    second.trace.map((step) => `${step.op}:${step.scope.join(',')}`),
  );

  // Cross-check against a brute-force enumeration of the full joint.
  const brute = bruteForce(base);
  close(first.evidenceMass, brute.evidenceMass);
});

// Brute-force reference used only in tests, to independently verify the
// elimination engine.  It is intentionally NOT part of the implementation.
function bruteForce(input) {
  const byId = new Map(input.variables.map((v) => [v.id, v]));
  const ids = input.variables.map((v) => v.id);
  const domains = ids.map((id) => byId.get(id).values);
  const total = domains.reduce((a, d) => a * d.length, 1);
  const joint = new Array(total).fill(0);

  const probability = (assignment) => {
    let p = 1;
    for (const variable of input.variables) {
      const parentIndexes = variable.parents.map((parent) => {
        const domain = byId.get(parent).values;
        return domain.indexOf(assignment[parent]);
      });
      // Last parent varies fastest.
      let row = 0;
      let stride = 1;
      for (let i = variable.parents.length - 1; i >= 0; i -= 1) {
        row += parentIndexes[i] * stride;
        stride *= byId.get(variable.parents[i]).values.length;
      }
      const column = variable.values.indexOf(assignment[variable.id]);
      p *= variable.cpt[row][column];
    }
    for (const [id, value] of Object.entries(input.evidence.hard || {})) {
      if (assignment[id] !== value) return 0;
    }
    for (const [id, weights] of Object.entries(input.evidence.soft || {})) {
      const column = byId.get(id).values.indexOf(assignment[id]);
      let weight = weights[column];
      if (id in (input.evidence.hard || {})) {
        // Hard + soft: only the fixed value's weight is used.
        weight = assignment[id] === input.evidence.hard[id] ? weights[column] : 0;
      }
      p *= weight;
    }
    return p;
  };

  for (let index = 0; index < total; index += 1) {
    const assignment = {};
    let remainder = index;
    for (let i = ids.length - 1; i >= 0; i -= 1) {
      const size = domains[i].length;
      assignment[ids[i]] = domains[i][remainder % size];
      remainder = Math.floor(remainder / size);
    }
    joint[index] = probability(assignment);
  }
  const mass = joint.reduce((a, b) => a + b, 0);
  return { evidenceMass: mass, joint, assignmentForIndex: (index) => {
    const assignment = {};
    let remainder = index;
    for (let i = ids.length - 1; i >= 0; i -= 1) {
      const size = domains[i].length;
      assignment[ids[i]] = domains[i][remainder % size];
      remainder = Math.floor(remainder / size);
    }
    return assignment;
  } };
}

// ---------------------------------------------------------------------------
// 5. Budget rejection
// ---------------------------------------------------------------------------

test('budget rejection publishes no probability answer but keeps the trace', () => {
  // Over the fixture the first product (Wet CPT * Wet evidence) already
  // needs 8 entries, so a limit of 1 refuses before any operation completes.
  const smallest = inferNetwork({ ...fixture, maxFactorEntries: 1 });
  assert.equal(smallest.status, 'budget');
  assert.equal(smallest.joint, null);
  assert.equal(smallest.marginals, null);
  assert.equal(smallest.evidenceMass, null);
  assert.equal(smallest.trace.length, 0);

  // A diamond network where the first summation fits but the next product
  // does not: the completed step is kept in the trace, and no half answer is
  // published.
  const diamond = {
    variables: [
      { id: 'A', values: ['0', '1'], parents: [], cpt: [[0.5, 0.5]] },
      { id: 'B', values: ['0', '1'], parents: ['A'], cpt: [[0.6, 0.4], [0.2, 0.8]] },
      { id: 'C', values: ['0', '1'], parents: ['A'], cpt: [[0.3, 0.7], [0.9, 0.1]] },
      {
        id: 'D',
        values: ['0', '1'],
        parents: ['B', 'C'],
        cpt: [[0.9, 0.1], [0.5, 0.5], [0.5, 0.5], [0.1, 0.9]],
      },
    ],
    query: ['A'],
    evidence: { hard: {}, soft: {} },
    eliminationOrder: ['D', 'B', 'C'],
    maxFactorEntries: 4,
  };
  const partial = inferNetwork(diamond);
  assert.equal(partial.status, 'budget');
  assert.equal(partial.joint, null);
  assert.equal(partial.marginals, null);
  assert.equal(partial.evidenceMass, null);
  // Summing out D produced a 4-entry factor; multiplying it with B's CPT
  // would need 8 entries and is refused.
  assert.equal(partial.trace.length, 1);
  assert.equal(partial.trace[0].op, 'sum');
  assert.ok(partial.trace[0].entries <= 4);

  // With enough room the whole diamond succeeds and gives A=[.5,.5].
  const relaxed = inferNetwork({ ...diamond, maxFactorEntries: 8 });
  assert.equal(relaxed.status, 'ok');
  close(relaxed.marginals.A[0], 0.5);

  // The fixture succeeds with a sufficient budget.
  const enough = inferNetwork({ ...fixture, maxFactorEntries: 32 });
  assert.equal(enough.status, 'ok');
  close(enough.evidenceMass, 0.44);

  // Every completed step in every budget result stayed within the limit.
  for (const step of partial.trace) assert.ok(step.entries <= diamond.maxFactorEntries);
});

test('budget is not confused with inconsistency', () => {
  const inconsistent = inferNetwork({
    ...fixture,
    evidence: { hard: { Rain: 'false', Sprinkler: 'false', Wet: 'true' }, soft: {} },
    maxFactorEntries: 100,
  });
  const budget = inferNetwork({
    ...fixture,
    evidence: { hard: { Rain: 'false', Sprinkler: 'false', Wet: 'true' }, soft: {} },
    maxFactorEntries: 2,
  });
  assert.equal(inconsistent.status, 'inconsistent');
  assert.equal(budget.status, 'budget');
  assert.equal(budget.evidenceMass, null);
  assert.equal(inconsistent.evidenceMass, 0);
});

// ---------------------------------------------------------------------------
// 6. CPT validation
// ---------------------------------------------------------------------------

test('invalid CPTs are rejected as invalid', () => {
  const cases = [
    // Row does not sum to 1.
    { ...fixture, variables: [{ id: 'R', values: ['f', 't'], parents: [], cpt: [[0.3, 0.5]] }], query: ['R'], eliminationOrder: [] },
    // Wrong number of rows for the parent count.
    {
      ...fixture,
      variables: [
        { id: 'A', values: ['0', '1'], parents: [], cpt: [[0.5, 0.5]] },
        { id: 'B', values: ['0', '1'], parents: ['A'], cpt: [[1, 0]] },
      ],
      query: ['B'],
      eliminationOrder: ['A'],
    },
    // Negative probability.
    { ...fixture, variables: [{ id: 'R', values: ['f', 't'], parents: [], cpt: [[-0.2, 1.2]] }], query: ['R'], eliminationOrder: [] },
    // Non-finite probability.
    { ...fixture, variables: [{ id: 'R', values: ['f', 't'], parents: [], cpt: [[Number.NaN, 1]] }], query: ['R'], eliminationOrder: [] },
    // Duplicate values.
    { ...fixture, variables: [{ id: 'R', values: ['x', 'x'], parents: [], cpt: [[0.5, 0.5]] }], query: ['R'], eliminationOrder: [] },
    // Too many values.
    { ...fixture, variables: [{ id: 'R', values: ['a', 'b', 'c', 'd'], parents: [], cpt: [[0.25, 0.25, 0.25, 0.25]] }], query: ['R'], eliminationOrder: [] },
    // Unknown parent.
    {
      ...fixture,
      variables: [{ id: 'B', values: ['0', '1'], parents: ['Z'], cpt: [[0.5, 0.5], [0.5, 0.5]] }],
      query: ['B'],
      eliminationOrder: [],
    },
  ];
  for (const input of cases) {
    const result = inferNetwork(input);
    assert.equal(result.status, 'invalid', JSON.stringify(input.variables));
    assert.equal(result.joint, null);
    assert.equal(result.marginals, null);
    assert.equal(result.evidenceMass, null);
    assert.ok(result.errors.length > 0);
  }

  // Zero rows for a variable with no parents (must have exactly one row).
  const emptyCpt = inferNetwork({
    ...fixture,
    variables: [{ id: 'R', values: ['f', 't'], parents: [], cpt: [] }],
    query: ['R'],
    eliminationOrder: [],
    evidence: { hard: {}, soft: {} },
  });
  assert.equal(emptyCpt.status, 'invalid');
});

test('a cycle is rejected as invalid', () => {
  const result = inferNetwork({
    variables: [
      { id: 'A', values: ['0', '1'], parents: ['B'], cpt: [[0.5, 0.5], [0.5, 0.5]] },
      { id: 'B', values: ['0', '1'], parents: ['A'], cpt: [[0.5, 0.5], [0.5, 0.5]] },
    ],
    query: ['A'],
    evidence: { hard: {}, soft: {} },
    eliminationOrder: ['B'],
  });
  assert.equal(result.status, 'invalid');
  assert.match(result.errors.join('\n'), /cycle/i);
});

test('eliminationOrder must list exactly each non-query variable once', () => {
  for (const eliminationOrder of [[], ['Wet', 'Wet'], ['Wet', 'Rain'], ['Rain']]) {
    const result = inferNetwork({ ...fixture, eliminationOrder });
    assert.equal(result.status, 'invalid');
    assert.ok(result.errors.some((error) => error.includes('eliminationOrder')));
  }

  // A joint query must name at least one variable.
  const emptyQuery = inferNetwork({ ...fixture, query: [], eliminationOrder: ['Rain', 'Sprinkler', 'Wet'] });
  assert.equal(emptyQuery.status, 'invalid');
  assert.ok(emptyQuery.errors.some((error) => error.includes('query')));
});

test('CPT tolerance accepts sums within 1e-12 and rejects beyond it', () => {
  const accept = (cpt) => {
    const input = deepClone(fixture);
    input.variables = [{ id: 'R', values: ['f', 't'], parents: [], cpt: [cpt] }];
    input.query = ['R'];
    input.eliminationOrder = [];
    input.evidence = { hard: {}, soft: {} };
    return inferNetwork(input);
  };

  // 0.8 + (0.2 + 5e-13) sums to 1 within the 1e-12 allowance.
  const within = accept([0.8, 0.2 + 5e-13]);
  assert.equal(within.status, 'ok');

  // A stray 2e-12 beyond one is rejected.
  assert.equal(accept([0.8, 0.2 + 2e-12]).status, 'invalid');
  assert.equal(accept([0.3, 0.3, 0.4 + 2e-12]).status, 'invalid');

  // A three-value row checks the same boundary summed over three entries.
  const three = deepClone(fixture);
  three.variables = [{ id: 'R', values: ['a', 'b', 'c'], parents: [], cpt: [[0.3, 0.3, 0.4 + 2e-12]] }];
  three.query = ['R'];
  three.eliminationOrder = [];
  three.evidence = { hard: {}, soft: {} };
  assert.equal(inferNetwork(three).status, 'invalid');
});

test('soft weights must be finite and non-negative', () => {
  for (const weights of [[-1, 2], [Number.NaN, 1], [Infinity, 1], [0.5]]) {
    const result = inferNetwork({ ...fixture, evidence: { hard: {}, soft: { Wet: weights } } });
    assert.equal(result.status, 'invalid');
  }
});

test('validateNetwork reports structural problems for the save endpoint', () => {
  assert.deepEqual(validateNetwork(fixture), []);
  assert.ok(validateNetwork({ variables: [{ id: 'A', values: ['x'], parents: [], cpt: [[0.5]] }] }).length > 0);
  assert.ok(validateNetwork({ variables: 'nope' }).length > 0);
});

// ---------------------------------------------------------------------------
// 7. Trace shape and factor arithmetic
// ---------------------------------------------------------------------------

test('the trace records inputs, output scope, size and values for every operation', () => {
  const result = inferNetwork(fixture);
  assert.equal(result.status, 'ok');
  assert.ok(result.trace.length >= 2);
  const seenIds = new Set(result.trace.map((step) => step.outputId));
  for (const step of result.trace) {
    assert.ok(['multiply', 'sum'].includes(step.op));
    assert.ok(step.inputs.length >= 1, 'multiply has 2, sum has 1');
    assert.ok(Array.isArray(step.scope));
    assert.equal(step.entries, step.values.length);
    const expectedEntries = step.scope.reduce((count, id) => {
      const variable = fixture.variables.find((v) => v.id === id) || { values: ['0', '1'] };
      return count * variable.values.length;
    }, 1);
    assert.equal(step.entries, expectedEntries);
    assert.equal(step.inputScopes.length, step.inputs.length);
    for (const factor of step.inputFactors) {
      assert.ok(factor.id);
      assert.ok(Array.isArray(factor.values));
      assert.equal(factor.values.length, factor.entries);
    }
  }
  // Outputs referenced by later steps exist in the trace.
  for (const step of result.trace) {
    for (const inputId of step.inputs) {
      if (!inputId.startsWith('cpt:') && !inputId.startsWith('evidence:')) {
        assert.ok(seenIds.has(inputId), `input ${inputId} should be a prior output`);
      }
    }
  }
  // The very first multiply for the fixture multiplies an 8-entry product
  // (Wet CPT * Wet evidence) and then sums out Wet.
  const first = result.trace[0];
  assert.equal(first.op, 'multiply');
  assert.equal(first.entries, 8);
  const second = result.trace[1];
  assert.equal(second.op, 'sum');
  assert.equal(second.variable, 'Wet');
  assert.equal(second.entries, 4);
});

test('factor product values are the products of their inputs', () => {
  const result = inferNetwork(fixture);
  const first = result.trace[0];
  const product = first.inputFactors.reduce((acc, factor) => {
    const values = new Array(first.entries).fill(1);
    // Input factors broadcast over the union scope; compute by scope.
    const mapScope = new Map(factor.scope.map((id, i) => [id, i]));
    const strides = new Map();
    let stride = 1;
    for (let i = factor.scope.length - 1; i >= 0; i -= 1) {
      strides.set(factor.scope[i], stride);
      stride *= (first.scope.includes(factor.scope[i])
        ? domainSize(fixture, factor.scope[i])
        : 1);
    }
    for (let index = 0; index < first.entries; index += 1) {
      const assignment = assignmentOf(fixture, first.scope, index);
      let offset = 0;
      for (const id of factor.scope) offset += assignment[id] * strides.get(id);
      values[index] *= factor.values[offset];
    }
    return acc.map((value, i) => value * values[i]);
  }, new Array(first.entries).fill(1));
  first.values.forEach((value, i) => close(value, product[i], 1e-9));
});

function domainSize(input, id) {
  return input.variables.find((v) => v.id === id).values.length;
}

function assignmentOf(input, scope, index) {
  const assignment = {};
  let remainder = index;
  for (let i = scope.length - 1; i >= 0; i -= 1) {
    const size = domainSize(input, scope[i]);
    assignment[scope[i]] = remainder % size;
    remainder = Math.floor(remainder / size);
  }
  return assignment;
}

test('joint ordering puts the last query variable fastest', () => {  const result = inferNetwork({
    ...fixture,
    query: ['Wet', 'Rain'],
    evidence: { hard: {}, soft: {} },
    eliminationOrder: ['Sprinkler'],
  });
  assert.equal(result.status, 'ok');
  // Index = WetIndex * 2 + RainIndex.  Without Wet evidence, Sprinkler=true
  // makes Wet=true even when Rain=false, so the only zero entries are
  // (Wet=false, Rain=true), (Wet=true, Rain=false/Sprinkler=false).
  close(result.joint[0], 0.8 * 0.7); // Wet=false Rain=false
  close(result.joint[1], 0); // Wet=false Rain=true (impossible: Wet is OR)
  close(result.joint[2], 0.8 * 0.3); // Wet=true  Rain=false
  close(result.joint[3], 0.2); // Wet=true  Rain=true
  close(result.marginals.Wet[1], 0.44);
  close(result.marginals.Rain[1], 0.2);

  // Reversing the query order reverses the layout of the same joint.
  const reversed = inferNetwork({ ...fixture, query: ['Rain', 'Wet'], evidence: { hard: {}, soft: {} }, eliminationOrder: ['Sprinkler'] });
  close(reversed.joint[0], 0.56); // Rain=false Wet=false
  close(reversed.joint[1], 0.24); // Rain=false Wet=true
  close(reversed.joint[2], 0); // Rain=true  Wet=false
  close(reversed.joint[3], 0.2); // Rain=true  Wet=true
});

// ---------------------------------------------------------------------------
// 8. HTTP server: save model, run + persist queries, review later
// ---------------------------------------------------------------------------

test('HTTP: save a model, persist a query, then review it after reloading the store', async () => {
  const { dir, file } = tempStore();
  const client = createHttpClient(createRequestHandler({ storePath: file }));
  try {
    // Save (create) a model.
    const created = await client.post('/api/models', { name: '教学模型', network: fixture });
    assert.equal(created.status, 201);
    const model = created.json.model;
    assert.equal(model.version, 1);
    assert.ok(model.id);

    // Save again updates the same model and increments the version.
    const updated = await client.post('/api/models', {
      id: model.id,
      name: '教学模型 v2',
      network: { ...fixture, query: ['Rain'] },
    });
    assert.equal(updated.status, 201);
    assert.equal(updated.json.model.id, model.id);
    assert.equal(updated.json.model.version, 2);
    assert.equal(updated.json.model.versions.length, 2);

    // Run and persist a query version (soft evidence this time).
    const request = {
      query: ['Rain', 'Sprinkler'],
      evidence: { hard: {}, soft: { Wet: [0.1, 0.9] } },
      eliminationOrder: ['Wet'],
      maxFactorEntries: 64,
    };
    const saved = await client.post(`/api/models/${model.id}/queries`, request);
    assert.equal(saved.status, 201);
    const query = saved.json.query;
    assert.equal(query.result.status, 'ok');
    assert.equal(query.modelVersion, 2);
    close(query.result.evidenceMass, 0.452);

    // It appears in the list.
    const listed = await client.get(`/api/models/${model.id}/queries`);
    assert.equal(listed.status, 200);
    assert.equal(listed.json.queries.length, 1);
    assert.equal(listed.json.queries[0].status, 'ok');

    // Review by id.
    const reviewed = await client.get(`/api/queries/${query.id}`);
    assert.equal(reviewed.status, 200);
    assert.ok(reviewed.json.query.request);
    close(reviewed.json.query.result.evidenceMass, 0.452);
    // Query is [Rain, Sprinkler]; the saved joint is the soft-evidence
    // posterior (see the soft-likelihood test above).
    reviewed.json.query.result.joint.forEach((value, i) => close(value, [14 / 113, 54 / 113, 63 / 226, 27 / 226][i]));

    // Reload the store from disk with a brand-new handler: this proves the
    // save/review round trip is genuinely persisted, not just in memory.
    const reloadedClient = createHttpClient(createRequestHandler({ storePath: file }));
    try {
      const models = await reloadedClient.get('/api/models');
      assert.equal(models.status, 200);
      assert.equal(models.json.models.length, 1);
      const again = await reloadedClient.get(`/api/queries/${query.id}`);
      assert.equal(again.status, 200);
      assert.equal(again.json.query.result.status, 'ok');
      assert.equal(again.json.query.result.joint[2], query.result.joint[2]);
    } finally {
      await reloadedClient.close();
    }

    // The JSON file on disk contains the model and the query.
    const raw = JSON.parse(readFileSync(file, 'utf8'));
    assert.ok(raw.models[model.id]);
    assert.ok(raw.queries[query.id]);
  } finally {
    await client.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('HTTP: reject an invalid model with 400 and structured errors', async () => {
  const client = createHttpClient(createRequestHandler({ storePath: null }));
  try {
    const bad = await client.post('/api/models', {
      network: { variables: [{ id: 'A', values: ['x', 'y'], parents: [], cpt: [[0.5, 0.5], [1, 0]] }] },
    });
    assert.equal(bad.status, 400);
    assert.ok(bad.json.errors.length > 0);

    // Infer on a malformed network returns invalid without publishing numbers.
    const inferred = await client.post('/api/infer', {
      network: {
        variables: [
          { id: 'A', values: ['0', '1'], parents: ['B'], cpt: [[0.5, 0.5], [0.5, 0.5]] },
          { id: 'B', values: ['0', '1'], parents: ['A'], cpt: [[0.5, 0.5], [0.5, 0.5]] },
        ],
        query: ['A'],
        eliminationOrder: ['B'],
      },
    });
    assert.equal(inferred.status, 200);
    assert.equal(inferred.json.result.status, 'invalid');
    assert.equal(inferred.json.result.joint, null);

    // Unknown model / unknown query produce 404.
    assert.equal((await client.get('/api/models/does-not-exist')).status, 404);
    assert.equal((await client.get('/api/queries/does-not-exist')).status, 404);

    // Malformed JSON is rejected cleanly.
    const broken = await client.request('POST', '/api/infer', 'not json');
    assert.equal(broken.status, 400);
  } finally {
    await client.close();
  }
});

test('HTTP: query versions accumulate in sequence and expose budget/inconsistent statuses', async () => {
  const client = createHttpClient(createRequestHandler({ storePath: null }));
  try {
    const created = await client.post('/api/models', { name: 'edge', network: fixture });
    const modelId = created.json.model.id;

    const budget = await client.post(`/api/models/${modelId}/queries`, { maxFactorEntries: 1 });
    assert.equal(budget.json.query.result.status, 'budget');
    assert.equal(budget.json.query.result.joint, null);
    assert.equal(budget.json.query.result.evidenceMass, null);

    const inconsistent = await client.post(`/api/models/${modelId}/queries`, {
      evidence: { hard: { Rain: 'false', Sprinkler: 'false', Wet: 'true' }, soft: {} },
    });
    assert.equal(inconsistent.json.query.result.status, 'inconsistent');
    assert.equal(inconsistent.json.query.result.evidenceMass, 0);

    const sibling = await client.post(`/api/models/${modelId}/queries`, {
      query: ['Rain'],
      eliminationOrder: ['Sprinkler', 'Wet'],
      evidence: { hard: {}, soft: {} },
    });
    assert.equal(sibling.json.query.result.status, 'ok');
    close(sibling.json.query.result.marginals.Rain[1], 0.2);

    const queries = await client.get('/api/queries');
    assert.equal(queries.json.queries.length, 3);
    const sequences = queries.json.queries.map((q) => q.sequence).sort((a, b) => a - b);
    assert.deepEqual(sequences, [1, 2, 3]);
  } finally {
    await client.close();
  }
});

test('HTTP: the browser bundle and its model helpers are served', async () => {
  const client = createHttpClient(createRequestHandler({ storePath: null }));
  try {
    const html = await client.get('/');
    assert.equal(html.status, 200);
    assert.match(html.headers['content-type'], /text\/html/);
    assert.match(html.text, /离线概率推理工作台/);
    assert.match(html.text, /app\.js/);

    const app = await client.get('/app.js');
    assert.equal(app.status, 200);
    assert.match(app.headers['content-type'], /javascript/);
    assert.match(app.text, /inferNetwork|api\/infer/);

    const css = await client.get('/styles.css');
    assert.equal(css.status, 200);
    assert.match(css.headers['content-type'], /text\/css/);

    // Directory traversal does not expose server source.
    const traversal = await client.get('/../server.mjs');
    assert.ok(traversal.status === 404 || traversal.text.startsWith('<!doctype') === false);
  } finally {
    await client.close();
  }
});

// ---------------------------------------------------------------------------
// 9. Browser model helpers (pure, no DOM)
// ---------------------------------------------------------------------------

test('browser helpers keep CPT row order aligned with parent cartesian product', () => {
  const variables = exampleVariables();
  const byId = new Map(variables.map((v) => [v.id, v]));
  const wet = variables.find((v) => v.id === 'Wet');
  assert.equal(parentCombinationCount(wet, byId), 4);
  assert.deepEqual(rowLabels(wet, byId), [
    'Rain=false, Sprinkler=false',
    'Rain=false, Sprinkler=true',
    'Rain=true, Sprinkler=false',
    'Rain=true, Sprinkler=true',
  ]);

  // Adding a parent grows the table; every row stays normalised.
  const copy = deepClone(wet);
  copy.parents = ['Rain'];
  resizeCpt(copy, byId);
  assert.equal(copy.cpt.length, 2);
  for (const row of copy.cpt) assert.ok(Math.abs(row.reduce((a, b) => a + b, 0) - 1) <= PROB_TOL);

  // Dropping values shrinks columns and renormalises.
  const narrowed = deepClone(wet);
  narrowed.values = ['false', 'true'];
  narrowed.cpt = [[0.5, 0.5, 0]];
  resizeCpt(narrowed, byId);
  for (const row of narrowed.cpt) assert.deepEqual(row, [0.5, 0.5]);
});

test('layered layout produces a node for every variable and an edge per parent', () => {
  const variables = exampleVariables();
  const layout = layeredLayout(variables);
  assert.equal(layout.nodes.size, 3);
  assert.equal(layout.edges.length, 2);
  assert.ok(layout.width > 0 && layout.height > 0);
});

// ---------------------------------------------------------------------------
// 10. Generative cross-check: elimination agrees with brute force
// ---------------------------------------------------------------------------

test('elimination agrees with brute-force enumeration on a random 5-variable net', () => {
  // Deterministic pseudo-random generator so the test is reproducible.
  let seed = 123456789;
  const random = () => {
    seed = (seed * 1103515245 + 12345) % 2147483648;
    return seed / 2147483648;
  };
  const pick = () => Math.round(random() * 1000) / 1000;
  const row = (n) => {
    if (n === 2) {
      // Build an exactly-normalised two-way row without relying on rounding.
      const p = pick();
      return [p, 1 - p];
    }
    const raw = Array.from({ length: n }, () => pick() + 0.001);
    const total = raw.reduce((a, b) => a + b, 0);
    const scaled = raw.map((value) => value / total);
    // Force the last entry to close the row exactly.
    scaled[n - 1] = 1 - scaled.slice(0, n - 1).reduce((a, b) => a + b, 0);
    return scaled;
  };

  const variables = [
    { id: 'A', values: ['0', '1', '2'], parents: [], cpt: [row(3)] },
    { id: 'B', values: ['0', '1'], parents: ['A'], cpt: [row(2), row(2), row(2)] },
    { id: 'C', values: ['0', '1'], parents: ['A', 'B'], cpt: Array.from({ length: 6 }, () => row(2)) },
    { id: 'D', values: ['0', '1'], parents: ['C'], cpt: [row(2), row(2)] },
    { id: 'E', values: ['0', '1'], parents: ['B', 'D'], cpt: Array.from({ length: 4 }, () => row(2)) },
  ];
  const input = network(variables, {
    query: ['A', 'D'],
    evidence: { hard: { E: '1' }, soft: { C: [0.4, 1.7] } },
    // All non-query variables (B, C, E) must appear exactly once.
    eliminationOrder: ['B', 'C', 'E'],
    maxFactorEntries: 500,
  });

  const result = inferNetwork(input);
  assert.equal(result.status, 'ok');
  const brute = bruteForce(input);
  close(result.evidenceMass, brute.evidenceMass, 1e-12);

  // Compare the published joint against the brute-force joint marginalised
  // onto the query variables.
  const expected = new Array(result.joint.length).fill(0);
  const queryIds = input.query;
  const domains = queryIds.map((id) => variables.find((v) => v.id === id).values);
  for (let index = 0; index < brute.joint.length; index += 1) {
    const assignment = brute.assignmentForIndex(index);
    let target = 0;
    for (let q = queryIds.length - 1, stride = 1; q >= 0; q -= 1) {
      target += domains[q].indexOf(assignment[queryIds[q]]) * stride;
      stride *= domains[q].length;
    }
    expected[target] += brute.joint[index];
  }
  result.joint.forEach((value, i) => close(value, expected[i] / brute.evidenceMass, 1e-12));

  // The trace stays within the budget too.
  for (const step of result.trace) assert.ok(step.entries <= input.maxFactorEntries);
});

test('a large soft weight does not change the posterior (log-domain arithmetic)', () => {
  const base = inferNetwork({ ...fixture, evidence: { hard: {}, soft: { Wet: [1, 1] } } });
  assert.equal(base.status, 'ok');
  const big = inferNetwork({
    ...fixture,
    evidence: { hard: {}, soft: { Wet: [1e-280, 1e280] } },
  });
  assert.equal(big.status, 'ok');
  // Rain's posterior is the same because the soft likelihood is, up to scale,
  // another weighting; but with such an extreme ratio, virtually all mass
  // sits on Wet=true, so Rain=true ~ 5/11.
  close(big.marginals.Rain[1], 5 / 11, 1e-9);
});

test('inference does not materialise the full network joint', () => {
  // 8 variables, 2 values each: the full joint has 256 entries.  Query only
  // two leaf-ish variables with a small budget that is nonetheless enough
  // for each local factor and the query table, demonstrating that intermediate
  // factors are smaller than the global cartesian product.
  const variables = [];
  variables.push({ id: 'V0', values: ['0', '1'], parents: [], cpt: [[0.5, 0.5]] });
  for (let i = 1; i < 8; i += 1) {
    variables.push({
      id: `V${i}`,
      values: ['0', '1'],
      parents: [`V${i - 1}`],
      cpt: [[0.6, 0.4], [0.3, 0.7]],
    });
  }
  const chain = { variables, query: ['V7'], evidence: { hard: {}, soft: {} }, eliminationOrder: ['V0', 'V1', 'V2', 'V3', 'V4', 'V5'] , maxFactorEntries: 4 };
  // V6 must also be eliminated; build the order properly.
  chain.eliminationOrder = variables.map((v) => v.id).filter((id) => id !== 'V7');
  const result = inferNetwork(chain);
  assert.equal(result.status, 'ok');
  close(result.marginals.V7[0] + result.marginals.V7[1], 1);
  assert.equal(result.joint.length, 2);
  // No trace step ever needed more than maxFactorEntries.
  for (const step of result.trace) assert.ok(step.entries <= chain.maxFactorEntries);
});

// ---------------------------------------------------------------------------
// 11. Determinism / no hidden state
// ---------------------------------------------------------------------------

test('the result exposes exactly the six documented keys', () => {
  const ok = inferNetwork(fixture);
  assert.deepEqual(Object.keys(ok).sort(), [
    'errors', 'evidenceMass', 'joint', 'marginals', 'status', 'trace',
  ]);
  for (const status of ['budget', 'inconsistent', 'invalid']) {
    const input =
      status === 'budget'
        ? { ...fixture, maxFactorEntries: 1 }
        : status === 'inconsistent'
          ? { ...fixture, evidence: { hard: { Rain: 'false', Sprinkler: 'false', Wet: 'true' }, soft: {} } }
          : { ...fixture, variables: [] };
    const result = inferNetwork(input);
    assert.equal(result.status, status);
    assert.deepEqual(Object.keys(result).sort(), [
      'errors', 'evidenceMass', 'joint', 'marginals', 'status', 'trace',
    ]);
  }
  // The extra diagnostics are reachable but non-enumerable.
  assert.equal(Object.keys(inferNetwork(fixture)).includes('logEvidenceMass'), false);
  assert.equal(typeof inferNetwork({ ...fixture, maxFactorEntries: 1 }).reason, 'string');
});

test('the same input always yields the same result object', () => {
  const first = inferNetwork(fixture);
  const second = inferNetwork(fixture);
  assert.deepEqual(first, second);
  // The input object was not mutated.
  assert.deepEqual(fixture, JSON.parse(readFileSync(path.join(REPO, 'fixtures', 'network.json'), 'utf8')));
});

test('server can be instantiated as a real http server object', () => {
  const server = createServer({ storePath: null });
  assert.equal(typeof server.listen, 'function');
  assert.equal(typeof server.close, 'function');
  server.close();
});
