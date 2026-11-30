#!/usr/bin/env node
'use strict';
//
// displacement.cjs - normal-displaced NURBS surface with a nonlinear
// parameter seam, rendered with its analytic normals.
//
// Usage:
//   node examples/displacement.cjs <output-dir> [options]
//
// Options (all optional, key=value):
//   --norm-tol=<f>   normal-error subdivision tolerance      (default 0.02)
//   --pos-tol=<f>    position-error subdivision tolerance    (default 0.004)
//   --max-depth=<n>  maximum refinement depth                (default 10)
//   --width=<n>      shading image width in pixels           (default 480)
//   --height=<n>     shading image height in pixels          (default 360)
//
// Writes <output-dir>/surface.obj (v/vt/vn + faces with normal references)
// and <output-dir>/shading.ppm (Blinn-Phong shading from the analytic
// per-chart normals; the specular highlight crosses the seam smoothly).
//
// Only Node.js built-in modules are used.

const fs = require('node:fs');
const path = require('node:path');

const verb = require('../task_support/load-verb.cjs');
const api = require('../src/js/displaced-surface.cjs');

// ---------------------------------------------------------------------------
// arguments
// ---------------------------------------------------------------------------

function parseArgs(argv) {
	const args = { normTol: 0.02, posTol: 0.004, maxDepth: 10, width: 480, height: 360 };
	const rest = [];
	for (const a of argv) {
		const m = /^--([a-z-]+)=(.+)$/.exec(a);
		if (!m) { rest.push(a); continue; }
		const key = m[1], value = Number(m[2]);
		if (!Number.isFinite(value)) throw new Error(`invalid value for ${key}: ${m[2]}`);
		if (key === 'norm-tol') args.normTol = value;
		else if (key === 'pos-tol') args.posTol = value;
		else if (key === 'max-depth') args.maxDepth = value;
		else if (key === 'width') args.width = Math.round(value);
		else if (key === 'height') args.height = Math.round(value);
		else throw new Error(`unknown option --${key}`);
	}
	if (rest.length !== 1) {
		throw new Error('usage: node examples/displacement.cjs <output-dir> [--norm-tol=f] [--pos-tol=f] [--max-depth=n] [--width=n] [--height=n]');
	}
	if (!(args.width >= 2) || !(args.height >= 2)) throw new Error('width and height must be >= 2');
	return { dir: rest[0], args };
}

// ---------------------------------------------------------------------------
// scene: a smooth rational bump split into two charts joined by a nonlinear
// parameter seam (the seam runs across the bump apex)
// ---------------------------------------------------------------------------

function makeBumpSurface() {
	const rows = [];
	for (let i = 0; i <= 3; i++) {
		const row = [];
		for (let j = 0; j <= 2; j++) {
			const x = i * (2 / 3), y = j * 0.5;
			const bump = Math.sin(Math.PI * x / 2) * Math.sin(Math.PI * y);
			const z = 0.45 * bump;
			const w = 1 + 0.3 * bump; // genuinely rational weights
			row.push([w * x, w * y, w * z, w]);
		}
		rows.push(row);
	}
	return new verb.core.NurbsSurfaceData(3, 2, [0, 0, 0, 0, 2, 2, 2, 2], [0, 0, 0, 1, 1, 1], rows);
}

// Nonlinear material map (nonsingular jacobian everywhere).
const M = (u, v) => [u + 0.5 * u * u, v * (1 + 0.25 * u)];
const JM = (u, v) => [[1 + u, 0], [0.25 * v, 1 + 0.25 * u]];

// Rippled height field on the shared material coordinates.
function heightField(m0, m1) {
	return {
		value: 0.035 * Math.sin(4 * m0) * Math.sin(3 * m1) + 0.015 * Math.cos(2 * m0 * m1),
		gradient: [
			0.14 * Math.cos(4 * m0) * Math.sin(3 * m1) - 0.03 * m1 * Math.sin(2 * m0 * m1),
			0.105 * Math.sin(4 * m0) * Math.cos(3 * m1) - 0.03 * m0 * Math.sin(2 * m0 * m1)
		]
	};
}

