'use strict';
//
// Target checks for the normal-displaced surface chain.
//
//   Displacement - analytic displaced evaluation on a non-planar rational
//                  surface, verified against independent differencing (test
//                  side only) with step-size convergence, plus normal
//                  orthogonality, unit length and the zero-height limit.
//   Seams        - one physical surface represented by reparameterized
//                  (nonlinear map, axis swap, reversal) charts; shared-edge
//                  stitching, per-chart UVs/normals and undeclared neighbors.
//   Refinement   - adaptive subdivision driven by the displaced geometry on
//                  a nearly flat base with a high-frequency height field;
//                  convergence under position and normal error control,
//                  repeatability, height-field swaps and budget failure.
//
// The callbacks are synchronous and receive (check, {verb, api}).

// ---------------------------------------------------------------------------
// shared helpers
// ---------------------------------------------------------------------------

const cross = (a, b) => [
	a[1] * b[2] - a[2] * b[1],
	a[2] * b[0] - a[0] * b[2],
	a[0] * b[1] - a[1] * b[0]
];
const sub = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const norm = a => Math.hypot(a[0], a[1], a[2]);
const dist = (a, b) => norm(sub(a, b));
const normalized = a => { const l = norm(a); return [a[0] / l, a[1] / l, a[2] / l]; };
const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];

// check()-based exception assertion (the driver supplies a bare check fn).
function throws(check, fn, pattern, message) {
	let err = null;
	try { fn(); } catch (e) { err = e; }
	check(err !== null, `${message || 'expected an exception'}`);
	if (err && pattern) {
		const ok = typeof pattern === 'function' ? pattern(err) : pattern.test(err.message);
		check(ok, `${message || 'exception matches'} (got: ${err && err.message})`);
	}
}

// Nonlinear material map used across the groups: nonsingular jacobian,
// nonlinear scaling in both directions.
const M = (u, v) => [u + 0.5 * u * u, v * (1 + 0.25 * u)];
const JM = (u, v) => [[1 + u, 0], [0.25 * v, 1 + 0.25 * u]];

// Smooth height field with nonzero gradient everywhere relevant.
function makeField(amp) {
	return (m0, m1) => ({
		value: amp * Math.sin(2.5 * m0) * Math.cos(2 * m1) + 0.02 * m0,
		gradient: [
			amp * 2.5 * Math.cos(2.5 * m0) * Math.cos(2 * m1) + 0.02,
			-amp * 2 * Math.sin(2.5 * m0) * Math.sin(2 * m1)
		]
	});
}

// Quarter cylinder of radius 1 along z: a genuinely rational, non-planar
// surface with a known closed form. Control points are homogeneous
// (pre-multiplied by weights).
function makeCylinder(verb) {
	const c = Math.SQRT1_2;
	return new verb.core.NurbsSurfaceData(2, 1, [0, 0, 0, 1, 1, 1], [0, 0, 1, 1], [
		[[1, 0, 0, 1], [1, 0, 1, 1]],
		[[c, c, 0, c], [c, c, c, c]],
		[[0, 1, 0, 1], [0, 1, 1, 1]]
	]);
}

// Curved rational reference surface on [0,3]x[0,1] (single Bezier span in u).
function makeReference(verb) {
	const rows = [];
	for (let i = 0; i <= 3; i++) {
		const row = [];
		for (let j = 0; j <= 2; j++) {
			const x = i * 1.0, y = j * 0.5;
			const z = 0.3 * Math.sin(i * 1.3 + 0.4 * j) + 0.15 * j;
			const w = (1 + 0.2 * (i % 2)) * (1 + 0.15 * (j % 2));
			row.push([w * x, w * y, w * z, w]);
		}
		rows.push(row);
	}
	return new verb.core.NurbsSurfaceData(3, 2, [0, 0, 0, 0, 3, 3, 3, 3], [0, 0, 0, 1, 1, 1], rows);
}

// Independent (test-side) displaced point: S + s*h*N with the base normal
// computed straight from verb's first derivatives.
function independentDisplacedPoint(verb, surface, orientation, mapFn, field, u, v) {
	const d = verb.eval.Eval.rationalSurfaceDerivatives(surface, u, v, 1);
	const n = normalized(cross(d[1][0], d[0][1]));
	const m = mapFn(u, v);
	const h = field(m[0], m[1]).value;
	return [0, 1, 2].map(k => d[0][0][k] + orientation * h * n[k]);
}

