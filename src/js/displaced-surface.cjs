'use strict';
//
// displaced-surface.cjs
//
// Normal-displaced rational surfaces on top of the shipped verb NURBS evaluator.
//
// A *chart* couples a `verb.core.NurbsSurfaceData` base patch with an
// orientation flag (+1/-1) and a smooth map from local surface parameters to
// shared material coordinates. A *height field* supplies a scalar height and
// its two material-coordinate partials. The displaced surface is
//
//     P(u,v) = S(u,v) + s * h(m(u,v)) * N(u,v)
//
// where S is the base rational surface, N its unit normal, s the orientation
// flag, h the height field and m the material map. Tangents are the exact
// analytic derivatives of P: the height gradient is pulled back through the
// map Jacobian (chain rule) and the normal derivatives dN/du, dN/dv come from
// the second-order rational derivatives of the base surface. The oriented
// unit normal is s * normalize(P_u x P_v), so reparameterized charts of one
// physical surface agree.
//
// The evaluation chain plugs into verb's real AdaptiveRefinementNode: a
// subclass overrides evaluation (and adds a positional flatness test) while
// inheriting the production corner/midpoint caching, normal-based subdivision
// criteria and triangulation. Declared seams are stitched by sampling the
// shared physical edge at the union of both sides' refined edge stations, so
// both patches emit pointwise-identical vertices along the seam while their
// interiors refine independently.
//
// Everything is synchronous JavaScript on top of build/js/verbHaxe.js; no
// workers, no npm packages, no finite differences in production code.

const verb = require('../../task_support/load-verb.cjs');

const Eval = verb.eval.Eval;
const MeshData = verb.core.MeshData;
const AdaptiveRefinementNode = verb.eval.AdaptiveRefinementNode;

// ---------------------------------------------------------------------------
// small vector helpers (production math, no differencing anywhere)
// ---------------------------------------------------------------------------

const cross = (a, b) => [
	a[1] * b[2] - a[2] * b[1],
	a[2] * b[0] - a[0] * b[2],
	a[0] * b[1] - a[1] * b[0]
];
const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const norm = a => Math.hypot(a[0], a[1], a[2]);
const dist = (a, b) => Math.hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);

const isFinite3 = v => Number.isFinite(v[0]) && Number.isFinite(v[1]) && Number.isFinite(v[2]);

// ---------------------------------------------------------------------------
// error types
// ---------------------------------------------------------------------------

// Thrown when the finite subdivision budget (maxEvaluations) is exhausted.
// Tessellation fails atomically: no partial, potentially cracked mesh is
// ever published.
class SubdivisionBudgetError extends Error {
	constructor(maxEvaluations) {
		super(`subdivision budget exhausted: maxEvaluations=${maxEvaluations} reached; ` +
			'release a larger budget or coarser tolerances');
		this.name = 'SubdivisionBudgetError';
		this.code = 'SUBDIVISION_BUDGET_EXHAUSTED';
	}
}

// Thrown when a declared seam does not close: the two sides evaluated at the
// actually adopted edge stations differ by more than seamTolerance.
class IncompatibleSeamError extends Error {
	constructor(message) {
		super(message);
		this.name = 'IncompatibleSeamError';
		this.code = 'INCOMPATIBLE_SEAM';
	}
}

// ---------------------------------------------------------------------------
// validation
// ---------------------------------------------------------------------------

const BRAND = Symbol('displaced-surface-chart');

function isNonDecreasing(a) {
	for (let i = 1; i < a.length; i++) if (!(a[i] >= a[i - 1])) return false;
	return true;
}

// Validate a NurbsSurfaceData object: positive weights, finite coefficients,
// consistent knot vectors and a non-degenerate parameter domain (which need
// not be the unit square).
function validateSurfaceData(surface, what) {
	const name = what || 'surface';
	if (!surface || typeof surface !== 'object') throw new TypeError(`${name}: expected a NurbsSurfaceData object`);
	const { degreeU, degreeV, knotsU, knotsV, controlPoints } = surface;
	if (!Number.isInteger(degreeU) || degreeU < 1) throw new TypeError(`${name}: degreeU must be an integer >= 1`);
	if (!Number.isInteger(degreeV) || degreeV < 1) throw new TypeError(`${name}: degreeV must be an integer >= 1`);
	for (const [knots, label] of [[knotsU, 'knotsU'], [knotsV, 'knotsV']]) {
		if (!Array.isArray(knots) || knots.length < 2 * (label === 'knotsU' ? degreeU : degreeV) + 2) {
			throw new TypeError(`${name}: ${label} must be an array of at least 2*degree+2 knots`);
		}
		if (!knots.every(Number.isFinite)) throw new TypeError(`${name}: ${label} contains non-finite knots`);
		if (!isNonDecreasing(knots)) throw new TypeError(`${name}: ${label} must be non-decreasing`);
		if (!(knots[knots.length - 1] > knots[0])) throw new RangeError(`${name}: degenerate parameter domain in ${label}`);
	}
	if (!Array.isArray(controlPoints) || controlPoints.length === 0 || !Array.isArray(controlPoints[0])) {
		throw new TypeError(`${name}: controlPoints must be a non-empty 2d array`);
	}
	const nu = controlPoints.length, nv = controlPoints[0].length;
	if (knotsU.length !== nu + degreeU + 1) throw new TypeError(`${name}: knotsU/controlPoints/degreeU relation is invalid`);
	if (knotsV.length !== nv + degreeV + 1) throw new TypeError(`${name}: knotsV/controlPoints/degreeV relation is invalid`);
	for (let i = 0; i < nu; i++) {
		if (!Array.isArray(controlPoints[i]) || controlPoints[i].length !== nv) {
			throw new TypeError(`${name}: controlPoints must be rectangular`);
		}
		for (let j = 0; j < nv; j++) {
			const p = controlPoints[i][j];
			if (!Array.isArray(p) || p.length !== 4 || !p.every(Number.isFinite)) {
				throw new TypeError(`${name}: control point (${i},${j}) must be a finite [x,y,z,w] quadruple`);
			}
			if (!(p[3] > 0)) throw new RangeError(`${name}: control point (${i},${j}) has non-positive weight ${p[3]}`);
		}
	}
}

