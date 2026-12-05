const assert=require('node:assert/strict');const {fixture}=require('./graph.cjs');
function direct(c,id){return c.getNodesInCluster(id).slice().sort();}
function run(){
 const g=fixture(),{body,clustering:c}=g;
 assert.equal(typeof c.moveToCluster,'function','production ClusterEngine.moveToCluster must exist');
 const baseNodes={...body.nodes},baseEdges={...body.edges};
 g.cluster('A',['a','b','keepA']);g.cluster('B',['c','d','keepB']);g.cluster('Outer',['A','B']);
 const clusters={A:body.nodes.A,B:body.nodes.B,Outer:body.nodes.Outer};
 let notifications=0;const observer=()=>{notifications++;assert.deepEqual(c.findNode('a'),['Outer','B','a']);};body.emitter.on('_dataChanged',observer);
 c.moveToCluster('a','B');assert.equal(notifications,1);
 assert.deepEqual(c.findNode('a'),['Outer','B','a']);assert.deepEqual(direct(c,'A'),['b','keepA']);assert.deepEqual(direct(c,'B'),['a','c','d','keepB']);
 for(const [id,node] of Object.entries(baseNodes))assert.equal(body.nodes[id],node);
 for(const [id,edge] of Object.entries(baseEdges)){assert.equal(body.edges[id],edge);assert.equal(edge.fromId,body.data.edges.get(id).from);assert.equal(edge.toId,body.data.edges.get(id).to);}
 for(const [id,node] of Object.entries(clusters))assert.equal(body.nodes[id],node);
 c.moveToCluster('a','B');assert.equal(notifications,1,'same direct parent is a no-op');
 assert.throws(()=>c.moveToCluster('Outer','B'));assert.equal(notifications,1);
 body.emitter.removeListener('_dataChanged',observer);
 c.openCluster('Outer');assert.deepEqual(c.findNode('a'),['B','a']);
 const visible=g.visibleEdges();const seen=[];
 for(const edge of visible){
  const ids=c.getBaseEdges(edge.id);assert.ok(ids.length>0);
  for(const id of ids){seen.push(id);const base=baseEdges[id];assert.ok(base);const from=c.findNode(base.fromId)[0],to=c.findNode(base.toId)[0];assert.notEqual(from,to);assert.deepEqual([edge.fromId,edge.toId].sort(),[from,to].sort());}
 }
 assert.deepEqual(seen.sort(),['ab','ao','bc']);
 c.openCluster('A');c.openCluster('B');assert.equal(Object.keys(body.nodes).length,7);assert.equal(Object.keys(body.edges).length,6);assert.equal(body.edges.ac.options.physics,false);
 for(const [id,edge] of Object.entries(baseEdges))assert.equal(body.edges[id],edge);
 const h=fixture();h.cluster('A',['a','b','keepA']);h.cluster('B',['c','d','keepB']);h.cluster('Outer',['A','B']);const A=h.body.nodes.A;
 h.clustering.moveToCluster('A','B');assert.deepEqual(h.clustering.findNode('b'),['Outer','B','A','b']);assert.equal(h.body.nodes.A,A);
 h.clustering.openCluster('A');assert.deepEqual(h.clustering.findNode('b'),['Outer','B','b']);
 h.clustering.openCluster('Outer');h.clustering.openCluster('B');assert.equal(Object.keys(h.body.nodes).length,7);assert.equal(Object.keys(h.body.edges).length,6);
 return {movedLeaf:'a',movedSubcluster:'A',restoredNodes:7,restoredEdges:6,visibleBaseEdges:['ab','ao','bc']};
}
if(require.main===module)console.log(JSON.stringify(run()));module.exports={run};
