import assert from 'node:assert/strict';
export default ({Y})=>{
 for(const v of [1,2]) {
  const encode=v===1?Y.encodeStateAsUpdate:Y.encodeStateAsUpdateV2;
  const apply=v===1?Y.applyUpdate:Y.applyUpdateV2;
  const a=new Y.Doc(),b=new Y.Doc();a.clientID=101;b.clientID=202;
  const ma=a.getMap('props'),mb=b.getMap('props');
  ma.set('label','base');apply(b,encode(a));
  assert.equal(mb.get('label'),'base');assert.equal(mb.size,1);
  ma.set('label','left');mb.set('label','right');
  const ua=encode(a),ub=encode(b);apply(a,ub);apply(b,ua);
  assert.equal(ma.get('label'),mb.get('label'));assert.equal(ma.get('label'),'right');
  assert.equal([...ma.values()].length,1);assert.equal(ma.size,1);
  let events=0;ma.observe(()=>events++);apply(a,ub);assert.equal(events,0);
  const c=new Y.Doc();apply(c,encode(a));assert.equal(c.getMap('props').get('label'),'right');
  assert.equal(c.gc,true);
  ma.set('count',7);ma.set('count',9);assert.equal(ma.get('count'),9);
  apply(c,encode(a,Y.encodeStateVector(c)));assert.equal(c.getMap('props').get('count'),9);
  console.log('V'+v+' concurrent label=right visibleCandidates=1 duplicateEvents=0 gc=true count=9');
  a.destroy();b.destroy();c.destroy();
 }
 assert.equal(typeof Y.MultiValueMap,'undefined');
 console.log('MultiValueMap=absent');console.log('BASELINE_PASS');
};
