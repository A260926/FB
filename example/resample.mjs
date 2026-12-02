import assert from "node:assert/strict";
import resample, {measureArc} from "../src/projection/resample.js";

// ---------------------------------------------------------------------------
// Original recorder smoke check (unchanged from the initial example).
// The same spherical path is resampled in projection space; the great-circle
// arc between (-1, 0.65) and (1, 0.65) bulges past latitude 0.8.
// ---------------------------------------------------------------------------
const points = [];
const stream = resample((lon, lat) => [lon, lat], 0.0001)({
  lineStart() {}, lineEnd() {}, point(x, y) { points.push([x, y]); }
});
stream.lineStart();
stream.point(-1, 0.65);
stream.point(1, 0.65);
stream.lineEnd();
assert(points.length > 4);
const lat = Math.max(...points.map(p => p[1]));
assert(lat > 0.8);
console.log(`sphere resampled_vertices=${points.length} maximum_latitude=${lat.toFixed(4)}`);

// ---------------------------------------------------------------------------
// Tiny zero-dependency test suite runnable with `node example/resample.mjs`.
// It extends the recorder pattern above: every sink records the full event
// sequence (lifecycle events plus projected points) so start/end pairing,
// ring order and emitted coordinates can all be asserted.
// ---------------------------------------------------------------------------

let passed = 0;
let failed = 0;
const failures = [];

function test(name, fn) {
  try {
    fn();
    passed++;
    console.log(`  PASS  ${name}`);
  } catch (err) {
    failed++;
    failures.push({name, err});
    console.log(`  FAIL  ${name}`);
    const detail = err && err.stack ? err.stack : String(err);
    for (const line of String(detail).split("\n").slice(0, 6)) {
      console.log(`        ${line}`);
    }
  }
}

function createRecorder() {
  const events = [];
  const points = [];
  const sink = {
    lineStart() { events.push({type: "lineStart"}); },
    lineEnd() { events.push({type: "lineEnd"}); },
    polygonStart() { events.push({type: "polygonStart"}); },
    polygonEnd() { events.push({type: "polygonEnd"}); },
    point(x, y) {
      events.push({type: "point", x, y});
      points.push([x, y]);
    }
  };
  return {events, points, sink};
}

function feedLine(rs, coords) {
  rs.lineStart();
  for (const [lon, phi] of coords) rs.point(lon, phi);
  rs.lineEnd();
}

function feedPolygon(rs, rings) {
  rs.polygonStart();
  for (const ring of rings) {
    rs.lineStart();
    for (const [lon, phi] of ring) rs.point(lon, phi);
    rs.lineEnd();
  }
  rs.polygonEnd();
}

function ringsFromEvents(events) {
  const rings = [];
  let current = null;
  for (const e of events) {
    if (e.type === "lineStart") {
      current = [];
      rings.push(current);
    } else if (e.type === "point" && current) {
      current.push([e.x, e.y]);
    }
  }
  return rings;
}

function approxEqual(a, b, eps = 1e-9) {
  return Math.abs(a[0] - b[0]) <= eps && Math.abs(a[1] - b[1]) <= eps;
}

function assertApproxPoints(actual, expected, eps = 1e-9) {
  assert.equal(actual.length, expected.length, `point count ${actual.length} != ${expected.length}`);
  for (let i = 0; i < expected.length; i++) {
    assert.ok(approxEqual(actual[i], expected[i], eps),
      `point ${i}: got [${actual[i]}], expected [${expected[i]}]`);
  }
}

// Wrap a projection so every call (arguments and returned coordinates) is
// recorded; emitted points must be exact projection outputs, never the
// pixel-transformed coordinates.
function trackedProject(project) {
  const calls = [];
  const wrapped = (lon, phi) => {
    const q = project(lon, phi);
    calls.push({lon, phi, x: q[0], y: q[1]});
    return q;
  };
  return {project: wrapped, calls};
}

function assertEmittedAreProjectionOutputs(recorder, calls) {
  const known = new Set(calls.map(c => `${c.x}|${c.y}`));
  for (const [x, y] of recorder.points) {
    assert.ok(known.has(`${x}|${y}`), `emitted coordinate [${x}, ${y}] is not an original projection output`);
  }
}