function buildCharts() {
	const R = makeBumpSurface();
	const [left, right] = verb.eval.Divide.surfaceSplit(R, 1.0, false);

	// Chart A covers u in [0,1] with the plain (nonlinear) material map.
	const chartA = api.createChart({
		surface: left, orientation: 1, id: 'A',
		map: (u, v) => ({ point: M(u, v), jacobian: JM(u, v) })
	});
	// Chart B covers u in [1,2] with swapped axes and a 3x denser v parameter;
	// the orientation flag corrects the flipped normal.
	const sB = api.rescaleSurfaceV(api.swapSurfaceAxes(right), 0, 3);
	// B(u,v) = R(1+v/3, u): u_phys = 1+v/3, v_phys = u
	const chartB = api.createChart({
		surface: sB, orientation: -1, id: 'B',
		map: (u, v) => {
			const jm = JM(1 + v / 3, u);
			return {
				point: M(1 + v / 3, u),
				jacobian: [[jm[0][1], jm[0][0] / 3], [jm[1][1], jm[1][0] / 3]]
			};
		}
	});
	// A's east edge (u=1) meets B's south edge (v=0) with matching directions.
	const seam = { chartA: 0, edgeA: 1, chartB: 1, edgeB: 0, reversed: false };
	return { charts: [chartA, chartB], seams: [seam] };
}

// ---------------------------------------------------------------------------
// OBJ output
// ---------------------------------------------------------------------------

function writeObj(file, result) {
	const { mesh } = result;
	const out = [];
	out.push('# verb displaced-surface example');
	out.push(`# faces=${mesh.faces.length} points=${mesh.points.length} seams=${result.seams.length}`);
	for (const p of mesh.points) out.push(`v ${p[0]} ${p[1]} ${p[2]}`);
	for (const uv of mesh.uvs) out.push(`vt ${uv[0]} ${uv[1]}`);
	for (const n of mesh.normals) out.push(`vn ${n[0]} ${n[1]} ${n[2]}`);
	for (const f of mesh.faces) {
		const [a, b, c] = f.map(i => i + 1);
		out.push(`f ${a}/${a}/${a} ${b}/${b}/${b} ${c}/${c}/${c}`);
	}
	fs.writeFileSync(file, out.join('\n') + '\n');
}

// ---------------------------------------------------------------------------
// software Blinn-Phong renderer (z-buffered, normals interpolated)
// ---------------------------------------------------------------------------

