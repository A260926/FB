import fs from 'node:fs/promises';
import {analyze} from '../src/attribution.mjs';
import {Profiles} from '../src/profiles.mjs';
import {createServer} from '../src/server.mjs';

const FIXTURE = 'fixtures/recursive.cpuprofile';

async function readFixture() {
  return JSON.parse(await fs.readFile(FIXTURE, 'utf8'));
}

function same(a, b) {
  return JSON.stringify(a) === JSON.stringify(b);
}

function childBy(nodesOrTree, predicate) {
  const nodes = Array.isArray(nodesOrTree) ? nodesOrTree : nodesOrTree.children;
  return nodes.find(predicate);
}

function throwsRangeError(fn) {
  try {
    fn();
    return null;
  } catch (error) {
    return error;
  }
}

function customProfile(nodes, samples, timeDeltas, endTime, startTime = 0) {
  const root = {
    id: 1,
    callFrame: {
      functionName: '(root)',
      scriptId: 'custom',
      url: '',
      lineNumber: -1,
      columnNumber: -1,
    },
    children: [],
  };
  const byId = new Map([[1, root]]);
  for (const spec of nodes) {
    const node = {
      id: spec.id,
      callFrame: {
        functionName: spec.functionName,
        scriptId: 'custom',
        url: spec.url,
        lineNumber: spec.lineNumber,
        columnNumber: spec.columnNumber ?? 0,
      },
      children: [],
    };
    byId.set(node.id, node);
    (byId.get(spec.parent) ?? root).children.push(node.id);
  }
  return {
    startTime,
    endTime,
    nodes: [...byId.values()],
    samples,
    timeDeltas,
  };
}

// ---------------------------------------------------------------------------
// intervals: clipping to the window, zero-length time, unattributed gap,
// invalid windows and invalid focus paths.
// ---------------------------------------------------------------------------
export async function intervals(check) {
  const fixture = await readFixture();

  // A window that starts in the middle of one sample and ends in the middle
  // of the next.  Sample 1 covers [10,30), sample 2 covers [30,60):
  // [28,40) keeps 2 μs of sample 1 and 10 μs of sample 2.
  const mid = analyze(fixture, {from: 28, to: 40});
  check(mid.total === 12, `mid-sample window total was ${mid.total}, expected 12`);
  check(mid.topDown.total === 12 && mid.bottomUp.total === 12,
    'both roots must total the clipped 12 μs');
  const midWalk = childBy(
    childBy(mid.topDown, (n) => n.frame.functionName === 'main'),
    (n) => n.frame.url === 'tree.js',
  );
  check(midWalk.total === 12, `mid window tree.js total was ${midWalk?.total}, expected 12`);
  check(midWalk.self === 2, `mid window tree.js self was ${midWalk?.self}, expected 2 (sample 1 only)`);
  check(midWalk.children[0].self === 10,
    `mid window recursion self was ${midWalk?.children[0]?.self}, expected 10 (sample 2 only)`);
  check(mid.unattributed === 0, `mid window unattributed was ${mid.unattributed}, expected 0`);

  // The last sample of the profile runs until endTime, not until a missing
  // next instant: [100,120) keeps all 20 μs of sample 3.
  const tail = analyze(fixture, {from: 100, to: 120});
  check(tail.total === 20, `tail window total was ${tail.total}, expected 20`);
  const tailMain = childBy(tail.topDown, (n) => n.frame.functionName === 'main');
  check(tailMain.self === 20, `tail main self was ${tailMain.self}, expected 20`);

  // Zero-width window: valid, returns zero with empty trees.
  const empty = analyze(fixture, {from: 25, to: 25});
  check(empty.total === 0, `zero-width total was ${empty.total}, expected 0`);
  check(empty.unattributed === 0, `zero-width unattributed was ${empty.unattributed}, expected 0`);
  check(empty.topDown.total === 0 && empty.bottomUp.total === 0,
    'zero-width window must leave both roots at zero');
  check(empty.topDown.children.length === 0 && empty.bottomUp.children.length === 0,
    'zero-width window must produce no tree nodes');

  // The initial gap before the first sampling instant is unattributed only
  // when the whole range is sampled: [0,15) is 5 μs sampled + 10 μs gap.
  const gap = analyze(fixture, {from: 0, to: 15});
  check(gap.total === 5, `early window total was ${gap.total}, expected 5`);
  check(gap.unattributed === 10, `early window unattributed was ${gap.unattributed}, expected 10`);
  check(gap.topDown.total === 5, `early window root total was ${gap.topDown.total}, expected 5`);

  // A zero-length timeDelta contributes nothing; only the non-empty slice
  // of a repeated sampling instant carries weight.
  const zeroDelta = customProfile(
    [{id: 2, parent: 1, functionName: 'main', url: 'app.js', lineNumber: 0}],
    [2, 2, 2],
    [5, 0, 5],
    10,
  );
  const zd = analyze(zeroDelta, {from: 0, to: 10});
  check(zd.total === 5, `zero-delta total was ${zd.total}, expected 5`);
  check(zd.unattributed === 5, `zero-delta unattributed was ${zd.unattributed}, expected 5`);

  // Invalid windows and focus paths throw RangeError.
  const backwards = throwsRangeError(() => analyze(fixture, {from: 40, to: 30}));
  check(backwards instanceof RangeError, 'from > to must throw RangeError');
  const outside = throwsRangeError(() => analyze(fixture, {from: 0, to: 121}));
  check(outside instanceof RangeError, 'window beyond endTime must throw RangeError');
  const before = throwsRangeError(() => analyze(fixture, {from: -1, to: 10}));
  check(before instanceof RangeError, 'window before startTime must throw RangeError');
  const badFocusRoot = throwsRangeError(() => analyze(fixture, {from: 25, to: 110, focus: [2]}));
  check(badFocusRoot instanceof RangeError, 'focus not starting at the root must throw RangeError');
  const badFocusChild = throwsRangeError(() =>
    analyze(fixture, {from: 25, to: 110, focus: [1, 5]}));
  check(badFocusChild instanceof RangeError, 'focus with a non-child step must throw RangeError');
}