// The output polyline is the in-order traversal of the subdivision tree:
// every consecutive pair is a candidate chord that was NOT split. Re-check
// the required 1/4, 1/2, 3/4 arc samples for each leaf in pixel space.
function assertLeafSamplesWithinTolerance(recorder, tracked, transform, tolerance) {
  const pts = recorder.points;
  for (let i = 1; i < pts.length; i++) {
    const a = tracked.calls.find(c => c.x === pts[i - 1][0] && c.y === pts[i - 1][1]);
    const b = tracked.calls.find(c => c.x === pts[i][0] && c.y === pts[i][1]);
    assert.ok(a && b, `leaf ${i} endpoints must correspond to projection calls`);
    const m = measureArc(tracked.project, a.lon, a.phi, b.lon, b.phi, transform);
    assert.ok(m.maxDeviation <= tolerance + 1e-7,
      `leaf segment ${i}: max quarter/mid deviation ${m.maxDeviation.toFixed(6)} > tolerance ${tolerance}`);
  }
}

const IDENTITY = [[1, 0], [0, 1]];
const equirect = (lon, phi) => [lon, phi];

// Crafted black-box projection for the midpoint-blind case.
// The sampled spherical arc is the equator segment lon in [-ALPHA, ALPHA];
// along arc fraction u = (lon + ALPHA) / (2 ALPHA) the projection adds a
// polynomial bump that is exactly zero at u = 0, 1/2 and 1 (so the chord
// midpoint lies on the chord) but reaches +/-3 at the 1/4 and 3/4 samples.
const BUMP_ALPHA = 0.2;
const BUMP_KX = 10;
function bumpProject(lon) {
  const u = (lon + BUMP_ALPHA) / (2 * BUMP_ALPHA);
  return [BUMP_KX * lon, 64 * u * (u - 0.5) * (u - 1)];
}
const BUMP_ARC = [[-BUMP_ALPHA, 0], [BUMP_ALPHA, 0]];

// Coordinates produced by the untouched legacy engine for the smoke arc;
// locks the no-opts event sequence against accidental changes.
const GOLDEN_SMOKE = [
  [-1, 0.65],
  [-0.8143257766638639, 0.7679536563847078],
  [-0.585885974285695, 0.8645672659615742],
  [-0.31004478547704484, 0.9296562369593856],
  [0, 0.9529033104008101],
  [0.31004478547704484, 0.9296562369593856],
  [0.585885974285695, 0.8645672659615742],
  [0.8143257766638639, 0.7679536563847078],
  [1, 0.65]
];

const OUTER_RING = [[-1.3, 0.2], [1.3, 0.2], [1.3, 1.1], [-1.3, 1.1]];
// The hole's last -> first edge is the high-latitude arc at phi = 0.65
// (the same bulging arc as the smoke test), so its closing edge needs the
// most subdivision in the polygon.
const HOLE_RING = [[1.0, 0.65], [1.0, 0.4], [-1.0, 0.4], [-1.0, 0.65]];

console.log("\nresample suite");

test("default signature keeps the legacy projection-plane event sequence", () => {
  const rec = createRecorder();
  const rs = resample(equirect, 0.0001)(rec.sink);
  feedLine(rs, [[-1, 0.65], [1, 0.65]]);
  assertApproxPoints(rec.points, GOLDEN_SMOKE);
  const kinds = rec.events.map(e => e.type);
  assert.deepEqual(kinds, ["lineStart", ...GOLDEN_SMOKE.map(() => "point"), "lineEnd"]);
});

test("delta2=0 without opts passes projected points through unchanged", () => {
  const rec = createRecorder();
  const rs = resample((lon, phi) => [lon * 2, phi * 3], 0)(rec.sink);
  feedLine(rs, [[0.1, 0.2], [0.3, 0.4]]);
  assertApproxPoints(rec.points, [[0.2, 0.6], [0.6, 1.2]]);
  const rec2 = createRecorder();
  const rs2 = resample(equirect)(rec2.sink); // undefined delta2 -> no resampling
  feedLine(rs2, [[0.1, 0.2]]);
  assertApproxPoints(rec2.points, [[0.1, 0.2]]);
});

test("three-sample metric sees quarter errors where the midpoint error is zero", () => {
  const m = measureArc(bumpProject, -BUMP_ALPHA, 0, BUMP_ALPHA, 0, IDENTITY);
  assert.ok(m.midDeviation < 1e-12, `expected zero midpoint deviation, got ${m.midDeviation}`);
  assert.ok(approxEqual([m.samples[0].deviation, 0], [3, 0], 1e-9),
    `quarter deviation ${m.samples[0].deviation}`);
  assert.ok(approxEqual([m.samples[2].deviation, 0], [3, 0], 1e-9),
    `three-quarter deviation ${m.samples[2].deviation}`);
  assert.ok(m.maxDeviation > 2.9);
  // The transform is applied to increments before measuring deviation.
  const stretched = measureArc(bumpProject, -BUMP_ALPHA, 0, BUMP_ALPHA, 0, [[1, 0], [0, 8]]);
  assert.ok(Math.abs(stretched.maxDeviation - 24) < 1e-8,
    `expected transformed max deviation 24, got ${stretched.maxDeviation}`);
});

