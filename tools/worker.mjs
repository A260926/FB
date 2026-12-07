import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {build} from './build.mjs';
import {serve} from './server.mjs';
import {openBrowser} from './browser.mjs';
import {baseline,target} from './consumer.mjs';
import {runGroups,requireCaseFile} from './cases.mjs';
import {localBaseline} from './local-baseline.mjs';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const mode=process.argv[2];
let server,page;
try{
  if(!['baseline','browser-baseline','target'].includes(mode))throw Error('Mode must be baseline, browser-baseline or target');
  fs.rmSync(path.join(root,'output'),{recursive:true,force:true});
  fs.rmSync(path.join(root,'reports'),{recursive:true,force:true});
  const modules=build();
  let result;
  if(mode==='baseline')result={mode,modules,baseline:localBaseline(root)};
  else {
    if(mode==='target')requireCaseFile(path.join(root,'tests/affine.mjs'));
    server=await serve();page=await openBrowser();await page.goto(server.origin+'/examples/review.html');
    if(mode==='browser-baseline')result={mode,modules,baseline:await baseline(page)};
    else {
    const cases=await runGroups(path.join(root,'tests/affine.mjs'),page);
    // New tests are followed by a separate, freshly mounted production consumer.
    const observations=await target(page);
    result={mode,modules,cases,observations};
    }
  }
  fs.mkdirSync(path.join(root,'reports'),{recursive:true});
  fs.writeFileSync(path.join(root,'reports',mode+'.json'),JSON.stringify(result,null,2)+'\n');
  console.log(JSON.stringify(result));
  process.send?.({complete:true,mode});
}catch(e){console.error(e.stack||e);process.exitCode=1;}
finally{if(page)await page.close();if(server)await server.close();}