// ---------------------------------------------------------------------------
// recursion: same-name frames, distinct source locations, recursion depth,
// focus retention of outside callers, and profile immutability.
// ---------------------------------------------------------------------------
export async function recursion(check) {
  const fixture = await readFixture();
  const before = JSON.parse(JSON.stringify(fixture));
  const report = analyze(fixture, {from: 25, to: 110});
  const after = JSON.parse(JSON.stringify(fixture));
  check(same(before, after), 'analyze must not modify the input profile object');

  check(report.total === 85, `fixture total was ${report.total}, expected 85`);
  check(report.unattributed === 0, `fixture unattributed was ${report.unattributed}, expected 0`);
  check(report.topDown.total === 85, `top-down root total was ${report.topDown.total}, expected 85`);
  check(report.bottomUp.total === 85, `bottom-up root total was ${report.bottomUp.total}, expected 85`);

  const main = childBy(report.topDown, (n) => n.frame.functionName === 'main');
  check(main.self === 10, `main self was ${main.self}, expected 10`);
  check(main.total === 85, `main total was ${main.total}, expected 85`);
  check(main.children.length === 2,
    `main should have two distinct walk children, saw ${main.children.length}`);

  const treeWalk = childBy(main.children, (n) => n.frame.url === 'tree.js');
  const otherWalk = childBy(main.children, (n) => n.frame.url === 'other.js');
  check(treeWalk.total === 35, `tree.js walk total was ${treeWalk.total}, expected 35`);
  check(treeWalk.self === 5, `tree.js walk self was ${treeWalk.self}, expected 5`);
  check(treeWalk.children.length === 1 && treeWalk.children[0].self === 30,
    'recursive walk child must be its own node with self 30 (not merged)');
  check(otherWalk.total === 40, `other.js walk total was ${otherWalk.total}, expected 40`);
  check(otherWalk.self === 40, `other.js walk self was ${otherWalk.self}, expected 40`);
  check(treeWalk.children[0].frame.lineNumber === treeWalk.frame.lineNumber,
    'the recursive same-source walk keeps its own appearance');

  // Same function name but different source position stays separate.
  const twins = customProfile(
    [
      {id: 2, parent: 1, functionName: 'main', url: 'app.js', lineNumber: 0},
      {id: 3, parent: 2, functionName: 'walk', url: 'tree.js', lineNumber: 4},
      {id: 4, parent: 2, functionName: 'walk', url: 'tree.js', lineNumber: 9},
    ],
    [3, 4],
    [5, 5],
    20,
  );
  const t = analyze(twins, {from: 0, to: 20});
  const tmain = childBy(t.topDown, (n) => n.frame.functionName === 'main');
  check(tmain.children.length === 2,
    `same-name walks at lines 4 and 9 must be two nodes, saw ${tmain.children.length}`);
  check(tmain.children[0].frame.lineNumber === 4 && tmain.children[1].frame.lineNumber === 9,
    'same-name nodes must be ordered by the four-tuple and remain distinct');
  check(tmain.children[0].total === 5 && tmain.children[1].total === 10,
    'each same-name occurrence receives only its own sampled duration');
  check(t.total === 15, `same-name profile total was ${t.total}, expected 15`);
  check(t.unattributed === 5, `same-name profile unattributed was ${t.unattributed}, expected 5`);

  // Focus [1,2,3] keeps 35 μs and still shows main, an caller outside the
  // focus subtree, in the inverted view.
  const focused = analyze(fixture, {from: 25, to: 110, focus: [1, 2, 3]});
  check(focused.total === 35, `focused total was ${focused.total}, expected 35`);
  check(focused.topDown.total === 35 && focused.bottomUp.total === 35,
    'focused roots must both total 35');
  check(focused.unattributed === 0, 'focus must report zero unattributed time');
  const fMain = childBy(focused.topDown, (n) => n.frame.functionName === 'main');
  check(fMain !== undefined,
    'focused top-down must keep the complete caller path above the focus');
  const fTree = childBy(fMain.children, (n) => n.frame.url === 'tree.js');
  check(fTree.self === 5 && fTree.children[0].self === 30,
    'focused top-down keeps walk self 5 and recursive self 30');
  const bTree = childBy(focused.bottomUp, (n) => n.frame.url === 'tree.js');
  check(bTree.total === 35, `focused bottom-up tree.js total was ${bTree.total}, expected 35`);
  const bMain = childBy(bTree.children, (n) => n.frame.functionName === 'main');
  check(bMain !== undefined,
    'inverted view must retain the caller outside the focus subtree');
  const bRecursive = childBy(bTree.children, (n) => n.frame.url === 'tree.js');
  check(bRecursive.total === 30, `focused inverted recursion total was ${bRecursive.total}, expected 30`);

  // Focusing a sibling selects that sibling's 40 μs instead.
  const other = analyze(fixture, {from: 25, to: 110, focus: [1, 2, 5]});
  check(other.total === 40, `sibling focus total was ${other.total}, expected 40`);

  // Sibling ordering is lexicographic by the frame four-tuple JSON.
  const tuple = (n) => JSON.stringify([
    n.frame.functionName, n.frame.url, n.frame.lineNumber, n.frame.columnNumber,
  ]);
  const twinKeys = tmain.children.map(tuple);
  check(twinKeys.slice().sort().join() === twinKeys.join(),
    'siblings must sort lexicographically by JSON.stringify(four-tuple)');
}

