'use strict';

//
// Fairing OBJ example.
//
// Builds a nonplanar positive-weight NURBS surface, drags a few sampled
// surface points with createFairingPlan, then writes the faired surface to an
// OBJ file using the result's own `evaluate` and first-derivative
// `evaluator`s. Exits non-zero if anything fails or if the output is empty.
//
//   node examples/fairing_obj.cjs out.obj
//

var fs = require('node:fs');
var path = require('node:path');
var nurbs = require('../nurbs');
var createFairingPlan = require('../extras/fairing');

function fail (message) {
  process.stderr.write('fairing_obj: ' + message + '\n');
  process.exit(1);
}

function uniformKnots (n, degree) {
  var knot = [];
  var i;
  for (i = 0; i <= degree; i++) knot.push(0);
  var interior = n - degree - 1;
  for (i = 1; i <= interior; i++) knot.push(i / (interior + 1));
  for (i = 0; i <= degree; i++) knot.push(1);
  return knot;
}

function buildSurface () {
  var n = 5;
  var points = [];
  var weights = [];
  for (var i = 0; i < n; i++) {
    points.push([]);
    weights.push([]);
    for (var j = 0; j < n; j++) {
      var u = i / (n - 1);
      var v = j / (n - 1);
      points[i].push([
        u + 0.18 * Math.sin(1.1 * i + 0.4 * j) / n,
        v + 0.14 * Math.cos(0.7 * i - 1.3 * j) / n,
        0.4 * Math.sin(1.2 * u * Math.PI) * Math.cos(1.6 * v * Math.PI) +
          0.12 * u * v
      ]);
      weights[i].push(1 + 0.28 * Math.sin(1.9 * i + 1.2 * j + 0.6));
    }
  }
  var degree = [3, 3];
  var knots = [uniformKnots(n, degree[0]), uniformKnots(n, degree[1])];
  return nurbs({
    points: points,
    weights: weights,
    degree: degree,
    knots: knots,
    boundary: ['clamped', 'clamped']
  });
}

function cross (a, b) {
  return [
    a[1] * b[2] - a[2] * b[1],
    a[2] * b[0] - a[0] * b[2],
    a[0] * b[1] - a[1] * b[0]
  ];
}

function normalize (v) {
  var len = Math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  if (!(len > 0)) return [0, 0, 1];
  return [v[0] / len, v[1] / len, v[2] / len];
}

