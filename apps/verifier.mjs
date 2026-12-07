// Benefits service worker: consumes authenticated, reconstructed claims only.
import { importJWK } from '../src/index.ts';
import { sdJWTVerify } from '../src/sdjwt/verify.ts';
process.once('message',async ({presentation,issuerJWK,options})=>{
 try{
  const key=await importJWK(issuerJWK,'ES256');
  const result=await sdJWTVerify(presentation,key,{...options,currentDate:new Date(options.now*1000)});
  process.send({ok:true,payload:result.payload,disclosedPaths:result.disclosedPaths});
 }catch(error){process.send({ok:false,error:error.message})}
 process.disconnect();
});