// Max position/normal error of a tessellation against the exact analytic
// evaluation, sampling each triangle at several barycentric points (the
// vertices themselves are exact by construction).
const BARY_SAMPLES = [
	[1 / 3, 1 / 3, 1 / 3],
	[0.5, 0.5, 0], [0, 0.5, 0.5], [0.5, 0, 0.5],
	[0.7, 0.15, 0.15], [0.15, 0.7, 0.15], [0.15, 0.15, 0.7]
];
function tessellationError(result, charts, field, api) {
	let posErr = 0, nrmErr = 0;
	const { mesh, chartOfPoint } = result;
	for (const f of mesh.faces) {
		const chart = charts[chartOfPoint[f[0]]];
		for (const w of BARY_SAMPLES) {
			const uv = [0, 0], p = [0, 0, 0], n = [0, 0, 0];
			for (let k = 0; k < 3; k++) {
				const idx = f[k];
				uv[0] += w[k] * mesh.uvs[idx][0]; uv[1] += w[k] * mesh.uvs[idx][1];
				for (let c = 0; c < 3; c++) {
					p[c] += w[k] * mesh.points[idx][c];
					n[c] += w[k] * mesh.normals[idx][c];
				}
			}
			const exact = api.evaluate(chart, field, uv[0], uv[1]);
			posErr = Math.max(posErr, dist(p, exact.point));
			nrmErr = Math.max(nrmErr, dist(normalized(n), exact.normal));
		}
	}
	return { posErr, nrmErr };
}

// ---------------------------------------------------------------------------
// Displacement
// ---------------------------------------------------------------------------

