import {createServer} from 'node:http';
import {readFileSync} from 'node:fs';
export function resourceServer(env){
 const server=createServer((req,res)=>{const url=new URL(req.url,'http://local');env.requests.push({url:req.url,release:req.headers['x-app-release']||env.release});res.setHeader('Cache-Control','no-store');
 if(['/app.js','/runtime.js'].includes(url.pathname)){if(env.offline){res.writeHead(503);res.end('offline');return;}const release=req.headers['x-app-release']||env.release;const body=JSON.stringify({release,url:url.pathname});const send=()=>{res.setHeader('Content-Type','application/javascript');res.end(body);};if(env.hold&&url.pathname==='/runtime.js'){env.held.set(release,send);}else send();return;}
 const files={'/':'demo/index.html','/worker.js':'demo/worker.js','/toolbox.bundle.js':'demo/toolbox.bundle.js'};if(!files[url.pathname]){res.writeHead(404);res.end();return;}res.setHeader('Content-Type',url.pathname==='/'?'text/html':'application/javascript');let body=readFileSync(files[url.pathname]);if(url.pathname==='/worker.js')body='self.DEPLOYED_RELEASE='+JSON.stringify(env.release)+';\n'+body;res.end(body);});
 return server;
}
