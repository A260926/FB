import {resourceServer} from './server.mjs';
import {createInterface} from 'node:readline';
import {spawnSync} from 'node:child_process';
const b=spawnSync(process.execPath,['support/build.cjs'],{stdio:'inherit'});if(b.status)process.exit(b.status);
const env={release:'v1',offline:false,requests:[],held:new Map(),hold:false};const server=resourceServer(env);server.listen(0,'127.0.0.1',()=>console.log('Open twice: http://127.0.0.1:'+server.address().port+'\nType v1 or v2 to deploy; offline or online to change resource responses.'));
createInterface({input:process.stdin}).on('line',line=>{if(['v1','v2'].includes(line))env.release=line;if(['offline','online'].includes(line))env.offline=line==='offline';console.log({release:env.release,offline:env.offline});});