function Displacement(check, { verb, api }) {
	const E = verb.eval.Eval;
	const surface = makeCylinder(verb);
	const chart = api.createChart({
		surface, orientation: 1,
		map: (u, v) => ({ point: M(u, v), jacobian: JM(u, v) })
	});
	const chartFlipped = api.createChart({
		surface, orientation: -1,
		map: (u, v) => ({ point: M(u, v), jacobian: JM(u, v) })
	});
	const field = makeField(0.1);

	// -- degenerate / non-finite inputs are rejected -------------------------
	throws(check, () => api.createChart({ surface, orientation: 2, map: () => ({}) }), /orientation/);
	throws(check, () => api.createChart({ surface, orientation: 0, map: () => ({}) }), /orientation/);
	throws(check, () => api.createChart({ surface, orientation: 1, map: 42 }), /map/);
	const badWeight = makeCylinder(verb);
	badWeight.controlPoints[1][0][3] = -1;
	throws(check, () => api.createChart({ surface: badWeight, orientation: 1, map: () => ({}) }), /weight/);
	const flat = new verb.core.NurbsSurfaceData(1, 1, [0, 0, 0, 0], [0, 0, 1, 1],
		[[[0, 0, 0, 1], [0, 1, 0, 1]], [[1, 0, 0, 1], [1, 1, 0, 1]]]);
	throws(check, () => api.createChart({ surface: flat, orientation: 1, map: () => ({}) }), /degenerate/);
	const singularMap = api.createChart({
		surface, orientation: 1, map: () => ({ point: [0.5, 0.5], jacobian: [[0, 0], [0, 0]] })
	});
	throws(check, () => api.evaluate(singularMap, field, 0.5, 0.5), /singular/);
	throws(check, () => api.evaluate(chart, () => ({ value: NaN, gradient: [0, 0] }), 0.5, 0.5), /non-finite/);
	throws(check, () => api.evaluate(chart, () => ({ value: 0, gradient: [0, Infinity] }), 0.5, 0.5), /non-finite/);
	throws(check, () => api.evaluate(chart, field, 1.5, 0.5), /outside/);
	throws(check, () => api.evaluate(chart, field, NaN, 0.5), /finite/);

	// -- analytic tangents vs independent central differences, with step
	//    convergence ---------------------------------------------------------
	const samples = [[0.13, 0.22], [0.37, 0.77], [0.61, 0.5], [0.89, 0.31]];
	const steps = [3e-3, 1e-3, 3e-4, 1e-4];
	for (const [u, v] of samples) {
		const r = api.evaluate(chart, field, u, v);
		const errsU = [], errsV = [];
		for (const h of steps) {
			const pu = api.evaluate(chart, field, u + h, v).point;
			const mu = api.evaluate(chart, field, u - h, v).point;
			const pv = api.evaluate(chart, field, u, v + h).point;
			const mv = api.evaluate(chart, field, u, v - h).point;
			errsU.push(Math.max(...pu.map((x, k) => Math.abs((x - mu[k]) / (2 * h) - r.du[k]))));
			errsV.push(Math.max(...pv.map((x, k) => Math.abs((x - mv[k]) / (2 * h) - r.dv[k]))));
		}
		for (let i = 1; i < steps.length; i++) {
			check(errsU[i] < errsU[i - 1], `du difference error must shrink with step at (${u},${v})`);
			check(errsV[i] < errsV[i - 1], `dv difference error must shrink with step at (${u},${v})`);
		}
		check(errsU[0] / errsU[steps.length - 1] > 100, `du difference converges quadratically at (${u},${v})`);
		check(errsV[0] / errsV[steps.length - 1] > 100, `dv difference converges quadratically at (${u},${v})`);
		check(errsU[steps.length - 1] < 1e-6, `du matches independent difference at (${u},${v})`);
		check(errsV[steps.length - 1] < 1e-6, `dv matches independent difference at (${u},${v})`);
	}

	// -- oriented unit normal: unit length, orthogonal to both tangents,
	//    orientation flag applied ---------------------------------------------
	for (const [u, v] of samples) {
		for (const [c, s] of [[chart, 1], [chartFlipped, -1]]) {
			const r = api.evaluate(c, field, u, v);
			check(Math.abs(norm(r.normal) - 1) < 1e-12, `normal is unit at (${u},${v})`);
			check(Math.abs(dot(r.normal, r.du)) < 1e-11, `normal orthogonal to du at (${u},${v})`);
			check(Math.abs(dot(r.normal, r.dv)) < 1e-11, `normal orthogonal to dv at (${u},${v})`);
			const expect = normalized(cross(r.du, r.dv)).map(x => s * x);
			check(dist(r.normal, expect) < 1e-14, `oriented normal follows orientation flag at (${u},${v})`);
		}
	}

	// -- displacement direction on the cylinder is exactly radial --------------
	for (const [u, v] of samples) {
		const r = api.evaluate(chart, field, u, v);
		const base = E.rationalSurfacePoint(surface, u, v);
		const delta = sub(r.point, base);
		// the true radial direction comes from the evaluated base point (the
		// rational circle parameterization is not constant-speed)
		check(Math.abs(Math.hypot(base[0], base[1]) - 1) < 1e-12, `base point lies on the unit cylinder at (${u},${v})`);
		const radial = normalized([base[0], base[1], 0]);
		check(Math.abs(delta[2]) < 1e-12, `cylinder displacement has no axial part at (${u},${v})`);
		check(norm(cross(delta, radial)) < 1e-12, `cylinder displacement is radial at (${u},${v})`);
		const h = field(...M(u, v)).value;
		check(Math.abs(norm(delta) - Math.abs(h)) < 1e-12, `displacement magnitude is |h| at (${u},${v})`);
	}

	// -- zero height returns the base geometry ----------------------------------
	const zero = () => ({ value: 0, gradient: [0, 0] });
	for (const [u, v] of samples) {
		for (const [c, s] of [[chart, 1], [chartFlipped, -1]]) {
			const r = api.evaluate(c, zero, u, v);
			const base = E.rationalSurfacePoint(surface, u, v);
			check(dist(r.point, base) < 1e-13, `zero height restores base point at (${u},${v})`);
			const d = E.rationalSurfaceDerivatives(surface, u, v, 1);
			const bn = normalized(cross(d[1][0], d[0][1]));
			check(dist(r.normal, bn.map(x => s * x)) < 1e-13, `zero height restores oriented base normal at (${u},${v})`);
		}
	}

	// -- constant height: exact offset surface -----------------------------------
	const offset = 0.2;
	const constField = () => ({ value: offset, gradient: [0, 0] });
	for (const [u, v] of samples) {
		for (const [c, s] of [[chart, 1], [chartFlipped, -1]]) {
			const r = api.evaluate(c, constField, u, v);
			const d = E.rationalSurfaceDerivatives(surface, u, v, 1);
			const bn = normalized(cross(d[1][0], d[0][1]));
			const want = d[0][0].map((x, k) => x + s * offset * bn[k]);
			check(dist(r.point, want) < 1e-12, `constant height offsets along oriented normal at (${u},${v})`);
			check(dist(r.normal, bn.map(x => s * x)) < 1e-9, `offset surface keeps base normal at (${u},${v})`);
			// closed-form cylinder check: offset radius and untouched height
			const radius = Math.hypot(r.point[0], r.point[1]);
			check(Math.abs(radius - (1 + s * offset)) < 1e-12, `offset cylinder radius at (${u},${v})`);
			check(Math.abs(r.point[2] - v) < 1e-12, `offset cylinder height at (${u},${v})`);
		}
	}
}

