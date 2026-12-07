import http from 'node:http';import fs from 'node:fs/promises';import {readFileSync} from 'node:fs';import path from 'node:path';
export function createServer({root=new URL('../',import.meta.url).pathname,onOperation=async()=>{}}={}){
  const fixtures=JSON.parse(readFileSync(new URL('../fixtures/forms.json',import.meta.url),'utf8'));
  const forms=new Map(Object.entries(fixtures).flatMap(([a,rs])=>rs.map(r=>[JSON.stringify([a,r.serverId]),r]))),receipts=new Map();let seq=10;
  return http.createServer(async(req,res)=>{try{
    const u=new URL(req.url,'http://localhost');
    if(u.pathname==='/api/operations'&&req.method==='POST'){
      let text='';for await(const c of req)text+=c;const op=JSON.parse(text);
      if(!['alice','bob'].includes(op.account)){res.writeHead(401).end();return;}
      const key=JSON.stringify([op.account,op.opId]);await onOperation(op);let answer=receipts.get(key);
      if(!answer){if(op.kind==='create'){answer={serverId:'form-'+(++seq),revision:1};forms.set(JSON.stringify([op.account,answer.serverId]),{...answer,body:op.body});}
        else if(op.kind==='patch'){const old=forms.get(JSON.stringify([op.account,op.serverId]));if(!old){res.writeHead(404).end();return;}answer={serverId:old.serverId,revision:old.revision+1};forms.set(JSON.stringify([op.account,old.serverId]),{...answer,body:op.body});}
        else{res.writeHead(400).end();return;}receipts.set(key,answer);}
      res.setHeader('content-type','application/json');res.end(JSON.stringify(answer));return;
    }
    if(u.pathname==='/api/forms'){res.setHeader('content-type','application/json');res.end(JSON.stringify([...forms.entries()].filter(([k])=>JSON.parse(k)[0]===u.searchParams.get('account')).map(([,v])=>v)));return;}
    const name=path.resolve(root,'.'+decodeURIComponent(u.pathname==='/'?'/index.html':u.pathname));if(!name.startsWith(path.resolve(root)+path.sep)){res.writeHead(403).end();return;}
    res.setHeader('content-type',({'.html':'text/html','.js':'text/javascript','.mjs':'text/javascript','.json':'application/json'})[path.extname(name)]||'text/plain');res.end(await fs.readFile(name));
  }catch(e){res.writeHead(500).end(e.message);}});
}
