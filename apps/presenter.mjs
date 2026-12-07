// Wallet worker: uses the new library API, without implementing presentation logic.
import { importJWK } from '../src/index.ts';
import { presentSDJWT } from '../src/sdjwt/present.ts';
process.once('message',async ({issuance,paths,issuerJWK,holderJWK,options})=>{
 try{
  const issuerKey=await importJWK(issuerJWK,'ES256');
  const holderKey=await importJWK(holderJWK,'ES256');
  const presentation=await presentSDJWT(issuance,paths,issuerKey,{...options,holderKey,currentDate:new Date(options.now*1000)});
  process.send({ok:true,presentation});
 }catch(error){process.send({ok:false,error:error.message})}
 process.disconnect();
});
