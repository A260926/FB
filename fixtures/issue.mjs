// Signs one normal, precomputed fixture. This is not a general SD-JWT issuer.
import { readFile } from 'node:fs/promises';
import { SignJWT, generateKeyPair, exportJWK } from '../src/index.ts';
export const now=1790000060;
export const issuer='urn:local:issuer';
export const audience='urn:local:benefits-verifier';
export const nonce='local-appointment-01';
export async function issueFixture(){
 const payload=JSON.parse(await readFile(new URL('./issuer-payload.json',import.meta.url),'utf8'));
 const disclosures=JSON.parse(await readFile(new URL('./disclosures.json',import.meta.url),'utf8'));
 const issuerPair=await generateKeyPair('ES256',{extractable:true});
 const holderPair=await generateKeyPair('ES256',{extractable:true});
 payload.cnf={jwk:await exportJWK(holderPair.publicKey)};
 const jwt=await new SignJWT(payload).setProtectedHeader({alg:'ES256',typ:'sd+jwt'}).sign(issuerPair.privateKey);
 return {jwt,issuance:[jwt,...disclosures,''].join('~'),disclosures,payload,
  issuerPublicJWK:await exportJWK(issuerPair.publicKey),
  holderPrivateJWK:await exportJWK(holderPair.privateKey)};
}
