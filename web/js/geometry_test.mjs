import assert from 'node:assert/strict';
import { buildEdgeGeometry, routePath, segmentDirectionGlyphs, routeSummary } from './geometry.js';

const course = {
  checkpoints: [
    { id: 'S', x: 0, y: 0 },
    { id: 'A', x: 100, y: 0 },
    { id: 'B', x: 100, y: 100 },
    { id: 'F', x: 0, y: 100 },
  ],
  edges: [
    { id: 'E1', from: 'S', to: 'A', length: 10, directions: ['forward'] },
    { id: 'E2', from: 'A', to: 'F', length: 10, directions: ['forward'] },
    { id: 'R1', from: 'F', to: 'A', length: 10, directions: ['reverse'] },
    { id: 'C1', from: 'A', to: 'B', length: 10, directions: ['forward'] },
    { id: 'C2', from: 'A', to: 'B', length: 10, directions: ['forward'] },
  ],
};
const geoms = buildEdgeGeometry(course);
assert.equal(geoms.size, 5);
// Two geometrically coincident segments with different IDs must have distinct
// control points; they are separate resources.
const c1 = geoms.get('C1');
const c2 = geoms.get('C2');
assert.notDeepEqual(c1.ctrl, c2.ctrl);
assert.notEqual(c1.path, c2.path);

const path = routePath([
  { edgeId: 'E1', direction: 'forward' },
  { edgeId: 'E2', direction: 'forward' },
], geoms);
assert.match(path, /^M 0 0 Q/);

const revPath = routePath([{ edgeId: 'R1', direction: 'reverse' }], geoms);
// R1 is declared F(0,100)->A(100,0); using it in reverse traverses A->F.
assert.match(revPath, /^M 100 0/);

assert.equal(segmentDirectionGlyphs({ directions: ['forward'] }), '仅顺向');
assert.equal(segmentDirectionGlyphs({ directions: ['reverse'] }), '仅反向');
assert.equal(segmentDirectionGlyphs({ directions: ['forward', 'reverse'] }), '双向');
assert.equal(segmentDirectionGlyphs({ directions: [] }), '未声明');

assert.equal(routeSummary([
  { edgeId: 'E1', direction: 'forward' },
  { edgeId: 'R1', direction: 'reverse' },
]), 'E1(顺) → R1(反)');

console.log('GEOMETRY_TESTS_OK');