// Create a validated chart.
//
// spec.surface     : verb.core.NurbsSurfaceData (positive weights, no singularities)
// spec.orientation : +1 or -1, correcting the base normal direction
// spec.map         : (u,v) -> { point:[m0,m1], jacobian:[[dm0/du,dm0/dv],[dm1/du,dm1/dv]] }
// spec.id          : optional caller label carried through to the chart
function createChart(spec) {
	if (!spec || typeof spec !== 'object') throw new TypeError('chart spec must be an object');
	validateSurfaceData(spec.surface, 'chart.surface');
	if (spec.orientation !== 1 && spec.orientation !== -1) {
		throw new TypeError(`chart.orientation must be +1 or -1, got ${spec.orientation}`);
	}
	if (typeof spec.map !== 'function') throw new TypeError('chart.map must be a function (u,v) -> {point, jacobian}');
	const chart = Object.freeze({
		surface: spec.surface,
		orientation: spec.orientation,
		map: spec.map,
		id: spec.id === undefined ? null : spec.id,
		[BRAND]: true
	});
	return chart;
}

function asChart(spec) {
	if (spec && spec[BRAND]) return spec;
	return createChart(spec);
}

// Validate one map evaluation.
function checkMapOutput(mapped, u, v) {
	if (!mapped || typeof mapped !== 'object') {
		throw new TypeError(`map(${u},${v}) must return {point, jacobian}`);
	}
	const m = mapped.point, J = mapped.jacobian;
	if (!Array.isArray(m) || m.length !== 2 || !Number.isFinite(m[0]) || !Number.isFinite(m[1])) {
		throw new TypeError(`map(${u},${v}): material point must be a finite pair`);
	}
	if (!Array.isArray(J) || J.length !== 2 || !Array.isArray(J[0]) || !Array.isArray(J[1]) ||
		!Number.isFinite(J[0][0]) || !Number.isFinite(J[0][1]) ||
		!Number.isFinite(J[1][0]) || !Number.isFinite(J[1][1])) {
		throw new TypeError(`map(${u},${v}): jacobian must be a finite 2x2 matrix`);
	}
	// Singular (or numerically singular) jacobians are rejected: the pullback of
	// the height gradient would be meaningless.
	const det = J[0][0] * J[1][1] - J[0][1] * J[1][0];
	const scale = J[0][0] * J[0][0] + J[0][1] * J[0][1] + J[1][0] * J[1][0] + J[1][1] * J[1][1];
	if (!(scale > 0) || !(Math.abs(det) > 1e-12 * scale)) {
		throw new RangeError(`map(${u},${v}): singular jacobian (det=${det})`);
	}
	return mapped;
}

// Validate one height field evaluation.
function checkFieldOutput(h, m0, m1) {
	if (!h || typeof h !== 'object') {
		throw new TypeError(`height field at (${m0},${m1}) must return {value, gradient}`);
	}
	if (!Number.isFinite(h.value)) {
		throw new TypeError(`height field at (${m0},${m1}): non-finite height value`);
	}
	if (!Array.isArray(h.gradient) || h.gradient.length !== 2 ||
		!Number.isFinite(h.gradient[0]) || !Number.isFinite(h.gradient[1])) {
		throw new TypeError(`height field at (${m0},${m1}): non-finite height gradient`);
	}
	return h;
}

// ---------------------------------------------------------------------------
// core displaced-surface evaluation (analytic, no differencing)
// ---------------------------------------------------------------------------

function domainOf(surface) {
	return {
		umin: surface.knotsU[0],
		umax: surface.knotsU[surface.knotsU.length - 1],
		vmin: surface.knotsV[0],
		vmax: surface.knotsV[surface.knotsV.length - 1]
	};
}

function checkUv(surface, u, v) {
	if (!Number.isFinite(u) || !Number.isFinite(v)) {
		throw new TypeError(`parameters must be finite, got (${u},${v})`);
	}
	const d = domainOf(surface);
	const tu = 1e-9 * (d.umax - d.umin), tv = 1e-9 * (d.vmax - d.vmin);
	if (u < d.umin - tu || u > d.umax + tu || v < d.vmin - tv || v > d.vmax + tv) {
		throw new RangeError(`(${u},${v}) outside parameter domain ` +
			`[${d.umin},${d.umax}]x[${d.vmin},${d.vmax}]`);
	}
}