// ---------------------------------------------------------------------------
// Seams
// ---------------------------------------------------------------------------

function Seams(check, { verb, api }) {
	const D = verb.eval.Divide;
	const R = makeReference(verb);
	const field = makeField(0.06);

	// Split the reference into three physical thirds.
	const [P0, rest] = D.surfaceSplit(R, 1.0, false);
	const [P1, P2] = D.surfaceSplit(rest, 2.0, false);

	// Chart A: identity parameterization on [0,1]x[0,1].
	const chartA = api.createChart({
		surface: P0, orientation: 1,
		map: (u, v) => ({ point: M(u, v), jacobian: JM(u, v) })
	});
	// Chart B: axes swapped, v density changed ([1,2] -> [0,2]); orientation flips.
	const sB = api.rescaleSurfaceV(api.swapSurfaceAxes(P1), 0, 2);
	// B(u,v) = R(1+v/2, u): u_phys = 1+v/2, v_phys = u
	const chartB = api.createChart({
		surface: sB, orientation: -1,
		map: (u, v) => {
			const jm = JM(1 + v / 2, u);
			return {
				point: M(1 + v / 2, u),
				jacobian: [[jm[0][1], jm[0][0] / 2], [jm[1][1], jm[1][0] / 2]]
			};
		}
	});
	// Chart C: u reversed, v reversed, u density changed ([2,3] -> [0,4]).
	const sC = api.rescaleSurfaceU(api.flipSurfaceV(api.flipSurfaceU(P2)), 0, 4);
	// C(u,v) = R(3-u/4, 1-v): u_phys = 3-u/4, v_phys = 1-v
	const chartC = api.createChart({
		surface: sC, orientation: 1,
		map: (u, v) => {
			const jm = JM(3 - u / 4, 1 - v);
			return {
				point: M(3 - u / 4, 1 - v),
				jacobian: [[-jm[0][0] / 4, -jm[0][1]], [-jm[1][0] / 4, -jm[1][1]]]
			};
		}
	});
	// Reference chart on the unsplit surface for independent comparison.
	const chartR = api.createChart({
		surface: R, orientation: 1,
		map: (u, v) => ({ point: M(u, v), jacobian: JM(u, v) })
	});

	// -- cross-chart consistency: positions <= 1e-8, normals <= 1e-7 -----------
	let maxPos = 0, maxNrm = 0;
	const pull = (a, b) => {
		maxPos = Math.max(maxPos, dist(a.point, b.point));
		maxNrm = Math.max(maxNrm, dist(a.normal, b.normal));
	};
	for (let i = 0; i <= 12; i++) {
		for (let j = 0; j <= 6; j++) {
			const up = i / 12, vp = j / 6;
			const ref = api.evaluate(chartR, field, up, vp);
			pull(ref, api.evaluate(chartA, field, up, vp));
			const upB = 1 + i / 12, vpB = j / 6;
			const refB = api.evaluate(chartR, field, upB, vpB);
			pull(refB, api.evaluate(chartB, field, vpB, 2 * (upB - 1)));
			const upC = 2 + i / 12, vpC = j / 6;
			const refC = api.evaluate(chartR, field, upC, vpC);
			pull(refC, api.evaluate(chartC, field, 4 * (3 - upC), 1 - vpC));
		}
	}
	check(maxPos <= 1e-8, `reparameterized charts reproduce positions (max ${maxPos})`);
	check(maxNrm <= 1e-7, `reparameterized charts reproduce normals (max ${maxNrm})`);

	// -- independent displaced-point verification on every chart ----------------
	const physOfA = (u, v) => [u, v];
	const physOfB = (u, v) => [1 + v / 2, u];
	const physOfC = (u, v) => [3 - u / 4, 1 - v];
	let maxIndep = 0;
	for (let i = 0; i <= 6; i++) {
		for (let j = 0; j <= 4; j++) {
			const u = 0.05 + 0.9 * i / 6, v = 0.05 + 0.9 * j / 4;
			maxIndep = Math.max(maxIndep, dist(
				api.evaluate(chartA, field, u, v).point,
				independentDisplacedPoint(verb, P0, 1, M, field, u, v)));
			const [ub, vb] = [u, 2 * v];
			const [pbu, pbv] = physOfB(ub, vb);
			maxIndep = Math.max(maxIndep, dist(
				api.evaluate(chartB, field, ub, vb).point,
				independentDisplacedPoint(verb, R, 1, M, field, pbu, pbv)));
			const [uc, vc] = [4 * u, v];
			const [pcu, pcv] = physOfC(uc, vc);
			maxIndep = Math.max(maxIndep, dist(
				api.evaluate(chartC, field, uc, vc).point,
				independentDisplacedPoint(verb, R, 1, M, field, pcu, pcv)));
		}
	}
	check(maxIndep < 1e-10, `displaced points match independent evaluation (max ${maxIndep})`);

	// -- tessellation with declared seams ---------------------------------------
	// Chart D: coincident copy of A, deliberately NOT declared adjacent.
	const chartD = api.createChart({
		surface: P0, orientation: 1,
		map: (u, v) => ({ point: M(u, v), jacobian: JM(u, v) })
	});
	const charts = [chartA, chartB, chartC, chartD];
	const opts = { normTol: 0.02, posTol: 0.004 };
	const seamAB = { chartA: 0, edgeA: 1, chartB: 1, edgeB: 0, reversed: false };
	const seamBC = { chartA: 1, edgeA: 2, chartB: 2, edgeB: 1, reversed: true };
	const result = api.tessellate(charts, field, opts, [seamAB, seamBC]);
	const { mesh, chartOfPoint } = result;

	check(result.seams.length === 2, 'two declared seams reported');
	for (const seam of result.seams) {
		check(seam.pairs.length === seam.stations && seam.stations >= 2, 'seam pairs cover adopted stations');
		let mp = 0, mn = 0, distinct = true;
		for (const [i, j] of seam.pairs) {
			if (i === j) distinct = false;
			mp = Math.max(mp, dist(mesh.points[i], mesh.points[j]));
			mn = Math.max(mn, dist(mesh.normals[i], mesh.normals[j]));
		}
		check(distinct, 'seam sides keep duplicate render vertices (no index sharing)');
		check(mp <= 1e-8, `seam vertex positions agree pointwise (max ${mp})`);
		check(mn <= 1e-7, `seam vertex normals agree (max ${mn})`);
	}

	// Per-chart UVs are preserved: B's v reaches toward 2, C's u toward 4.
	let maxBv = 0, maxCu = 0, maxAu = 0;
	mesh.uvs.forEach((uv, i) => {
		if (chartOfPoint[i] === 1) maxBv = Math.max(maxBv, uv[1]);
		if (chartOfPoint[i] === 2) maxCu = Math.max(maxCu, uv[0]);
		if (chartOfPoint[i] === 0) maxAu = Math.max(maxAu, uv[0]);
	});
	check(maxAu <= 1 + 1e-12, 'chart A keeps its own [0,1] u domain');
	check(maxBv > 1.5, `chart B keeps its own [0,2] v domain (max ${maxBv})`);
	check(maxCu > 3, `chart C keeps its own [0,4] u domain (max ${maxCu})`);

	// Analytic normals stay per chart: every mesh normal equals the analytic
	// normal of *its own* chart at *its own* uv.
	let maxAna = 0;
	mesh.normals.forEach((n, i) => {
		const r = api.evaluate(charts[chartOfPoint[i]], field, mesh.uvs[i][0], mesh.uvs[i][1]);
		maxAna = Math.max(maxAna, dist(n, r.normal));
	});
	check(maxAna < 1e-12, `mesh normals are the per-chart analytic normals (max ${maxAna})`);

	// Faces never mix charts.
	let facesPure = true;
	for (const f of mesh.faces) {
		if (chartOfPoint[f[0]] !== chartOfPoint[f[1]] || chartOfPoint[f[0]] !== chartOfPoint[f[2]]) facesPure = false;
	}
	check(facesPure, 'faces do not straddle charts');

	// Undeclared coincident neighbor D is not merged into A.
	const idxA = [], idxD = [];
	chartOfPoint.forEach((c, i) => { if (c === 0) idxA.push(i); if (c === 3) idxD.push(i); });
	check(idxA.length === idxD.length && idxA.length > 0, 'coincident undeclared chart tessellates identically');
	check(mesh.points.length === chartOfPoint.length, 'provenance covers every point');
	const setA = new Set(idxA);
	check(idxD.every(i => !setA.has(i)), 'undeclared neighbor shares no vertex indices');
	let coincident = 0;
	for (const i of idxD) {
		for (const j of idxA) {
			if (dist(mesh.points[i], mesh.points[j]) < 1e-12) { coincident++; break; }
		}
	}
	check(coincident === idxD.length, 'undeclared neighbor vertices coincide but stay unmerged');
	check(result.seams.every(s => s.chartA !== 3 && s.chartB !== 3), 'no seam reported for undeclared chart');

	// -- incompatible / degenerate seam declarations are rejected ----------------
	throws(check, () => api.tessellate(charts, field, opts, [{ chartA: 0, edgeA: 1, chartB: 1, edgeB: 0, reversed: true }]),
		/incompatible/i, 'wrong correspondence direction is rejected');
	throws(check, () => api.tessellate(charts, field, opts, [{ chartA: 0, edgeA: 0, chartB: 1, edgeB: 0, reversed: false }]),
		/incompatible/i, 'non-adjacent edges are rejected');
	throws(check, () => api.tessellate(charts, field, opts, [{ chartA: 0, edgeA: 4, chartB: 1, edgeB: 0 }]),
		/edge/, 'out-of-range edge index is rejected');
	throws(check, () => api.tessellate(charts, field, opts, [{ chartA: 0, edgeA: 1, chartB: 9, edgeB: 0 }]),
		/chart/, 'out-of-range chart index is rejected');
	throws(check, () => api.tessellate(charts, field, opts, [{ chartA: 0, edgeA: 1, chartB: 0, edgeB: 1 }]),
		/degenerate/, 'self-gluing an edge is rejected');
	throws(check, () => api.tessellate(charts, field, { maxEvaluations: -5 }), /maxEvaluations/);
	throws(check, () => api.tessellate(charts, field, { normTol: NaN }), /normTol/);

	// -- crease: declared seam keeps each chart's own analytic normal ------------
	// Two planar patches meeting at 90 degrees; the height field vanishes along
	// the shared material line m0 = 1 so the displaced seam closes, but the two
	// sides carry clearly different analytic normals.
	const planeE = new verb.core.NurbsSurfaceData(1, 1, [0, 0, 1, 1], [0, 0, 1, 1],
		[[[0, 0, 0, 1], [0, 1, 0, 1]], [[1, 0, 0, 1], [1, 1, 0, 1]]]);
	const planeF = new verb.core.NurbsSurfaceData(1, 1, [0, 0, 1, 1], [0, 0, 1, 1],
		[[[1, 0, 0, 1], [1, 1, 0, 1]], [[1, 0, 1, 1], [1, 1, 1, 1]]]);
	const chartE = api.createChart({ surface: planeE, orientation: 1, map: (u, v) => ({ point: [u, v], jacobian: [[1, 0], [0, 1]] }) });
	const chartF = api.createChart({ surface: planeF, orientation: 1, map: (u, v) => ({ point: [u + 1, v], jacobian: [[1, 0], [0, 1]] }) });
	const creaseField = (m0, m1) => ({
		value: 0.1 * (m0 - 1) * Math.sin(5 * m1),
		gradient: [0.1 * Math.sin(5 * m1), 0.5 * (m0 - 1) * Math.cos(5 * m1)]
	});
	const crease = api.tessellate([chartE, chartF], creaseField, { normTol: 0.02, posTol: 0.005 },
		[{ chartA: 0, edgeA: 1, chartB: 1, edgeB: 3, reversed: false }]);
	check(crease.seams.length === 1 && crease.seams[0].pairs.length >= 2, 'crease seam stitched');
	let creaseGap = 0, minAngle = 2, anaErr = 0;
	for (const [i, j] of crease.seams[0].pairs) {
		creaseGap = Math.max(creaseGap, dist(crease.mesh.points[i], crease.mesh.points[j]));
		const ni = crease.mesh.normals[i], nj = crease.mesh.normals[j];
		minAngle = Math.min(minAngle, Math.acos(Math.min(1, Math.max(-1, dot(ni, nj)))));
		const ri = api.evaluate(chartE, creaseField, crease.mesh.uvs[i][0], crease.mesh.uvs[i][1]);
		const rj = api.evaluate(chartF, creaseField, crease.mesh.uvs[j][0], crease.mesh.uvs[j][1]);
		anaErr = Math.max(anaErr, dist(ni, ri.normal), dist(nj, rj.normal));
	}
	check(creaseGap <= 1e-8, `crease seam positions agree (max ${creaseGap})`);
	check(anaErr < 1e-12, `crease normals are each chart's analytic normal (max ${anaErr})`);
	check(minAngle > 0.5, `crease normals are not averaged away (min angle ${minAngle})`);
}

