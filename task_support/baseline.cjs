const assert=require('node:assert/strict');
const verb=require('./load-verb.cjs');
const E=verb.eval.Eval,T=verb.eval.Tess;
const s=new verb.core.NurbsSurfaceData(1,2,[0,0,1,1],[0,0,0,1,1,1],
 [[[1,1,0,1],[1,1,1,1],[2,0,2,2]],[[-1,1,0,1],[-1,1,1,1],[-2,0,2,2]]]);
const close=(a,b,e=1e-10)=>assert(Math.abs(a-b)<e,`${a} != ${b}`);
let d=E.rationalSurfaceDerivatives(s,0,0,2);
assert.deepEqual(d[0][0],[1,1,0]);assert.deepEqual(d[1][0],[-2,0,0]);assert.deepEqual(d[0][1],[0,0,2]);assert.deepEqual(d[0][2],[0,-4,0]);
const naive=T.rationalSurfaceNaive(s,8,12);assert.equal(naive.faces.length,192);assert.equal(naive.points.length,117);
const opt=new verb.eval.AdaptiveRefinementOptions();opt.normTol=.005;opt.minDepth=1;opt.maxDepth=6;
const adaptive=T.rationalSurfaceAdaptive(s,opt);assert(adaptive.faces.length>8);assert.equal(adaptive.normals.length,adaptive.points.length);
for(const p of adaptive.points){for(const x of p)assert(Number.isFinite(x));assert(p[1]>=-1e-10&&p[2]>=-1e-10);}
for(const n of adaptive.normals){assert(n.every(Number.isFinite));close(Math.hypot(...n),1,1e-10);}
// Check quotient-rule jets against an independent difference of production points.
const uv=[.37,.61],h=1e-5;d=E.rationalSurfaceDerivatives(s,...uv,2);let err=0;
for(let axis=0;axis<2;axis++){let a=uv.slice(),b=uv.slice();a[axis]+=h;b[axis]-=h;let pa=E.rationalSurfacePoint(s,...a),pb=E.rationalSurfacePoint(s,...b);for(let k=0;k<3;k++){let r=(pa[k]-pb[k])/(2*h),z=d[axis?0:1][axis?1:0][k];err=Math.max(err,Math.abs(r-z));close(r,z,2e-8);}}
console.log(`BASELINE naive_faces=${naive.faces.length} adaptive_faces=${adaptive.faces.length} jet_error=${err.toExponential(6)} finite=1`);