// Evaluate the displaced surface at (u,v).
//
// Returns { point, du, dv, normal, degen, uv } where du/dv are the local
// parametric tangent derivatives and normal is the oriented unit normal.
function evaluateCore(chart, field, u, v) {
	checkUv(chart.surface, u, v);

	// Base surface jet: point, first and second rational derivatives.
	const d = Eval.rationalSurfaceDerivatives(chart.surface, u, v, 2);
	const S = d[0][0], Su = d[1][0], Sv = d[0][1];
	const Suu = d[2][0], Suv = d[1][1], Svv = d[0][2];
	for (const w of [S, Su, Sv, Suu, Suv, Svv]) {
		if (!isFinite3(w)) throw new Error(`base surface returned non-finite derivatives at (${u},${v})`);
	}

	// Base unit normal and its parametric derivatives from the second-order
	// rational derivatives: n = Su x Sv, N = n/|n|,
	// dN = dn/|n| - n (n.dn) / |n|^3.
	const n = cross(Su, Sv);
	const ln = norm(n);
	if (!(ln > 0)) throw new Error(`degenerate base surface normal at (${u},${v})`);
	const inv = 1 / ln, inv3 = inv * inv * inv;
	const N = [n[0] * inv, n[1] * inv, n[2] * inv];
	const nux = cross(Suu, Sv), nuy = cross(Su, Suv);
	const nu = [nux[0] + nuy[0], nux[1] + nuy[1], nux[2] + nuy[2]];
	const nvx = cross(Suv, Sv), nvy = cross(Su, Svv);
	const nv = [nvx[0] + nvy[0], nvx[1] + nvy[1], nvx[2] + nvy[2]];
	const anu = dot(n, nu), anv = dot(n, nv);
	const Nu = [nu[0] * inv - n[0] * anu * inv3, nu[1] * inv - n[1] * anu * inv3, nu[2] * inv - n[2] * anu * inv3];
	const Nv = [nv[0] * inv - n[0] * anv * inv3, nv[1] * inv - n[1] * anv * inv3, nv[2] * inv - n[2] * anv * inv3];

	// Material map and height field; gradient pulled back through the jacobian.
	const mapped = checkMapOutput(chart.map(u, v), u, v);
	const J = mapped.jacobian;
	const h = checkFieldOutput(field(mapped.point[0], mapped.point[1]), mapped.point[0], mapped.point[1]);
	const hu = h.gradient[0] * J[0][0] + h.gradient[1] * J[1][0];
	const hv = h.gradient[0] * J[0][1] + h.gradient[1] * J[1][1];

	// Displaced point and exact tangents of P = S + s*h*N.
	const s = chart.orientation;
	const hv0 = h.value, sh = s * hv0;
	const point = [S[0] + sh * N[0], S[1] + sh * N[1], S[2] + sh * N[2]];
	const du = [
		Su[0] + s * (hu * N[0] + hv0 * Nu[0]),
		Su[1] + s * (hu * N[1] + hv0 * Nu[1]),
		Su[2] + s * (hu * N[2] + hv0 * Nu[2])
	];
	const dv = [
		Sv[0] + s * (hv * N[0] + hv0 * Nv[0]),
		Sv[1] + s * (hv * N[1] + hv0 * Nv[1]),
		Sv[2] + s * (hv * N[2] + hv0 * Nv[2])
	];

	// Oriented unit normal of the displaced surface.
	const np = cross(du, dv);
	const lp = norm(np);
	const degen = !(lp > 1e-13);
	let normal;
	if (degen) {
		normal = [np[0], np[1], np[2]]; // mirrors verb's degenerate-normal handling
	} else {
		const q = s / lp;
		normal = [np[0] * q, np[1] * q, np[2] * q];
	}
	if (!isFinite3(point) || !isFinite3(du) || !isFinite3(dv) || !isFinite3(normal)) {
		throw new Error(`non-finite displaced evaluation at (${u},${v})`);
	}
	return { point, du, dv, normal, degen, uv: [u, v] };
}

// Public single-shot entry: displaced point, both tangent derivatives and the
// oriented unit normal at (u,v).
function evaluate(chart, field, u, v) {
	const c = asChart(chart);
	if (typeof field !== 'function') throw new TypeError('height field must be a function (m0,m1) -> {value, gradient}');
	return evaluateCore(c, field, u, v);
}

// ---------------------------------------------------------------------------
// adaptive refinement on the displaced surface
// ---------------------------------------------------------------------------

// A refinement node whose evaluation, caching and subdivision criteria run on
// the displaced surface. Inherits corner/midpoint caching, the normal-based
// split criteria, T-junction handling and triangulation from verb's
// production AdaptiveRefinementNode; overrides the surface evaluation and
// adds a positional flatness criterion so refinement is driven by the
// displaced geometry (positions *and* normals), never by the base patch
// alone. Children are created as DisplacedRefinementNode so the whole tree
// evaluates the displaced surface.
class DisplacedRefinementNode extends AdaptiveRefinementNode {
	constructor(ctx, chartIndex, corners, neighbors) {
		super(ctx.charts[chartIndex].surface, corners, neighbors === undefined ? null : neighbors);
		this.ctx = ctx;
		this.chartIndex = chartIndex;
		ctx.stats.nodes++;
	}

