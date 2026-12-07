import {createStore,get,update} from '../vendor/idb-keyval/index.js';
export function createController({account='guest',dbName='inspection-forms',transport=send}){
  const store=createStore(dbName,'state');let active=account;
  return {
    async setAccount(value){active=value;},
    async createDraft(localId,body){const row={localId,body,opId:crypto.randomUUID(),serverId:null,status:'draft'};await update(active,rows=>[...(rows||[]),row],store);return row;},
    async editDraft(localId,body){await update(active,rows=>(rows||[]).map(r=>r.localId===localId?{...r,body}:r),store);},
    async list(){return (await get(active,store))||[];},
    async submit(localId){
      const key=active;const rows=(await get(key,store))||[];const row=rows.find(r=>r.localId===localId);if(!row)throw Error('missing draft');
      const result=await transport({kind:'create',account:key,opId:row.opId,body:row.body});
      await update(key,rs=>rs.map(r=>r.localId===localId?{...r,serverId:result.serverId,status:'submitted'}:r),store);
      return result;
    }
  };
}
async function send(op){const r=await fetch('/api/operations',{method:'POST',body:JSON.stringify(op)});if(!r.ok)throw Error('HTTP '+r.status);return r.json();}
