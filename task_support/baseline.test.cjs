const {test} = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const sabre = require('./load.cjs');
const opentype = require('../src/__tests__/test-modules/opentype.compat.min.js');
function buffer(name) { const b=fs.readFileSync(path.join(__dirname,name)); return b.buffer.slice(b.byteOffset,b.byteOffset+b.byteLength); }
function config() { let c; new sabre.Parser().load(buffer('sample.ass'),[],x=>c=x); return c; }
test('real ASS parser preserves dialogue fragments and newline identity',()=>{
 const c=config(), e=c.renderer.events; assert.ok(e.length>4);
 const first=e.filter(x=>x.getId()===e[0].getId());assert.ok(first.length>=3);assert.ok(first.some(x=>x.isNewLine()));
 assert.ok(first.every(x=>x.getStart()===1&&x.getEnd()===5));
 assert.equal(first.map(x=>x.getText()).join(''),'ABC');
 console.log('parser normal: split_dialogue=yes shared_interval=1..5 newline=yes');
});
test('real scheduler returns overlap and half-open edge independent of seek order',()=>{
 const c=config(), s=new sabre.SubtitleScheduler();s.setEvents(c.renderer.events);
 const ids=t=>[...new Set(s.getVisibleAtTime(t).map(x=>x.getId()))].sort((a,b)=>a-b);
 assert.equal(ids(2.5).length,3);assert.equal(ids(3).length,3);assert.equal(ids(5).length,0);
 assert.deepEqual(ids(2.5),[0,1,3]);assert.deepEqual(ids(3),[0,2,3]);
 const expected=ids(2.5);ids(4.5);ids(1.2);assert.deepEqual(ids(2.5),expected);
 console.log('scheduler normal: overlap_ids=0,1,3 edge_ids=0,2,3 reverse_query=stable');
});
test('real bundled OpenType font supplies glyph bounds and kerning without DOM',()=>{
 const f=opentype.parse(buffer('../src/__tests__/testfiles/fonts/OpenSans-Regular.ttf'));
 assert.equal(f.names.windows.fontFamily.en,'Open Sans');const gs=f.stringToGlyphs('AV B');assert.equal(gs.length,4);
 assert.ok(gs[0].getBoundingBox().x2>gs[0].getBoundingBox().x1);assert.ok(gs[2].advanceWidth>0);
 const kern=f.getKerningValue(gs[0],gs[1]);assert.ok(Number.isFinite(kern));
 const width=gs.reduce((s,g,i)=>s+g.advanceWidth+(i+1<gs.length?f.getKerningValue(g,gs[i+1]):0),0);assert.ok(width>0);
 console.log('font normal: family=Open Sans glyphs=4 bounds=yes advance=yes');
});
test('upstream karaoke timestamps are anchored to source dialogue start',()=>{
 const c=config();const e=c.renderer.events.filter(x=>x.getId()===2&&x.getText().length>0);
 assert.equal(e.length,2);assert.equal(e[0].getOverrides().getKaraokeStart(),3);assert.equal(e[0].getOverrides().getKaraokeEnd(),3.5);assert.equal(e[1].getOverrides().getKaraokeEnd(),4);
 console.log('karaoke normal: first=3..3.5 second_end=4');
});