	evalSrf(u, v, srfPt) {
		const r = this.ctx.evaluators[this.chartIndex].evaluate(u, v);
		const target = srfPt != null ? srfPt : { uv: [u, v], id: -1, degen: false, point: null, normal: null };
		target.point = r.point;
		target.normal = r.normal;
		target.degen = r.degen;
		return target;
	}

	// Cache the center evaluation (the shipped implementation re-evaluates).
	center() {
		if (this.centerPoint == null) this.centerPoint = this.evalSrf(this.u05, this.v05);
		return this.centerPoint;
	}

	shouldDivide(options, currentDepth) {
		if (currentDepth < options.minDepth) return true;
		if (currentDepth >= options.maxDepth) return false;
		// Production normal-based criteria (also fixes degenerate normals and
		// sets splitVert/splitHoriz used by _divide below).
		if (super.shouldDivide(options, currentDepth)) return true;
		if (this.hasBadNormals()) return false;
		// Positional flatness: displaced center and edge midpoints vs. the
		// bilinear interpolation of the corners. Probing the midpoints keeps
		// the criterion honest for height fields whose variation cancels at
		// the cell center; their evaluations are cached and reused as
		// children corners if the node divides.
		if (options.posTol < Infinity) {
			const cs = this.corners;
			const c = this.center().point;
			const mx = (cs[0].point[0] + cs[1].point[0] + cs[2].point[0] + cs[3].point[0]) / 4;
			const my = (cs[0].point[1] + cs[1].point[1] + cs[2].point[1] + cs[3].point[1]) / 4;
			const mz = (cs[0].point[2] + cs[1].point[2] + cs[2].point[2] + cs[3].point[2]) / 4;
			let dev = Math.hypot(c[0] - mx, c[1] - my, c[2] - mz);
			for (let i = 0; i < 4 && dev <= options.posTol; i++) {
				const mp = this.midpoint(i).point;
				const c0 = cs[i].point, c1 = cs[(i + 1) % 4].point;
				const ex = (c0[0] + c1[0]) / 2, ey = (c0[1] + c1[1]) / 2, ez = (c0[2] + c1[2]) / 2;
				dev = Math.max(dev, Math.hypot(mp[0] - ex, mp[1] - ey, mp[2] - ez));
			}
			if (dev > options.posTol) {
				this.splitVert = true;
				this.splitHoriz = true;
				return true;
			}
		}
		return false;
	}

	// Mirrors the production _divide but spawns displaced nodes so the whole
	// tree keeps evaluating (and caching) the displaced surface.
	_divide(options, currentDepth, horiz) {
		this.evalCorners();
		if (!this.shouldDivide(options, currentDepth)) return;
		currentDepth++;
		if (this.splitVert && !this.splitHoriz) {
			horiz = false;
		} else if (!this.splitVert && this.splitHoriz) {
			horiz = true;
		}
		this.horizontal = horiz;
		if (this.horizontal) {
			const bott = [this.corners[0], this.corners[1], this.midpoint(1), this.midpoint(3)];
			const top = [this.midpoint(3), this.midpoint(1), this.corners[2], this.corners[3]];
			this.children = [
				new DisplacedRefinementNode(this.ctx, this.chartIndex, bott),
				new DisplacedRefinementNode(this.ctx, this.chartIndex, top)
			];
			this.children[0].neighbors = [this.neighbors[0], this.neighbors[1], this.children[1], this.neighbors[3]];
			this.children[1].neighbors = [this.children[0], this.neighbors[1], this.neighbors[2], this.neighbors[3]];
		} else {
			const left = [this.corners[0], this.midpoint(0), this.midpoint(2), this.corners[3]];
			const right = [this.midpoint(0), this.corners[1], this.corners[2], this.midpoint(2)];
			this.children = [
				new DisplacedRefinementNode(this.ctx, this.chartIndex, left),
				new DisplacedRefinementNode(this.ctx, this.chartIndex, right)
			];
			this.children[0].neighbors = [this.neighbors[0], this.children[1], this.neighbors[2], this.neighbors[3]];
			this.children[1].neighbors = [this.neighbors[0], this.neighbors[1], this.neighbors[2], this.children[0]];
		}
		for (const child of this.children) child._divide(options, currentDepth, !horiz);
	}

	// Injects the shared seam stations (evaluated through the displaced
	// evaluator during seam preparation) into boundary edges, exactly like the
	// production code injects a refined neighbor's corners. Both sides of a
	// declared seam therefore emit vertices at identical physical positions.
	getAllCorners(edgeIndex) {
		const base = super.getAllCorners(edgeIndex);
		if (this.neighbors[edgeIndex] != null) return base; // interior edge
		const perChart = this.ctx.edgeStations[this.chartIndex];
		if (!perChart) return base;
		const stations = perChart[edgeIndex];
		if (!stations || stations.length === 0) return base;
		const axis = EDGE_AXIS[edgeIndex];
		const a = this.corners[edgeIndex].uv[axis];
		const b = this.corners[(edgeIndex + 1) % 4].uv[axis];
		const lo = Math.min(a, b), hi = Math.max(a, b);
		const eps = this.ctx.edgeEps[this.chartIndex][axis];
		const inside = [];
		for (const s of stations) {
			if (s.param > lo + eps && s.param < hi - eps) inside.push(s);
		}
		if (inside.length === 0) return base;
		// stations are stored sorted by ascending parameter; edges 2 and 3 run
		// from high to low parameter along the boundary walk.
		const ordered = a < b ? inside : inside.slice().reverse();
		return base.concat(ordered.map(s => s.srfpt));
	}
}

