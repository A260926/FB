import path from 'node:path';import {pathToFileURL} from 'node:url';
let checks=0;const check=(ok,msg)=>{checks++;if(!ok)throw Error(msg||'SSR assertion')};
const {run}=await import(pathToFileURL(path.resolve(process.argv[2])));
const value=await run(check);if(checks<2)throw Error('SSR empty assertions');console.log(JSON.stringify({checks,value}));
