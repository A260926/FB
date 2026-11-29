import assert from 'node:assert/strict';
import resample from '../src/projection/resample.js';
const points = [];
const stream = resample((lon, lat) => [lon, lat], 0.0001)({
  lineStart() {}, lineEnd() {}, point(x,y) { points.push([x,y]); }
});
stream.lineStart();
stream.point(-1, 0.65);
stream.point(1, 0.65);
stream.lineEnd();
assert(points.length > 4);
const lat = Math.max(...points.map(p => p[1]));
assert(lat > 0.8);
console.log(`sphere resampled_vertices=${points.length} maximum_latitude=${lat.toFixed(4)}`);