// edge i runs from corner i to corner (i+1)%4; edges 0,2 vary in u, 1,3 in v.
const EDGE_AXIS = [0, 1, 0, 1];

// ---------------------------------------------------------------------------
// tessellation context: per-call evaluators, budget and caches
// ---------------------------------------------------------------------------

function normalizeOptions(options) {
	const o = options || {};
	const num = (value, fallback, name, allowInfinity) => {
		const x = value === undefined || value === null ? fallback : value;
		const ok = typeof x === 'number' && !Number.isNaN(x) && x > 0 &&
			(allowInfinity || Number.isFinite(x));
		if (!ok) {
			throw new RangeError(`options.${name} must be ${allowInfinity ?
				'positive (Infinity disables the criterion)' : 'a positive finite number'}, got ${x}`);
		}
		return x;
	};
	const int = (value, fallback, name, min) => {
		const x = value === undefined || value === null ? fallback : value;
		if (!Number.isInteger(x) || x < min) throw new RangeError(`options.${name} must be an integer >= ${min}, got ${x}`);
		return x;
	};
	const normTol = num(o.normTol, 2.5e-2, 'normTol', true);
	const posTol = num(o.posTol, 1e-2, 'posTol', true);
	const minDepth = int(o.minDepth, 0, 'minDepth', 0);
	const maxDepth = int(o.maxDepth, 10, 'maxDepth', 0);
	if (minDepth > maxDepth) throw new RangeError(`options.minDepth (${minDepth}) exceeds options.maxDepth (${maxDepth})`);
	const minDivsU = int(o.minDivsU, 1, 'minDivsU', 1);
	const minDivsV = int(o.minDivsV, 1, 'minDivsV', 1);
	const maxEvaluations = int(o.maxEvaluations, 200000, 'maxEvaluations', 1);
	const seamTolerance = num(o.seamTolerance, 1e-8, 'seamTolerance', false);
	return { normTol, posTol, minDepth, maxDepth, minDivsU, minDivsV, maxEvaluations, seamTolerance };
}

// Per-chart evaluator with a per-call memo: repeated evaluation at identical
// parameters inside one generation hits the cache; nothing survives the call,
// so a changed height field is never served stale across generations.
function makeEvaluator(ctx, chartIndex) {
	const chart = ctx.charts[chartIndex];
	const cache = new Map();
	return {
		chart,
		evaluate(u, v) {
			const key = u + ',' + v;
			let r = cache.get(key);
			if (r === undefined) {
				if (ctx.budget.remaining <= 0) throw new SubdivisionBudgetError(ctx.options.maxEvaluations);
				ctx.budget.remaining--;
				ctx.stats.evaluations++;
				r = evaluateCore(chart, ctx.field, u, v);
				cache.set(key, r);
			}
			return r;
		}
	};
}

// Build and adaptively refine the initial node forest of one chart, following
// the production divideRationalSurfaceAdaptive layout.
function buildForest(ctx, chartIndex) {
	const chart = ctx.charts[chartIndex];
	const srf = chart.surface;
	const o = ctx.options;
	const minU = (srf.controlPoints.length - 1) * 2;
	const minV = (srf.controlPoints[0].length - 1) * 2;
	const divsU = Math.max(o.minDivsU, minU);
	const divsV = Math.max(o.minDivsV, minV);
	const d = domainOf(srf);
	const du = (d.umax - d.umin) / divsU;
	const dv = (d.vmax - d.vmin) / divsV;
	const ev = ctx.evaluators[chartIndex];

	const pts = [];
	for (let i = 0; i <= divsV; i++) {
		const row = [];
		for (let j = 0; j <= divsU; j++) {
			// pin the far endpoints to the exact domain bounds so boundary
			// detection and seam stationing stay exact
			const u = j === divsU ? d.umax : d.umin + du * j;
			const v = i === divsV ? d.vmax : d.vmin + dv * i;
			const r = ev.evaluate(u, v);
			row.push({ uv: [u, v], id: -1, degen: r.degen, point: r.point, normal: r.normal });
		}
		pts.push(row);
	}

	const divs = [];
	for (let i = 0; i < divsV; i++) {
		for (let j = 0; j < divsU; j++) {
			const corners = [
				pts[divsV - i - 1][j], pts[divsV - i - 1][j + 1],
				pts[divsV - i][j + 1], pts[divsV - i][j]
			];
			divs.push(new DisplacedRefinementNode(ctx, chartIndex, corners));
		}
	}
	for (let i = 0; i < divsV; i++) {
		for (let j = 0; j < divsU; j++) {
			const ci = i * divsU + j;
			const north = i === 0 ? null : divs[ci - divsU];
			const south = i === divsV - 1 ? null : divs[ci + divsU];
			const east = j === divsU - 1 ? null : divs[ci + 1];
			const west = j === 0 ? null : divs[ci - 1];
			divs[ci].neighbors = [south, east, north, west];
			divs[ci].divide(o);
		}
	}
	return divs;
}

