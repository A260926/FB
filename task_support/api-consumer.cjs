const assert=require('node:assert/strict');
const {load,cpuRenderer}=require('./load.cjs');const c=load(true),r=cpuRenderer(c);
assert.equal(typeof c.RD.OcclusionCuller,'function','MISSING_API RD.OcclusionCuller');
const q=new c.RD.OcclusionCuller(r,{maxQueries:2});r.occlusion_culler=q;
q.setView('empty',0);r.render(new c.RD.Scene(),new c.RD.Camera());
const s=q.getStats('empty');assert.equal(s.pending,0);assert.equal(s.issued,0);assert.equal(s.hidden,0);
q.releaseView('empty');q.releaseView('empty');q.dispose();q.dispose();
console.log('API_CONSUMER_OK');
