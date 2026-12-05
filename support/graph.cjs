const {EventEmitter}=require('node:events');
const {load}=require('./load.cjs');
const ClusterEngine=load('lib/network/modules/Clustering.js').default;
const NodesHandler=load('lib/network/modules/NodesHandler.js').default;
const EdgesHandler=load('lib/network/modules/EdgesHandler.js').default;
const {Groups}=load('lib/network/modules/Groups.js');
function createGraph(nodes,edges){
 const emitter=new EventEmitter(),body={nodes:{},edges:{},nodeIndices:[],edgeIndices:[],data:{nodes:null,edges:null},functions:{},emitter,view:{scale:1}};
 const groups=new Groups();const images={load(){throw Error('Image fixtures are not used');}};
 const nh=new NodesHandler(body,images,groups,{positionInitially(){}}),eh=new EdgesHandler(body,images,groups);
 const clustering=new ClusterEngine(body);
 // These are the same production refresh steps used by Network's _dataChanged path.
 emitter.on('_dataChanged',()=>{eh._updateState();clustering._updateState();});
 nh.setData(nodes,true);eh.setData(edges,true);
 return {body,clustering,nodesHandler:nh,edgesHandler:eh,
  cluster(id,members){clustering.cluster({joinCondition:n=>members.includes(n.id),clusterNodeProperties:{id,allowSingleNodeCluster:true},clusterEdgeProperties:{smooth:false}});},
  visibleEdges(){return Object.values(body.edges).filter(e=>!clustering._isClusteredEdge(e.id)&&!e.options.hidden);}
 };
}
function fixture(){
 const nodes=['a','b','keepA','c','d','keepB','outside'].map((id,i)=>({id,x:i*20,y:i*10,label:id}));
 const edges=[{id:'ab',from:'a',to:'b',physics:true},{id:'ac',from:'a',to:'c',physics:false},{id:'ao',from:'a',to:'outside',physics:true},{id:'bc',from:'b',to:'c',physics:true},{id:'cd',from:'c',to:'d',physics:true},{id:'loop',from:'a',to:'a',physics:false}].map(e=>({...e,smooth:false}));
 return createGraph(nodes,edges);
}
module.exports={createGraph,fixture,load};
