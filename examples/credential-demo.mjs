import assert from 'node:assert/strict';
import { writeFile } from 'node:fs/promises';
import { issueFixture,issuer,audience,nonce,now } from '../fixtures/issue.mjs';
import { worker } from '../scripts/worker.mjs';
const f=await issueFixture();
const options={issuer,audience,nonce,now,maxKeyBindingAge:60};
const p=await worker('../apps/presenter.mjs',{issuance:f.issuance,paths:['/address/city'],issuerJWK:f.issuerPublicJWK,holderJWK:f.holderPrivateJWK,options});
const v=await worker('../apps/verifier.mjs',{presentation:p.presentation,issuerJWK:f.issuerPublicJWK,options});
assert.deepEqual(v.payload.address,{country:'JP',city:'Tokyo'});
assert.equal(Object.hasOwn(v.payload,'family_name'),false);
assert.deepEqual(v.payload.roles,['member']);
assert.deepEqual(v.disclosedPaths,['/address','/address/city']);
// Check the wire subset independently from the reconstructed result.
assert.deepEqual(p.presentation.split('~').slice(1,-1),[f.disclosures[0],f.disclosures[2]]);
assert.equal(p.presentation.split('~').at(-1).split('.').length,3);
const wrong=await worker('../apps/verifier.mjs',{presentation:p.presentation,issuerJWK:f.issuerPublicJWK,options:{...options,nonce:'different-local-appointment'}}).then(()=>false,()=>true);
assert.equal(wrong,true);
await writeFile(new URL('../reports/demo.json',import.meta.url),JSON.stringify({address:v.payload.address,roles:v.payload.roles,disclosedPaths:v.disclosedPaths,disclosureCount:2,wrongNonceRejected:wrong})+'\n');
console.log('CREDENTIAL_DEMO_OK minimum_disclosures=2 holder_binding=verified wrong_nonce=rejected processes=2');
