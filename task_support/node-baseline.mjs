import {css,glob,keyframes,extractCss} from '../src/index.js';import * as api from '../src/index.js';
import assert from 'node:assert/strict';
const a={data:''},b={data:''};
let ca=css.call({target:a},{color:'red'}),cb=css.call({target:b},{color:'red'});
assert.equal(ca,cb);assert.ok(a.data.includes('color:red'));assert.equal(a.data,b.data);
css.call({target:a},{color:'red'});assert.equal((a.data.match(/color:red/g)||[]).length,1);
let animation=keyframes.call({target:a}, {from:{opacity:0},to:{opacity:1}});
// Bound keyframes ignores call-this by design; verify its actual global SSR entry.
let globalCSS=extractCss();assert.ok(globalCSS.includes('@keyframes'));
let text=extractCss(a);assert.ok(text.includes(ca));assert.equal(a.data,'');assert.ok(b.data.includes(cb));
assert.equal(typeof api.createStyleSession,'undefined');
console.log('PASS existing SSR css/target/hash/dedup/keyframes/extract');
console.log('GAP no createStyleSession, no declared layer order or hydration snapshot');
console.log('LIMIT browser launch denied; no computed-style observation');