// ---------------------------------------------------------------------------
// seams
// ---------------------------------------------------------------------------

// Canonical edge parameterization: t in [0,1] walks corner edge -> corner
// edge+1 of the parameter domain (edge 0: v=vmin, 1: u=umax, 2: v=vmax,
// 3: u=umin).
function edgeUV(surface, edge, t) {
	const d = domainOf(surface);
	switch (edge) {
		case 0: return [d.umin + t * (d.umax - d.umin), d.vmin];
		case 1: return [d.umax, d.vmin + t * (d.vmax - d.vmin)];
		case 2: return [d.umin + t * (d.umax - d.umin), d.vmax];
		case 3: return [d.umin, d.vmin + t * (d.vmax - d.vmin)];
	}
	throw new RangeError(`invalid edge index ${edge}`);
}

function edgeParamOf(surface, edge, uv) {
	const d = domainOf(surface);
	if (edge === 0 || edge === 2) return (uv[0] - d.umin) / (d.umax - d.umin);
	return (uv[1] - d.vmin) / (d.vmax - d.vmin);
}

function nodeTouchesEdge(node, surface, edge) {
	const c = node.corners;
	const d = domainOf(surface);
	switch (edge) {
		case 0: return c[0].uv[1] === d.vmin && c[1].uv[1] === d.vmin;
		case 1: return c[1].uv[0] === d.umax && c[2].uv[0] === d.umax;
		case 2: return c[2].uv[1] === d.vmax && c[3].uv[1] === d.vmax;
		case 3: return c[3].uv[0] === d.umin && c[0].uv[0] === d.umin;
	}
	return false;
}

// Collect the refined boundary partition of one chart edge: a map from the
// canonical edge parameter t to the leaf corner object living there.
function collectBoundaryCorners(forest, surface, edge) {
	const out = new Map();
	const visit = node => {
		if (!nodeTouchesEdge(node, surface, edge)) return;
		if (node.isLeaf()) {
			const c0 = node.corners[edge];
			const c1 = node.corners[(edge + 1) % 4];
			out.set(edgeParamOf(surface, edge, c0.uv), c0);
			out.set(edgeParamOf(surface, edge, c1.uv), c1);
			return;
		}
		for (const child of node.children) visit(child);
	};
	for (const root of forest) visit(root);
	return out;
}

function validateSeamSpec(spec, index, chartCount) {
	if (!spec || typeof spec !== 'object') throw new TypeError(`seam ${index}: expected an object`);
	const { chartA, edgeA, chartB, edgeB } = spec;
	for (const [value, name] of [[chartA, 'chartA'], [chartB, 'chartB']]) {
		if (!Number.isInteger(value) || value < 0 || value >= chartCount) {
			throw new RangeError(`seam ${index}: ${name} must be a chart index in [0,${chartCount}), got ${value}`);
		}
	}
	for (const [value, name] of [[edgeA, 'edgeA'], [edgeB, 'edgeB']]) {
		if (!Number.isInteger(value) || value < 0 || value > 3) {
			throw new RangeError(`seam ${index}: ${name} must be an edge index in 0..3, got ${value}`);
		}
	}
	if (chartA === chartB && edgeA === edgeB) {
		throw new RangeError(`seam ${index}: degenerate seam gluing an edge to itself`);
	}
	const reversed = spec.reversed === undefined ? false : spec.reversed;
	if (typeof reversed !== 'boolean') throw new TypeError(`seam ${index}: reversed must be a boolean`);
	return { chartA, edgeA, chartB, edgeB, reversed };
}