// ---------------------------------------------------------------------------
// integration: Profiles.analyze, the HTTP analyze/export routes, the served
// browser renderer, and the example entry point.
// ---------------------------------------------------------------------------
export async function integration(check) {
  const profiles = new Profiles();
  const id = await profiles.loadFixture();
  const viaProfiles = await profiles.analyze(id, {from: 25, to: 110, focus: [1, 2, 3]});
  const fixture = await readFixture();
  const direct = analyze(fixture, {from: 25, to: 110, focus: [1, 2, 3]});
  check(same(viaProfiles, direct), 'Profiles.analyze must match analyze() directly');
  check(viaProfiles.total === 35, `Profiles.analyze total was ${viaProfiles.total}, expected 35`);

  const {server} = await createServer();
  await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
  const base = 'http://127.0.0.1:' + server.address().port;
  try {
    const suffix = '?id=1&from=25&to=110&focus=' + encodeURIComponent('[1,2,3]');
    const analyzeResponse = await fetch(base + '/api/analyze' + suffix);
    const analyzeBody = await analyzeResponse.json();
    check(analyzeResponse.status === 200, `analyze route status was ${analyzeResponse.status}`);
    check(analyzeBody.total === 35, `HTTP analyze total was ${analyzeBody.total}, expected 35`);

    const exportResponse = await fetch(base + '/api/export' + suffix);
    const exportBody = await exportResponse.json();
    check(exportResponse.status === 200, `export route status was ${exportResponse.status}`);
    check(exportResponse.headers.get('content-disposition') === 'attachment; filename="selection.json"',
      'export must be served as a selection.json attachment');
    check(same(analyzeBody, exportBody),
      'HTTP export body must equal the analyze body for the same selection');
    check(same(exportBody, direct),
      'HTTP export must match the in-process attribution for the same selection');

    // Selecting a different profile cannot change the stored bytes.
    const rawAgain = await (await fetch(base + '/api/raw?id=1')).json();
    check(same(rawAgain, fixture), 'HTTP must not mutate the stored fixture profile');

    // Defaults: no from/to, no focus, full [0,120) window.
    const defaults = await (await fetch(base + '/api/analyze?id=1')).json();
    check(defaults.total === 110, `default-window total was ${defaults.total}, expected 110`);
    check(defaults.unattributed === 10, `default-window unattributed was ${defaults.unattributed}, expected 10`);

    // The browser renderer module is served and exports renderAttribution.
    const viewResponse = await fetch(base + '/app-view.mjs');
    check(viewResponse.status === 200, `renderer route status was ${viewResponse.status}`);
    const viewSource = await viewResponse.text();
    check(viewSource.includes('export function renderAttribution'),
      'served renderer must export renderAttribution');

    // Invalid focus is rejected by the HTTP layer as a 400 JSON error.
    const bad = await fetch(base + '/api/analyze?id=1&from=25&to=110&focus=' + encodeURIComponent('[2]'));
    const badBody = await bad.json();
    check(bad.status === 400, `invalid focus HTTP status was ${bad.status}, expected 400`);
    check(typeof badBody.error === 'string', 'invalid focus must return an error message');
  } finally {
    await new Promise((resolve) => server.close(resolve));
  }

  const {runSelectionExample} = await import('../examples/selection.mjs');
  const output = await runSelectionExample();
  check(output.total === 35, `example report total was ${output.total}, expected 35`);
  const saved = JSON.parse(await fs.readFile('.out/selection.json', 'utf8'));
  check(same(saved, output), 'example must return the parsed contents of .out/selection.json');
  check(saved.topDown.total === 35 && saved.bottomUp.total === 35,
    'example report must preserve both view totals');
}
