import { importJWK,jwtVerify } from '../src/index.ts';
process.once('message',async ({jwt,issuerJWK,issuer,now})=>{
 try{
  const key=await importJWK(issuerJWK,'ES256');
  const {payload,protectedHeader}=await jwtVerify(jwt,key,{issuer,algorithms:['ES256'],currentDate:new Date(now*1000)});
  process.send({ok:true,payload,protectedHeader});
 }catch(error){process.send({ok:false,error:error.message})}
 process.disconnect();
});
