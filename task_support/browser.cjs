const fs=require('node:fs'),path=require('node:path'),cp=require('node:child_process');
module.exports=async function runBrowser(file,groups,marker){
 require('./build.cjs').build();
 const root=path.resolve(__dirname,'..'),dest=path.join(root,'.task-build');
 const script=fs.readFileSync(path.join(root,file),'utf8').replace(/<\/script/gi,'<\\/script');
 const tail=`const result=document.getElementById('result');const groups=new Set();let checks=0;
 const check=(group,condition,message)=>{if(!condition)throw Error(message);checks++;groups.add(group);};
 (async()=>{try{if(typeof runLinkedSplitTests!=='function')throw Error('missing runLinkedSplitTests');
 await runLinkedSplitTests(L,check);for(const g of ${JSON.stringify(groups)})if(!groups.has(g))throw Error('missing checks '+g);
 result.setAttribute('data-status','passed');result.setAttribute('data-checks',String(checks));result.textContent=${JSON.stringify(marker)}+' '+checks;
 }catch(e){result.setAttribute('data-status','failed');result.textContent=e.stack||String(e);}})();`;
 const css=['packages/widgets/style/widget.css','packages/widgets/style/splitpanel.css','packages/dragdrop/style/index.css'].map(p=>'<link rel="stylesheet" href="../'+p+'">').join('');
 const body=file==='task_support/browser-baseline.js'
  ? fs.readFileSync(path.join(root,'demo.html'),'utf8').replaceAll('href="packages/','href="../packages/').replace('src=".task-build/lumino.js"','src="lumino.js"')
  : '<!doctype html><meta charset="utf-8">'+css+'<script src="lumino.js"></script>';
 fs.writeFileSync(path.join(dest,'browser.html'),body+'<pre id="result" data-status="pending"></pre><script>'+script+'</script><script>'+tail+'</script>');
 const candidates=[process.env.CHROME_BIN,'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome','/usr/bin/chromium','/usr/bin/chromium-browser','/usr/bin/google-chrome'].filter(Boolean);
 const chrome=candidates.find(p=>fs.existsSync(p));if(!chrome)throw Error('Set CHROME_BIN to a Chrome/Chromium executable');
 const outputFile=path.join(dest,'browser.stdout'),errorFile=path.join(dest,'browser.stderr');
 const out=fs.openSync(outputFile,'w'),err=fs.openSync(errorFile,'w');
 const args=['--headless','--single-process','--no-zygote','--disable-gpu','--no-first-run','--no-default-browser-check','--allow-file-access-from-files','--enable-logging=stderr',
 '--user-data-dir='+fs.mkdtempSync(path.join(dest,'chrome-profile-')),'--timeout=10000','--virtual-time-budget=5000','--dump-dom','file://'+path.join(dest,'browser.html')];
 const r=await new Promise((resolve,reject)=>{const child=cp.spawn(chrome,args,{stdio:['ignore',out,err]});
 fs.writeFileSync(path.join(dest,'browser.pid'),String(child.pid));
 let completedDump=false,shutdownTimer;
 const timer=setTimeout(()=>child.kill('SIGKILL'),25000);
 const poll=setInterval(()=>{const text=fs.readFileSync(outputFile,'utf8');
  if(!completedDump&&/<pre id="result" data-status="(?:passed|failed)"/.test(text)&&text.includes('</html>')){
   completedDump=true;
   child.kill('SIGTERM');shutdownTimer=setTimeout(()=>child.kill('SIGKILL'),500);
  }
 },50);
 const clear=()=>{clearTimeout(timer);clearInterval(poll);clearTimeout(shutdownTimer);};
 child.on('error',e=>{clear();reject(e);});
 child.on('exit',(status,signal)=>{clear();resolve({status,signal,completedDump});});});
 fs.closeSync(out);fs.closeSync(err);r.stdout=fs.readFileSync(outputFile,'utf8');
 fs.writeFileSync(path.join(dest,'browser-lifecycle.json'),JSON.stringify({status:r.status,signal:r.signal,completedDump:r.completedDump},null,2));
 if(r.status!==0&&!r.completedDump)throw Error('browser failed before a complete DOM result '+(r.signal||r.status));
 const m=(r.stdout||'').match(/<pre id="result" data-status="passed" data-checks="([1-9][0-9]*)">([^<]*)<\/pre>/);
 if(!m)throw Error('browser contract failed; inspect .task-build/browser.stdout');
 console.log(m[2]);
};