test("midpoint-only legacy criterion misses the bump; pixel metric subdivides and outputs original coords", () => {
  // No opts -> legacy engine: every historical trigger stays silent for this
  // short (< 30 degree) arc whose projected midpoint sits exactly on the chord,
  // so the quarter bumps are never examined.
  const legacy = createRecorder();
  const rsLegacy = resample(bumpProject, 0.01)(legacy.sink);
  feedLine(rsLegacy, BUMP_ARC);
  assert.equal(legacy.points.length, 2);
  assert.ok(approxEqual(legacy.points[0], [-2, 0]));
  assert.ok(approxEqual(legacy.points[1], [2, 0]));

  // Opt-in pixel metric with a tolerance well below the quarter deviation.
  const tracked = trackedProject(bumpProject);
  const rec = createRecorder();
  const reports = [];
  const rs = resample(tracked.project, 0, {
    transform: IDENTITY,
    tolerance: 0.5,
    onReport: r => reports.push(r)
  })(rec.sink);
  feedLine(rs, BUMP_ARC);

  assert.ok(rec.points.length > 2, `expected subdivision, got ${rec.points.length} vertices`);
  assert.ok(rec.points.some(p => approxEqual(p, [-1, 3], 1e-9)),
    "missing arc 1/4 vertex at the +3 bump");
  assert.ok(rec.points.some(p => approxEqual(p, [1, -3], 1e-9)),
    "missing arc 3/4 vertex at the -3 bump");
  assert.deepEqual(reports, []);
  assertEmittedAreProjectionOutputs(rec, tracked.calls);
  assertLeafSamplesWithinTolerance(rec, tracked, IDENTITY, 0.5);

  // Arc order is preserved: this projection is monotone in longitude here.
  for (let i = 1; i < rec.points.length; i++) {
    assert.ok(rec.points[i][0] > rec.points[i - 1][0],
      `vertex order broken at ${i}: ${rec.points[i - 1]} -> ${rec.points[i]}`);
  }
});

test("same input axis under different transform directions responds to the amplified direction", () => {
  const cases = [
    {name: "identity", transform: IDENTITY, subdividesAtTol5: false},
    {name: "scale x8 (across the bump)", transform: [[8, 0], [0, 1]], subdividesAtTol5: false},
    {name: "scale y8 (along the bump)", transform: [[1, 0], [0, 8]], subdividesAtTol5: true},
    {name: "rotate 90deg", transform: [[0, -1], [1, 0]], subdividesAtTol5: false},
    {name: "shear", transform: [[1, 0.5], [0, 1]], subdividesAtTol5: false},
    {name: "flat row-major [1,0,0,8]", transform: [1, 0, 0, 8], subdividesAtTol5: true},
    {name: "function (dx,dy)=>[dx,8dy]", transform: (dx, dy) => [dx, 8 * dy], subdividesAtTol5: true},
    {name: "object {a,b,c,d}", transform: {a: 1, b: 0, c: 0, d: 8}, subdividesAtTol5: true}
  ];

  const tightCounts = {};
  for (const c of cases) {
    const tracked = trackedProject(bumpProject);
    const rec = createRecorder();
    const rs = resample(tracked.project, 0, {transform: c.transform, tolerance: 5})(rec.sink);
    feedLine(rs, BUMP_ARC);

    if (c.subdividesAtTol5) {
      assert.ok(rec.points.length > 2, `${c.name}: expected subdivision under the amplified axis`);
    } else {
      assert.equal(rec.points.length, 2, `${c.name}: expected the single chord to pass at tolerance 5`);
    }

    // The matrix only scores decisions: every emitted point is still a raw
    // projection coordinate and the bump amplitude is not multiplied by T.
    assertEmittedAreProjectionOutputs(rec, tracked.calls);
    assertLeafSamplesWithinTolerance(rec, tracked, c.transform, 5);
    const ys = rec.points.map(p => p[1]);
    assert.ok(Math.max(...ys) <= 3 + 1e-9 && Math.min(...ys) >= -3 - 1e-9,
      `${c.name}: emitted coordinates appear transformed: y range [${Math.min(...ys)}, ${Math.max(...ys)}]`);

    if (c.name === "identity" || c.name === "rotate 90deg") {
      const tight = createRecorder();
      const rsTight = resample(bumpProject, 0, {transform: c.transform, tolerance: 0.5})(tight.sink);
      feedLine(rsTight, BUMP_ARC);
      tightCounts[c.name] = tight.points.length;
    }
  }

  // Orthogonal transforms are isometries: rotation must not change decisions.
  assert.equal(tightCounts["identity"], tightCounts["rotate 90deg"],
    `rotation changed subdivision count: ${tightCounts["identity"]} vs ${tightCounts["rotate 90deg"]}`);
});