// Prepare declared seams after refinement and before triangulation: build the
// shared physical edge sampling (the union of both sides' refined edge
// stations), evaluate both sides at every adopted station, verify pointwise
// compatibility and register the stations for boundary injection.
function prepareSeams(ctx, forests, seamSpecs) {
	const prepared = [];
	const usedHalfEdges = new Set();

	seamSpecs.forEach((rawSpec, si) => {
		const spec = validateSeamSpec(rawSpec, si, ctx.charts.length);
		for (const half of [[spec.chartA, spec.edgeA], [spec.chartB, spec.edgeB]]) {
			const key = half[0] + ':' + half[1];
			if (usedHalfEdges.has(key)) throw new RangeError(`seam ${si}: chart ${half[0]} edge ${half[1]} is declared twice`);
			usedHalfEdges.add(key);
		}

		const srfA = ctx.charts[spec.chartA].surface;
		const srfB = ctx.charts[spec.chartB].surface;
		const cornersA = collectBoundaryCorners(forests[spec.chartA], srfA, spec.edgeA);
		const cornersB = collectBoundaryCorners(forests[spec.chartB], srfB, spec.edgeB);
		if (cornersA.size < 2 || cornersB.size < 2) {
			throw new IncompatibleSeamError(`seam ${si}: an edge has no refined boundary`);
		}

		// Union of both sides' edge stations in the common physical parameter.
		const ts = [];
		for (const t of cornersA.keys()) ts.push(t);
		for (const tB of cornersB.keys()) ts.push(spec.reversed ? 1 - tB : tB);
		ts.sort((a, b) => a - b);
		const stations = [];
		for (const t of ts) {
			if (stations.length === 0 || t - stations[stations.length - 1] > 1e-9) stations.push(t);
		}
		if (stations.length < 2 || stations[0] > 1e-9 || stations[stations.length - 1] < 1 - 1e-9) {
			throw new IncompatibleSeamError(`seam ${si}: edge stations do not span [0,1]`);
		}

		// Evaluate both sides at every adopted station and verify that the
		// declaration actually closes the same physical edge.
		const findCorner = (map, t) => {
			for (const [tk, corner] of map) if (Math.abs(tk - t) <= 1e-9) return corner;
			return null;
		};
		const sideA = [], sideB = [];
		const pairs = [];
		let maxGap = 0;
		for (const t of stations) {
			const tA = t;
			const tB = spec.reversed ? 1 - t : t;
			const uvA = edgeUV(srfA, spec.edgeA, tA);
			const uvB = edgeUV(srfB, spec.edgeB, tB);
			const rA = ctx.evaluators[spec.chartA].evaluate(uvA[0], uvA[1]);
			const rB = ctx.evaluators[spec.chartB].evaluate(uvB[0], uvB[1]);
			const gap = dist(rA.point, rB.point);
			maxGap = Math.max(maxGap, gap);
			if (!(gap <= ctx.options.seamTolerance)) {
				throw new IncompatibleSeamError(
					`seam ${si}: incompatible edges; sides differ by ${gap} at edge parameter ${t} ` +
					`(tolerance ${ctx.options.seamTolerance})`);
			}
			// Reuse existing refined corner objects where a station coincides,
			// so the seam reuses the chart's own cached vertices.
			const spA = findCorner(cornersA, tA) ||
				{ uv: uvA, id: -1, degen: rA.degen, point: rA.point, normal: rA.normal };
			const spB = findCorner(cornersB, tB) ||
				{ uv: uvB, id: -1, degen: rB.degen, point: rB.point, normal: rB.normal };
			sideA.push({ param: uvA[EDGE_AXIS[spec.edgeA]], srfpt: spA });
			sideB.push({ param: uvB[EDGE_AXIS[spec.edgeB]], srfpt: spB });
			pairs.push([spA, spB]);
		}
		sideA.sort((a, b) => a.param - b.param);
		sideB.sort((a, b) => a.param - b.param);

		registerStations(ctx, spec.chartA, spec.edgeA, sideA);
		registerStations(ctx, spec.chartB, spec.edgeB, sideB);
		prepared.push({ ...spec, pairs, stations: stations.length, maxGap });
	});
	return prepared;
}

function registerStations(ctx, chartIndex, edge, side) {
	if (!ctx.edgeStations[chartIndex]) ctx.edgeStations[chartIndex] = [null, null, null, null];
	ctx.edgeStations[chartIndex][edge] = side;
}

// ---------------------------------------------------------------------------
// public tessellation entry
// ---------------------------------------------------------------------------

// Adaptively tessellate displaced charts into one MeshData.
//
// charts  : array of charts (from createChart or raw specs)
// field   : height field (m0,m1) -> { value, gradient:[dm0,dm1] }
// options : { normTol, posTol, minDepth, maxDepth, minDivsU, minDivsV,
//             maxEvaluations, seamTolerance }
// seams   : array of { chartA, edgeA, chartB, edgeB, reversed }
//
// Returns { mesh, chartOfPoint, seams, stats }. mesh is a verb MeshData with
// faces/points/normals/uvs; chartOfPoint[i] is the chart that emitted point i
// (UVs and analytic normals stay per chart; seam vertices are duplicated per
// side, never averaged); seams[i].pairs lists the pointwise-identical vertex
// index pairs along each declared seam.
function tessellate(charts, field, options, seams) {
	if (!Array.isArray(charts) || charts.length === 0) {
		throw new TypeError('tessellate: charts must be a non-empty array');
	}
	if (typeof field !== 'function') {
		throw new TypeError('tessellate: height field must be a function (m0,m1) -> {value, gradient}');
	}
	const opts = normalizeOptions(options);
	const seamSpecs = seams === undefined || seams === null ? [] : seams;
	if (!Array.isArray(seamSpecs)) throw new TypeError('tessellate: seams must be an array');

	const ctx = {
		charts: charts.map(asChart),
		field,
		options: opts,
		budget: { remaining: opts.maxEvaluations },
		stats: { evaluations: 0, nodes: 0 },
		evaluators: [],
		edgeStations: [],
		edgeEps: []
	};
	ctx.evaluators = ctx.charts.map((_, i) => makeEvaluator(ctx, i));
	ctx.edgeEps = ctx.charts.map(c => {
		const d = domainOf(c.surface);
		return [1e-9 * (d.umax - d.umin), 1e-9 * (d.vmax - d.vmin)];
	});

	// 1) adaptive refinement driven by the displaced geometry
	const forests = ctx.charts.map((_, i) => buildForest(ctx, i));

	// 2) declared seams: shared physical edge sampling + compatibility check
	const preparedSeams = prepareSeams(ctx, forests, seamSpecs);

	// 3) triangulate the refined forests (production triangulation)
	const mesh = MeshData.empty();
	const chartOfPoint = [];
	ctx.charts.forEach((chart, ci) => {
		const start = mesh.points.length;
		for (const root of forests[ci]) root.triangulate(mesh);
		for (let i = start; i < mesh.points.length; i++) chartOfPoint[i] = ci;
	});

	// 4) seam vertex correspondence: every adopted station must have emitted
	//    exactly one vertex per side.
	const seamOut = preparedSeams.map(ps => {
		const pairs = ps.pairs.map(([a, b]) => {
			if (a.id < 0 || b.id < 0) {
				throw new Error(`internal error: a seam station was not emitted (chart ${ps.chartA} edge ${ps.edgeA})`);
			}
			return [a.id, b.id];
		});
		return {
			chartA: ps.chartA, edgeA: ps.edgeA,
			chartB: ps.chartB, edgeB: ps.edgeB,
			reversed: ps.reversed,
			stations: ps.stations,
			maxGap: ps.maxGap,
			pairs
		};
	});

	return {
		mesh,
		chartOfPoint,
		seams: seamOut,
		stats: {
			evaluations: ctx.stats.evaluations,
			nodes: ctx.stats.nodes,
			faces: mesh.faces.length,
			points: mesh.points.length
		}
	};
}

