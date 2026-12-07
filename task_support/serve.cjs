// MIT. Serve current production sources and examples; no bundle or online tooling.
const fs=require('node:fs'),path=require('node:path'),http=require('node:http'),vm=require('node:vm');
const root=path.resolve(__dirname,'..');
http.createServer((req,res)=>{
 try{
  const url=decodeURIComponent(req.url.split('?')[0]);
  if(url==='/task_support/knockout.js'){
   let refs;vm.runInNewContext(fs.readFileSync(path.join(root,'build/fragments/source-references.js'),'utf8'),{knockoutDebugCallback:x=>refs=x});
   const files=['build/fragments/extern-pre.js','build/fragments/amd-pre.js',...refs,'build/fragments/amd-post.js','build/fragments/extern-post.js'];
   res.setHeader('Content-Type','text/javascript');res.end('var DEBUG=true;\n'+files.map(x=>fs.readFileSync(path.join(root,x),'utf8')).join('\n'));return;
  }
  let file=path.resolve(root,'.'+url);
  if(!file.startsWith(root+path.sep)){res.writeHead(403);res.end();return;}
  if(!path.extname(file)&&fs.statSync(file+'.js',{throwIfNoEntry:false})?.isFile())file+='.js';
  if(!fs.statSync(file,{throwIfNoEntry:false})?.isFile()){res.writeHead(404);res.end('missing');return;}
  res.setHeader('Content-Type',file.endsWith('.js')?'text/javascript':file.endsWith('.css')?'text/css':file.endsWith('.html')?'text/html; charset=utf-8':'text/plain; charset=utf-8');
  res.end(fs.readFileSync(file));
 }catch(e){res.writeHead(500);res.end(String(e));}
}).listen(Number(process.argv[2]||8123),'127.0.0.1',function(){console.log('Examples: http://127.0.0.1:'+this.address().port+'/examples/');});