function renderPpm(file, result, width, height) {
	const { mesh } = result;

	// frame the geometry
	const center = [0, 0, 0];
	for (const p of mesh.points) for (let k = 0; k < 3; k++) center[k] += p[k] / mesh.points.length;
	const viewDir = normalize([0.2, -0.35, 1.0]);   // from the surface toward the camera
	const right = normalize(cross(viewDir, [0, 0, 1]));
	const up = cross(right, viewDir);
	let scale = 0;
	for (const p of mesh.points) {
		const rel = sub(p, center);
		scale = Math.max(scale, Math.abs(dot(rel, right)), Math.abs(dot(rel, up)));
	}
	scale *= 1.08;

	// light mirrored about the view direction: the half vector is vertical,
	// so the specular highlight centers on the bump apex - where the seam runs
	const light = normalize([-0.2, 0.35, 1.0]);
	const half = normalize([light[0] + viewDir[0], light[1] + viewDir[1], light[2] + viewDir[2]]);
	const baseColor = [0.62, 0.68, 0.78];

	const zbuf = new Float64Array(width * height).fill(-Infinity);
	const img = new Float64Array(width * height * 3);

	const project = p => {
		const rel = sub(p, center);
		return [
			(dot(rel, right) / scale * 0.5 + 0.5) * (width - 1),
			(0.5 - dot(rel, up) / scale * 0.5) * (height - 1),
			dot(rel, viewDir)
		];
	};

	for (const f of mesh.faces) {
		const pts = f.map(i => project(mesh.points[i]));
		const nrm = f.map(i => mesh.normals[i]);
		const minX = Math.max(0, Math.floor(Math.min(pts[0][0], pts[1][0], pts[2][0])));
		const maxX = Math.min(width - 1, Math.ceil(Math.max(pts[0][0], pts[1][0], pts[2][0])));
		const minY = Math.max(0, Math.floor(Math.min(pts[0][1], pts[1][1], pts[2][1])));
		const maxY = Math.min(height - 1, Math.ceil(Math.max(pts[0][1], pts[1][1], pts[2][1])));
		const [a, b, c] = pts;
		const area = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]);
		if (Math.abs(area) < 1e-12) continue;
		for (let y = minY; y <= maxY; y++) {
			for (let x = minX; x <= maxX; x++) {
				const w0 = ((b[0] - x) * (c[1] - y) - (c[0] - x) * (b[1] - y)) / area;
				const w1 = ((c[0] - x) * (a[1] - y) - (a[0] - x) * (c[1] - y)) / area;
				const w2 = 1 - w0 - w1;
				if (w0 < -1e-9 || w1 < -1e-9 || w2 < -1e-9) continue;
				const z = w0 * a[2] + w1 * b[2] + w2 * c[2];
				const o = y * width + x;
				if (z <= zbuf[o]) continue;
				zbuf[o] = z;
				let n = normalize([
					w0 * nrm[0][0] + w1 * nrm[1][0] + w2 * nrm[2][0],
					w0 * nrm[0][1] + w1 * nrm[1][1] + w2 * nrm[2][1],
					w0 * nrm[0][2] + w1 * nrm[1][2] + w2 * nrm[2][2]
				]);
				if (dot(n, viewDir) < 0) n = [-n[0], -n[1], -n[2]];
				const diff = Math.max(0, dot(n, light));
				const spec = Math.pow(Math.max(0, dot(n, half)), 90);
				for (let k = 0; k < 3; k++) {
					const shaded = baseColor[k] * (0.18 + 0.7 * diff) + 0.85 * spec;
					img[o * 3 + k] = Math.min(1, shaded);
				}
			}
		}
	}

	const lines = [`P3`, `${width} ${height}`, `255`];
	for (let y = 0; y < height; y++) {
		const row = [];
		for (let x = 0; x < width; x++) {
			const o = (y * width + x) * 3;
			row.push(Math.round(img[o] * 255), Math.round(img[o + 1] * 255), Math.round(img[o + 2] * 255));
		}
		lines.push(row.join(' '));
	}
	fs.writeFileSync(file, lines.join('\n') + '\n');

	// report where the specular peak sits relative to the seam
	let seamX = 0, seamCount = 0;
	for (const seam of result.seams) {
		for (const [i] of seam.pairs) {
			seamX += project(mesh.points[i])[0];
			seamCount++;
		}
	}
	seamX /= Math.max(1, seamCount);
	let peakX = 0, peak = -1;
	for (let y = 0; y < height; y++) {
		for (let x = 0; x < width; x++) {
			const o = (y * width + x) * 3;
			const lum = img[o] + img[o + 1] + img[o + 2];
			if (lum > peak) { peak = lum; peakX = x; }
		}
	}
	return { seamX, peakX };
}

const sub = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const cross = (a, b) => [
	a[1] * b[2] - a[2] * b[1],
	a[2] * b[0] - a[0] * b[2],
	a[0] * b[1] - a[1] * b[0]
];
const normalize = a => { const l = Math.hypot(a[0], a[1], a[2]); return [a[0] / l, a[1] / l, a[2] / l]; };

// ---------------------------------------------------------------------------
// main
// ---------------------------------------------------------------------------

function main() {
	const { dir, args } = parseArgs(process.argv.slice(2));
	fs.mkdirSync(dir, { recursive: true });

	const { charts, seams } = buildCharts();
	const result = api.tessellate(charts, heightField, {
		normTol: args.normTol,
		posTol: args.posTol,
		maxDepth: args.maxDepth
	}, seams);

	const objFile = path.join(dir, 'surface.obj');
	const ppmFile = path.join(dir, 'shading.ppm');
	writeObj(objFile, result);
	const { seamX, peakX } = renderPpm(ppmFile, result, args.width, args.height);

	console.log(`charts=${charts.length} faces=${result.mesh.faces.length} points=${result.mesh.points.length} ` +
		`seam_pairs=${result.seams[0].pairs.length} seam_max_gap=${result.seams[0].maxGap.toExponential(2)}`);
	console.log(`wrote ${objFile}`);
	console.log(`wrote ${ppmFile} (specular peak x=${peakX.toFixed(1)}, seam x=${seamX.toFixed(1)})`);
}

main();