test("transformed maximum segment length forces subdivision and bounds output segments", () => {
  // Huge error tolerance makes the length criterion the only trigger.
  const rec = createRecorder();
  const rs = resample(bumpProject, 0, {transform: IDENTITY, tolerance: 1e9, maxLength: 1})(rec.sink);
  feedLine(rs, BUMP_ARC);
  assert.ok(rec.points.length > 2, "maxLength should force subdivision");
  for (let i = 1; i < rec.points.length; i++) {
    const len = Math.hypot(rec.points[i][0] - rec.points[i - 1][0],
                            rec.points[i][1] - rec.points[i - 1][1]);
    assert.ok(len <= 1 + 1e-9, `output segment ${len.toFixed(4)} exceeds maxLength 1`);
  }

  // Threshold above the transformed chord length leaves the chord intact.
  const loose = createRecorder();
  const rsLoose = resample(bumpProject, 0, {transform: IDENTITY, tolerance: 1e9, maxLength: 5})(loose.sink);
  feedLine(rsLoose, BUMP_ARC);
  assert.equal(loose.points.length, 2);

  // The length limit is evaluated in pixel space: x10 stretches the same
  // projection chord from length 4 to 40 and the limit 5 now bites.
  const stretched = createRecorder();
  const rsStretched = resample(bumpProject, 0, {
    transform: [[10, 0], [0, 1]], tolerance: 1e9, maxLength: 5
  })(stretched.sink);
  feedLine(rsStretched, BUMP_ARC);
  assert.ok(stretched.points.length > 2, "pixel maxLength should respond to the x scale");
  for (let i = 1; i < stretched.points.length; i++) {
    const dx = stretched.points[i][0] - stretched.points[i - 1][0];
    const dy = stretched.points[i][1] - stretched.points[i - 1][1];
    const len = Math.hypot(10 * dx, dy);
    assert.ok(len <= 5 + 1e-6, `transformed segment ${len.toFixed(4)} exceeds maxLength 5`);
  }
});

test("default engine keeps polygon start/end pairing and closes rings", () => {
  const rec = createRecorder();
  const rs = resample(equirect, 0.0001)(rec.sink);
  feedPolygon(rs, [[[-1, 0.65], [1, 0.65], [1, 0.4], [-1, 0.4]]]);
  const kinds = rec.events.map(e => e.type).filter(t => t !== "point");
  assert.deepEqual(kinds, ["polygonStart", "lineStart", "lineEnd", "polygonEnd"]);
  assert.ok(rec.points.length > 4);
  assert.ok(approxEqual(rec.points[0], [-1, 0.65]));
});

test("pixel engine streams a polygon with a hole with paired rings in order", () => {
  const rec = createRecorder();
  const rs = resample(equirect, 0, {transform: IDENTITY, tolerance: 0.02})(rec.sink);
  feedPolygon(rs, [OUTER_RING, HOLE_RING]);

  const lifecycle = rec.events.map(e => e.type).filter(t => t !== "point");
  assert.deepEqual(lifecycle, [
    "polygonStart", "lineStart", "lineEnd",
    "lineStart", "lineEnd", "polygonEnd"
  ]);
  const rings = ringsFromEvents(rec.events);
  assert.equal(rings.length, 2);
  assert.ok(approxEqual(rings[0][0], OUTER_RING[0]), "outer ring must be first");
  assert.ok(approxEqual(rings[1][0], HOLE_RING[0]), "hole ring must be second");
  assert.ok(rings[0].length >= OUTER_RING.length, "outer ring should keep its vertices");
  assert.ok(rings[1].length > HOLE_RING.length, "hole closing edge should add subdivision vertices");
  // The hole's last raw vertex and the closing arc vertices are all present.
  assert.ok(rings[1].some(p => approxEqual(p, [-1, 0.65])));
});