function main () {
  if (process.argv.length < 3 || !process.argv[2]) {
    fail('usage: node examples/fairing_obj.cjs <output.obj>');
  }
  var outputPath = path.resolve(process.argv[2]);

  var surface = buildSurface();

  // Four interior sample points to drag. The target positions are the
  // original positions nudged in 3D so the surface actually deforms.
  var anchors = [
    [0.32, 0.38],
    [0.58, 0.31],
    [0.41, 0.66],
    [0.73, 0.58]
  ];
  var offsets = [
    [0.05, -0.02, 0.16],
    [-0.04, 0.05, 0.12],
    [0.02, 0.04, -0.14],
    [-0.06, -0.03, 0.18]
  ];
  var targets = anchors.map(function (a, k) {
    var p = surface.evaluate([], a[0], a[1]);
    return [p[0] + offsets[k][0], p[1] + offsets[k][1], p[2] + offsets[k][2]];
  });

  var plan = createFairingPlan(surface, { anchors: anchors, lambda: 0.01 });
  var result = plan.solve(targets);
  if (!result || result.status !== 'ok' || !result.surface) {
    fail('fairing solve failed with status ' + (result && result.status));
  }
  if (!(result.constraintResidual <= 1e-8) || !(result.stationarityResidual <= 1e-8)) {
    fail('residuals too large: constraint=' + result.constraintResidual + ' stationarity=' + result.stationarityResidual);
  }

  var faired = result.surface;
  var evaluate = faired.evaluate;
  var du = faired.evaluator([1, 0]);
  var dv = faired.evaluator([0, 1]);
  var domain = faired.domain;
  var resolution = 24;
  var minSine = Infinity;

  var vertices = [];
  var normals = [];
  var faces = [];
  var uv = [];

  for (var i = 0; i <= resolution; i++) {
    uv.push([]);
    for (var j = 0; j <= resolution; j++) {
      var u = domain[0][0] + (domain[0][1] - domain[0][0]) * i / resolution;
      var v = domain[1][0] + (domain[1][1] - domain[1][0]) * j / resolution;
      var point = [0, 0, 0];
      evaluate(point, u, v);
      var tangentU = [0, 0, 0];
      var tangentV = [0, 0, 0];
      du(tangentU, u, v);
      dv(tangentV, u, v);
      var normal = normalize(cross(tangentU, tangentV));
      var sinAngle = Math.sqrt(
        (tangentU[0] * tangentU[0] + tangentU[1] * tangentU[1] + tangentU[2] * tangentU[2]) *
        (tangentV[0] * tangentV[0] + tangentV[1] * tangentV[1] + tangentV[2] * tangentV[2])
      );
      if (!(sinAngle > 0)) fail('degenerate sample point at (' + u + ', ' + v + ')');
      minSine = Math.min(minSine, sinAngle);
      vertices.push(point);
      normals.push(normal);
      uv[i].push(point);
    }
  }
  if (!(minSine > 0)) fail('degenerate surface sampling');

  for (i = 0; i < resolution; i++) {
    for (j = 0; j < resolution; j++) {
      var a = i * (resolution + 1) + j + 1;
      var b = (i + 1) * (resolution + 1) + j + 1;
      var c = (i + 1) * (resolution + 1) + j + 2;
      var d = i * (resolution + 1) + j + 2;
      faces.push([a, b, c]);
      faces.push([a, c, d]);
    }
  }

  var lines = ['# faired NURBS surface', '# status ' + result.status +
    ' energy ' + result.energy +
    ' constraintResidual ' + result.constraintResidual +
    ' stationarityResidual ' + result.stationarityResidual];
  for (i = 0; i < vertices.length; i++) {
    lines.push('v ' + vertices[i][0].toFixed(9) + ' ' + vertices[i][1].toFixed(9) + ' ' + vertices[i][2].toFixed(9));
  }
  for (i = 0; i < normals.length; i++) {
    lines.push('vn ' + normals[i][0].toFixed(9) + ' ' + normals[i][1].toFixed(9) + ' ' + normals[i][2].toFixed(9));
  }
  for (i = 0; i < faces.length; i++) {
    lines.push('f ' + faces[i][0] + '//' + faces[i][0] + ' ' +
      faces[i][1] + '//' + faces[i][1] + ' ' +
      faces[i][2] + '//' + faces[i][2]);
  }

  var text = lines.join('\n') + '\n';
  var tmpPath = outputPath + '.tmp';
  fs.writeFileSync(tmpPath, text, 'utf8');
  fs.renameSync(tmpPath, outputPath);

  // Sanity: the file we just wrote is nonempty and has all record types.
  var written = fs.readFileSync(outputPath, 'utf8');
  var counts = { v: 0, vn: 0, f: 0 };
  written.trim().split(/\r?\n/).forEach(function (line) {
    var token = line.trim().split(/\s+/)[0];
    if (counts[token] !== undefined) counts[token]++;
  });
  if (!(counts.v > 0 && counts.vn > 0 && counts.f > 0)) fail('output OBJ is missing geometry');

  process.stdout.write('fairing_obj status=' + result.status +
    ' energy=' + result.energy +
    ' constraintResidual=' + result.constraintResidual +
    ' stationarityResidual=' + result.stationarityResidual +
    ' vertices=' + counts.v + ' normals=' + counts.vn + ' faces=' + counts.f +
    ' path=' + outputPath + '\n');
}

try {
  main();
} catch (e) {
  fail(e && e.stack ? e.stack : String(e));
}
