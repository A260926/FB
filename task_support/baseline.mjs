import assert from 'node:assert/strict';
import potpack from '../index.js';
const boxes = [{w:6,h:2},{w:2,h:4},{w:3,h:3}];
const {w,h} = potpack(boxes);
for (const [i,a] of boxes.entries()) {
    assert(a.x >= 0 && a.y >= 0 && a.x+a.w <= w && a.y+a.h <= h);
    for (const b of boxes.slice(i+1)) {
        assert(a.x+a.w<=b.x || b.x+b.w<=a.x || a.y+a.h<=b.y || b.y+b.h<=a.y);
    }
}
console.log('BASELINE boxes=3 packed=3 nonoverlap=1');
