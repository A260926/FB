// Current production behavior only; no implementation of requested layout.
const assert = require('node:assert/strict');
const { EventEmitter } = require('node:events');
const { WaveformSegments, SegmentShape } = require('../.baseline-support/production.cjs');
const p = new EventEmitter();
p.options = {segmentOptions:{waveformColor:'#008800',overlayBorderColor:'#000000',markers:true,overlay:false}};
p.segments = new WaveformSegments(p);
const a = p.segments.add({id:'a',startTime:1,endTime:3,editable:true});
const b = p.segments.add({id:'b',startTime:2,endTime:4,editable:true});
const c = p.segments.add({id:'c',startTime:3,endTime:5,editable:true});
assert.deepEqual(p.segments.getSegmentsAtTime(2.5).map(s=>s.id),['a','b']);
assert.deepEqual(p.segments.getSegmentsAtTime(3).map(s=>s.id),['b','c']);
let updated;p.once('segments.update',s=>updated=s);b.update({labelText:'speaker B'});
assert.equal(updated,b);assert.equal(b.labelText,'speaker B');
const history=[];
for(const name of ['segments.dragstart','segments.dragged','segments.dragend']) p.on(name,e=>history.push([name,e.segment.id]));
let x=100;
// Only drawing/device interfaces are replaced; edit logic is production.
const view={getSegmentDragMode:()=> 'overlap',pixelsToTime:n=>n/100,timeToPixelOffset:t=>t*100,getMinSegmentDragWidth:()=>10};
const shape=Object.create(SegmentShape.prototype);
Object.assign(shape,{_segment:a,_peaks:p,_view:view,_overlay:{getX:()=>x,setX:v=>{x=v;},getWidth:()=>200}});
shape._onSegmentDragStart({evt:{}});x=150;shape._onSegmentDragMove({evt:{}});shape._onSegmentDragEnd({evt:{}});
assert.equal(a.startTime,1.5);assert.equal(a.endTime,3.5);assert.equal(b.startTime,2);
assert.deepEqual(history,[['segments.dragstart','a'],['segments.dragged','a'],['segments.dragend','a']]);
p.segments.removeById('b');assert.equal(p.segments.getSegment('b'),undefined);
p.segments.removeAll();assert.equal(p.segments.getSegments().length,0);
console.log('CURRENT_SEGMENTS_OK half_open=1 identity=1 overlap_drag=1 remove=1');
