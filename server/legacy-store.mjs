import legacyFactory from '../vendor/resumable-node.cjs';import fs from 'node:fs/promises';import path from 'node:path';import crypto from 'node:crypto';
export async function legacyStore(root){
  await fs.mkdir(root,{recursive:true});const old=legacyFactory.call({},root);
  return {
    async receive(query,request){
      const file=path.join(root,'incoming-'+crypto.randomUUID());let size=0;
      const handle=await fs.open(file,'wx');try{for await(const chunk of request){size+=chunk.length;if(size>1024*1024)throw Error('chunk too large');await handle.write(chunk);}}finally{await handle.close();}
      return new Promise(resolve=>old.post({body:Object.fromEntries(query),files:{file:{path:file,size}}},(status,filename,original,identifier)=>resolve({status,identifier})));
    },
    probe(query){return new Promise(resolve=>old.get({param:(k,d)=>query.get(k)||d},status=>resolve(status==='found')));},
    write(id,response){old.write(id,response);}
  };
}