// ---------------------------------------------------------------------------
// exact NURBS reparameterization helpers (chart construction utilities)
// ---------------------------------------------------------------------------

function cloneControlPoints(cps) {
	return cps.map(row => row.map(p => p.slice()));
}

// Swap the parameter axes: S'(u,v) = S(v,u).
function swapSurfaceAxes(surface) {
	validateSurfaceData(surface, 'swapSurfaceAxes');
	const cps = surface.controlPoints;
	const nu = cps.length, nv = cps[0].length;
	const out = [];
	for (let j = 0; j < nv; j++) {
		const row = [];
		for (let i = 0; i < nu; i++) row.push(cps[i][j].slice());
		out.push(row);
	}
	return new verb.core.NurbsSurfaceData(
		surface.degreeV, surface.degreeU,
		surface.knotsV.slice(), surface.knotsU.slice(), out);
}

// Reverse the u direction: S'(u) = S(umin+umax-u).
function flipSurfaceU(surface) {
	validateSurfaceData(surface, 'flipSurfaceU');
	const k = surface.knotsU;
	const sum = k[0] + k[k.length - 1];
	const knots = k.slice().reverse().map(x => sum - x);
	const cps = cloneControlPoints(surface.controlPoints).reverse();
	return new verb.core.NurbsSurfaceData(
		surface.degreeU, surface.degreeV, knots, surface.knotsV.slice(), cps);
}

// Reverse the v direction: S'(v) = S(vmin+vmax-v).
function flipSurfaceV(surface) {
	validateSurfaceData(surface, 'flipSurfaceV');
	const k = surface.knotsV;
	const sum = k[0] + k[k.length - 1];
	const knots = k.slice().reverse().map(x => sum - x);
	const cps = cloneControlPoints(surface.controlPoints).map(row => row.reverse());
	return new verb.core.NurbsSurfaceData(
		surface.degreeU, surface.degreeV, surface.knotsU.slice(), knots, cps);
}

function rescaleKnots(knots, newMin, newMax, name) {
	if (!Number.isFinite(newMin) || !Number.isFinite(newMax) || !(newMax > newMin)) {
		throw new RangeError(`${name}: need finite newMin < newMax, got [${newMin},${newMax}]`);
	}
	const oldMin = knots[0], oldMax = knots[knots.length - 1];
	const a = (newMax - newMin) / (oldMax - oldMin);
	return knots.map(k => newMin + a * (k - oldMin));
}

// Affine u reparameterization (parameter density change): S'(u) = S(old u).
function rescaleSurfaceU(surface, newMin, newMax) {
	validateSurfaceData(surface, 'rescaleSurfaceU');
	return new verb.core.NurbsSurfaceData(
		surface.degreeU, surface.degreeV,
		rescaleKnots(surface.knotsU, newMin, newMax, 'rescaleSurfaceU'), surface.knotsV.slice(),
		cloneControlPoints(surface.controlPoints));
}

// Affine v reparameterization (parameter density change).
function rescaleSurfaceV(surface, newMin, newMax) {
	validateSurfaceData(surface, 'rescaleSurfaceV');
	return new verb.core.NurbsSurfaceData(
		surface.degreeU, surface.degreeV,
		surface.knotsU.slice(), rescaleKnots(surface.knotsV, newMin, newMax, 'rescaleSurfaceV'),
		cloneControlPoints(surface.controlPoints));
}

module.exports = {
	createChart,
	evaluate,
	tessellate,
	DisplacedRefinementNode,
	SubdivisionBudgetError,
	IncompatibleSeamError,
	// chart construction utilities
	swapSurfaceAxes,
	flipSurfaceU,
	flipSurfaceV,
	rescaleSurfaceU,
	rescaleSurfaceV,
	// exposed for tests and tooling
	validateSurfaceData
};
