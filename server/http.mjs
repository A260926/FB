import http from 'node:http';import fs from 'node:fs/promises';import path from 'node:path';import {legacyStore} from './legacy-store.mjs';
export async function createServer({root,staticRoot=new URL('../',import.meta.url).pathname,hooks={}}){
  const legacy=await legacyStore(path.join(root,'legacy'));
  return http.createServer(async(req,res)=>{try{
    const u=new URL(req.url,'http://localhost');
    if(u.pathname==='/upload'){
      const id=u.searchParams.get('resumableIdentifier');if(!id||!/^[-a-zA-Z0-9_]+$/.test(id)){res.writeHead(400).end();return;}
      if(req.method==='GET'){res.writeHead(await legacy.probe(u.searchParams)?200:404).end();return;}
      if(req.method==='POST'){const r=await legacy.receive(u.searchParams,req);res.writeHead(['done','partly_done'].includes(r.status)?200:400,{'content-type':'application/json'}).end(JSON.stringify(r));return;}
    }
    if(u.pathname.startsWith('/download/')){const id=u.pathname.slice(10);if(!/^[-a-zA-Z0-9_]+$/.test(id)){res.writeHead(400).end();return;}legacy.write(id,res);return;}
    const file=path.resolve(staticRoot,'.'+decodeURIComponent(u.pathname==='/'?'/index.html':u.pathname));if(!file.startsWith(path.resolve(staticRoot)+path.sep)){res.writeHead(403).end();return;}
    res.setHeader('content-type',({'.html':'text/html','.js':'text/javascript','.mjs':'text/javascript','.json':'application/json'})[path.extname(file)]||'text/plain');res.end(await fs.readFile(file));
  }catch(e){res.writeHead(500).end(e.message);}});
}
