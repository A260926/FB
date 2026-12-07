const {createStore,networkStatusChanged,flush,deferred}=require('./store.cjs');
function reducer(state={visible:[],rolledBack:[],committed:[]},a){
  if(a.type==='EDIT')return {...state,visible:[...state.visible,a.key]};
  if(a.type==='COMMIT')return {...state,committed:[...state.committed,a.key]};
  if(a.type==='ROLLBACK')return {...state,visible:state.visible.filter(k=>k!==a.key),rolledBack:[...state.rolledBack,a.key]};
  return state;
}
const edit=(key,dependsOn=[])=>({type:'EDIT',key,meta:{offline:{effect:{key},dependsOn,commit:{type:'COMMIT',key},rollback:{type:'ROLLBACK',key}}}});
module.exports={
 async optimistic_commit(c){
  const pending=deferred(),calls=[];
  const s=createStore(reducer,job=>{calls.push(job.key);return pending.promise;});
  const result=s.dispatch(edit('A'));
  c.deepEqual(s.getState().visible,['A']);c.equal(s.getState().offline.lastTransaction,1);c.equal(calls.length,0);
  s.dispatch(networkStatusChanged(true));c.deepEqual(calls,['A']);c.equal(s.getState().offline.busy,true);
  pending.resolve('ack');c.equal(await result,'ack');await flush();
  c.deepEqual(s.getState().committed,['A']);c.equal(s.getState().offline.outbox.length,0);c.equal(s.getState().offline.busy,false);
 },
 async permanent_failure(c){
  const failed=deferred(),error=new Error('transport rejected');
  const s=createStore(reducer,()=>failed.promise);
  const result=s.dispatch(edit('F')).catch(e=>e);
  s.dispatch(networkStatusChanged(true));failed.reject(error);
  c.equal(await result,error);await flush();c.deepEqual(s.getState().rolledBack,['F']);c.deepEqual(s.getState().visible,[]);c.equal(s.getState().offline.outbox.length,0);
 },
 async dependency_gap(c){
  const calls=[],error=new Error('A failed');
  const s=createStore(reducer,job=>{calls.push(job.key);return job.key==='A'?Promise.reject(error):Promise.resolve(job.key);});
  const a=s.dispatch(edit('A')).catch(e=>e);const b=s.dispatch(edit('B',[1]));const d=s.dispatch(edit('D'));
  c.deepEqual(s.getState().visible,['A','B','D']);c.deepEqual(s.getState().offline.outbox[1].meta.offline.dependsOn,[1]);
  s.dispatch(networkStatusChanged(true));c.equal(await a,error);c.equal(await b,'B');c.equal(await d,'D');await flush();
  c.deepEqual(calls,['A','B','D']);c.deepEqual(s.getState().rolledBack,['A']);c.deepEqual(s.getState().visible,['B','D']);
  console.log('CURRENT_GAP dependent B still sent and retained after A fails');
 }
};
