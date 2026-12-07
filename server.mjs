import {createServer} from 'node:http';
import {readFile,mkdtemp} from 'node:fs/promises';
import {resolve,join,extname} from 'node:path';
import {tmpdir} from 'node:os';
import {fileURLToPath,pathToFileURL} from 'node:url';
import {openRawSession} from './src/raw-session.mjs';
import {makeRepository,makeTodo,runTodo} from './src/git-runner.mjs';
import {saveText} from './src/store.mjs';
const root=fileURLToPath(new URL('.',import.meta.url));
export function createHandler({session,stateDir,run=runTodo}) {
  return async (req,res)=>{
    const json=(status,value)=>{res.writeHead(status,{'content-type':'application/json'});res.end(JSON.stringify(value));};
    try {
      const url=new URL(req.url,'http://localhost');
      if(req.method==='GET'&&url.pathname==='/api/session')return json(200,session.snapshot());
      if(req.method==='POST'&&url.pathname==='/api/text'){let body='';for await(const c of req)body+=c;return json(200,session.replace(JSON.parse(body).text));}
      if(req.method==='POST'&&url.pathname==='/api/save')return json(200,await saveText(stateDir,session.serialize()));
      if(req.method==='POST'&&url.pathname==='/api/run')return json(200,run(session.serialize()));
      const path=url.pathname==='/'?'/public/index.html':url.pathname;
      const file=resolve(root,'.'+path);if(!file.startsWith(root)||!/^\/(public|src|tests|fixtures)\//.test(path))return json(404,{error:'not found'});
      const mime={'.html':'text/html','.mjs':'text/javascript','.css':'text/css','.json':'application/json','.todo':'text/plain'};
      const body=await readFile(file);res.writeHead(200,{'content-type':mime[extname(file)]||'text/plain'});res.end(body);
    } catch(e) {json(400,{error:e.message,code:e.code||'REQUEST_FAILED'});}
  };
}
export async function start({port=0,stateDir}={}) {
  stateDir ||= await mkdtemp(join(tmpdir(),'rebase-workbench-'));
  const repo=join(stateDir,'fixture-repository');const objects=makeRepository(repo);
  const session=openRawSession(makeTodo(objects));
  const server=createServer(createHandler({session,stateDir}));
  await new Promise((ok,fail)=>{server.once('error',fail);server.listen(port,'127.0.0.1',ok);});
  return {server,url:'http://127.0.0.1:'+server.address().port,stateDir,objects};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(resolve(process.argv[1])).href){const s=await start({port:Number(process.env.PORT||8787),stateDir:process.env.STATE_DIR});console.log('Workbench: '+s.url);}