// ---------------------------------------------------------------------------
// Refinement
// ---------------------------------------------------------------------------

function Refinement(check, { verb, api }) {
	// Nearly flat rational base on [0,1]x[0,1].
	const rows = [];
	for (let i = 0; i <= 2; i++) {
		const row = [];
		for (let j = 0; j <= 2; j++) {
			const z = 0.01 * Math.sin(i * 1.1) * Math.cos(j * 0.9);
			const w = 1 + 0.03 * ((i + j) % 2);
			row.push([w * i / 2, w * j / 2, w * z, w]);
		}
		rows.push(row);
	}
	const base = new verb.core.NurbsSurfaceData(2, 2, [0, 0, 0, 1, 1, 1], [0, 0, 0, 1, 1, 1], rows);
	const chart = api.createChart({
		surface: base, orientation: 1,
		map: (u, v) => ({ point: [u, v], jacobian: [[1, 0], [0, 1]] })
	});

	// High-frequency height field; amplitude mutable between generations.
	const holder = { amp: 0.02 };
	let fieldCalls = 0;
	const field = (m0, m1) => {
		fieldCalls++;
		const a = holder.amp, w = 2 * Math.PI * 5;
		return {
			value: a * Math.sin(w * m0) * Math.sin(w * m1),
			gradient: [a * w * Math.cos(w * m0) * Math.sin(w * m1), a * w * Math.sin(w * m0) * Math.cos(w * m1)]
		};
	};

	// -- subdivision is driven by the displaced geometry -------------------------
	const driveOpts = { normTol: 0.05, posTol: 0.01 };
	const displaced = api.tessellate([chart], field, driveOpts);
	holder.amp = 0;
	const flat = api.tessellate([chart], field, driveOpts);
	holder.amp = 0.02;
	check(displaced.mesh.faces.length > 100, `displaced field refines (${displaced.mesh.faces.length} faces)`);
	check(displaced.mesh.faces.length > 4 * flat.mesh.faces.length,
		`refinement follows displaced geometry (${displaced.mesh.faces.length} vs ${flat.mesh.faces.length} faces)`);
	// The production base-surface tessellator stays coarse on the same patch.
	const verbOpts = new verb.eval.AdaptiveRefinementOptions();
	verbOpts.normTol = 0.05;
	const baseMesh = verb.eval.Tess.rationalSurfaceAdaptive(base, verbOpts);
	check(displaced.mesh.faces.length > 4 * baseMesh.faces.length,
		`base-only adaptive tessellation would stay coarse (${baseMesh.faces.length} faces)`);

	// Zero height through the refinement path restores the base geometry.
	let maxZero = 0;
	flat.mesh.points.forEach((p, i) => {
		const bp = verb.eval.Eval.rationalSurfacePoint(base, flat.mesh.uvs[i][0], flat.mesh.uvs[i][1]);
		maxZero = Math.max(maxZero, dist(p, bp));
	});
	check(maxZero < 1e-12, `zero-height tessellation restores base geometry (max ${maxZero})`);
	check(flat.mesh.normals.every(n => Math.abs(norm(n) - 1) < 1e-9), 'mesh normals are unit');

	// -- convergence under position error control ---------------------------------
	const posSeq = [0.04, 0.01, 0.0025, 0.0006].map(posTol => {
		const r = api.tessellate([chart], field, { posTol, normTol: 1e30 });
		return tessellationError(r, [chart], field, api).posErr;
	});
	check(posSeq[1] < posSeq[0] && posSeq[2] < posSeq[1] && posSeq[3] < posSeq[2],
		`position error shrinks with posTol (${posSeq.map(x => x.toExponential(2)).join(' -> ')})`);
	check(posSeq[3] < posSeq[0] / 4, 'position error converges by more than 4x');

	// -- convergence under normal error control -----------------------------------
	const nrmSeq = [0.4, 0.1, 0.025].map(normTol => {
		const r = api.tessellate([chart], field, { normTol, posTol: 1e30 });
		return tessellationError(r, [chart], field, api).nrmErr;
	});
	check(nrmSeq[1] < nrmSeq[0] && nrmSeq[2] < nrmSeq[1],
		`normal error shrinks with normTol (${nrmSeq.map(x => x.toExponential(2)).join(' -> ')})`);
	check(nrmSeq[2] < nrmSeq[0] / 3, 'normal error converges by more than 3x');

	// -- repeated evaluation is deterministic --------------------------------------
	const opts = { normTol: 0.05, posTol: 0.005 };
	const run1 = api.tessellate([chart], field, opts);
	const run2 = api.tessellate([chart], field, opts);
	check(run1.mesh.faces.length === run2.mesh.faces.length &&
		run1.mesh.points.length === run2.mesh.points.length, 'repeated generation is deterministic in size');
	let maxRepeat = 0;
	run1.mesh.points.forEach((p, i) => { maxRepeat = Math.max(maxRepeat, dist(p, run2.mesh.points[i])); });
	check(maxRepeat === 0, 'repeated generation is bitwise identical');

	// -- height field may change between generations; old results stay valid -------
	const savedPoints = run1.mesh.points.map(p => p.slice());
	const savedFaces = run1.mesh.faces.length;
	const callsBefore = fieldCalls;
	holder.amp = 0.05;
	const changed = api.tessellate([chart], field, opts);
	holder.amp = 0.02;
	check(fieldCalls > callsBefore, 'height field is re-evaluated across generations (no stale cache)');
	let differs = changed.mesh.points.length !== run1.mesh.points.length;
	if (!differs) {
		let d = 0;
		changed.mesh.points.forEach((p, i) => { d = Math.max(d, dist(p, run1.mesh.points[i])); });
		differs = d > 1e-3;
	}
	check(differs, 'changed height field produces a new mesh');
	let maxDrift = 0;
	run1.mesh.points.forEach((p, i) => { maxDrift = Math.max(maxDrift, dist(p, savedPoints[i])); });
	check(maxDrift === 0 && run1.mesh.faces.length === savedFaces, 'previous mesh remains readable and unmodified');

	// -- finite budget: exhaustion errors out, then legal calls still work ---------
	throws(check, () => api.tessellate([chart], field, { maxEvaluations: 40 }),
		/budget/i, 'exhausted subdivision budget raises a clear error');
	throws(check, () => api.tessellate([chart], field, { maxEvaluations: 40 }),
		err => err && err.code === 'SUBDIVISION_BUDGET_EXHAUSTED', 'budget error carries its code');
	const recovered = api.tessellate([chart], field, opts);
	check(recovered.mesh.faces.length > 0 && recovered.mesh.points.every(p => p.every(Number.isFinite)),
		'tessellation still succeeds after a budget failure');
}

module.exports = { Displacement, Seams, Refinement };