test("budget exhausted at the hole closing edge rejects the whole polygon and geometry keeps flowing", () => {
  // Reference run without a budget: count how many vertices exist just before
  // the hole's closing edge starts (through the hole's last raw vertex).
  const ref = createRecorder();
  const refRs = resample(equirect, 0, {transform: IDENTITY, tolerance: 0.02})(ref.sink);
  feedPolygon(refRs, [OUTER_RING, HOLE_RING]);
  const refRings = ringsFromEvents(ref.events);
  const holeRing = refRings[1];
  const lastHoleIndex = holeRing.findIndex(p => approxEqual(p, [-1.0, 0.65]));
  assert.ok(lastHoleIndex > 0, "reference run should contain the hole's last vertex");
  const budget = refRings[0].length + lastHoleIndex + 1;

  const rec = createRecorder();
  const callbacks = [];
  const rs = resample(equirect, 0, {
    transform: IDENTITY,
    tolerance: 0.02,
    maxPoints: budget,
    onReport: report => callbacks.push(report)
  })(rec.sink);

  feedPolygon(rs, [OUTER_RING, HOLE_RING]);

  // Nothing at all from the rejected polygon reaches the downstream recorder:
  // no polygon wrapper, no ring, no half-ring of points.
  assert.equal(rec.points.length, 0, "rejected polygon must not emit points");
  assert.equal(rec.events.filter(e => e.type === "polygonStart").length, 0);
  assert.equal(rec.events.filter(e => e.type === "lineStart").length, 0);

  // The failure is reported (callback + stream reports array) and pinned to
  // the closing edge of the second ring (the hole).
  assert.equal(callbacks.length, 1);
  assert.equal(rs.reports.length, 1);
  const report = callbacks[0];
  assert.equal(report.code, "budget-exceeded");
  assert.equal(report.budget, budget);
  assert.equal(report.points, budget + 1);
  assert.equal(report.ringIndex, 1);
  assert.equal(report.edge, "closing");
  assert.equal(report.kind, "polygon");

  // Other geometry continues through the same stream instance.
  const smallRing = [[0, 0], [0.1, 0], [0.1, 0.1], [0, 0.1]];
  feedPolygon(rs, [smallRing]);
  feedLine(rs, [[0, 0], [0.2, 0.2]]);

  assert.equal(rec.events.filter(e => e.type === "polygonStart").length, 1,
    "the later valid polygon must still flow");
  assert.equal(rec.events.filter(e => e.type === "polygonEnd").length, 1);
  assert.equal(rec.events.filter(e => e.type === "lineStart").length, 2,
    "one ring for the surviving polygon plus one open line");
  assert.equal(rec.points.length, 6, "4 small-ring vertices + 2 line vertices");
  const laterRings = ringsFromEvents(rec.events);
  assert.equal(laterRings.length, 2);
  assertApproxPoints(laterRings[0], smallRing);
  assertApproxPoints(laterRings[1], [[0, 0], [0.2, 0.2]]);

  // The rejected polygon remains the only reported failure.
  assert.equal(rs.reports.length, 1);
});

test("options may occupy the second argument and budget/report aliases work", () => {
  // resample(project, options): the transform-only-direction case still
  // refines exactly as with the third-argument form.
  const tracked = trackedProject(bumpProject);
  const rec = createRecorder();
  const rs = resample(tracked.project, {transform: [[1, 0], [0, 8]], tolerance: 5})(rec.sink);
  feedLine(rs, BUMP_ARC);
  assert.ok(rec.points.length > 2);
  assertEmittedAreProjectionOutputs(rec, tracked.calls);

  // `budget` / `onBudgetExceeded` aliases drive the same atomic rejection.
  const rec2 = createRecorder();
  const reports = [];
  const rs2 = resample(equirect, 0, {
    tolerance: 0.02,
    budget: 1,
    onBudgetExceeded: report => reports.push(report)
  })(rec2.sink);
  feedPolygon(rs2, [HOLE_RING]);
  assert.equal(rec2.points.length, 0);
  assert.equal(reports.length, 1);
  assert.equal(reports[0].code, "budget-exceeded");
  assert.equal(rs2.reports.length, 1);
});

// ---------------------------------------------------------------------------
// Report. Tests execute as they are registered above.
// ---------------------------------------------------------------------------
console.log(`\nresample suite: ${passed}/${passed + failed} tests passed`);
if (failed > 0) {
  console.error(`\n${failed} test(s) failed:`);
  for (const f of failures) console.error(`  - ${f.name}: ${f.err && f.err.message}`);
  process.exit(1);
}
console.log("resample suite: all tests passed");
