const {enhanceReducer} = require('../.task-build/updater');
const {createOfflineMiddleware} = require('../.task-build/middleware');
const queue = require('../.task-build/defaults/queue').default;
const lens = require('../.task-build/defaults/offlineStateLens').default;
const tracker = require('../.task-build/offlineActionTracker').default.withPromises;
const {networkStatusChanged} = require('../.task-build/actions');
function createStore(reducer, effect) {
  const config = {queue,offlineStateLens:lens,offlineActionTracker:tracker,effect,
    discard:()=>true,retry:()=>null,defaultCommit:{type:'COMMIT'},defaultRollback:{type:'ROLLBACK'}};
  const reduce=enhanceReducer(reducer,config);
  let state=reduce(undefined,{type:'INIT'});
  const observers=[];
  const store={getState:()=>state,subscribe(fn){observers.push(fn);return ()=>observers.splice(observers.indexOf(fn),1);}};
  store.dispatch=createOfflineMiddleware(config)(store)(action=>{
    state=reduce(state,action);for(const fn of [...observers])fn();return action;
  });
  return store;
}
const flush=async()=>{for(let i=0;i<20;i++) await new Promise(resolve=>setImmediate(resolve));};
const deferred=()=>{let resolve,reject;const promise=new Promise((a,b)=>{resolve=a;reject=b;});return {promise,resolve,reject};};
module.exports={createStore,networkStatusChanged,flush,deferred};
