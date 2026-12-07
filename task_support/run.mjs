import {readFileSync,writeFileSync,mkdirSync,mkdtempSync,rmSync,existsSync} from 'node:fs';
import {spawnSync} from 'node:child_process';
import {tmpdir} from 'node:os';
import path from 'node:path';
import {fileURLToPath,pathToFileURL} from 'node:url';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');process.chdir(root);
const mode=process.argv[2]||'target';
if(!['baseline','target','build'].includes(mode))throw Error('mode must be baseline, target or build');
if(mode==='target')for(const p of ['test/recovery.browser.js','examples/recovery.browser.js'])if(!existsSync(p))throw Error('Required target file missing: '+p);
const build=path.join(root,'.task-build');mkdirSync(build,{recursive:true});
const render=spawnSync(process.execPath,['tiddlywiki.js','demo/wiki','--output',build,'--render','$:/core/save/all','index.html','text/plain'],{encoding:'utf8'});
if(render.status!==0)throw Error(render.stdout+render.stderr);
const base=readFileSync(path.join(build,'index.html'),'utf8');
if(mode==='build'){console.log('Open '+path.join(build,'index.html'));process.exit(0);}
const chrome=process.env.CHROME_BIN||['chromium','chromium-browser','google-chrome','/Applications/Google Chrome.app/Contents/MacOS/Google Chrome'].find(p=>spawnSync(p,['--version'],{encoding:'utf8'}).status===0);
if(!chrome)throw Error('Set CHROME_BIN to an installed Chrome/Chromium executable');
const work=mkdtempSync(path.join(tmpdir(),'tw-recovery-'));
const legacy=JSON.parse(readFileSync('demo/legacy.json','utf8'));
const helpers=String.raw`
const tick=()=>new Promise(r=>setTimeout(r,20));
let assertions=0;const check=(value,message)=>{assertions++;if(!value)throw Error(message)};
const node=$tw.wiki.makeWidget({tree:[{type:'navigator',attributes:{story:{type:'string',value:'$:/StoryList'},history:{type:'string',value:'$:/HistoryList'}},children:[]}]},{document,parentWidget:$tw.rootWidget});
const mount=document.createElement('div');document.body.appendChild(mount);node.render(mount,null);
const nav=node.children[0];
const navigate=(type,title,answer)=>nav.dispatchEvent({type,param:title,event:{view:{confirm:()=>answer}}});
const edit=(title,value)=>{
 const widget=$tw.wiki.makeWidget({tree:[{type:'edit-text',attributes:{tiddler:{type:'string',value:title},field:{type:'string',value:'text'},tag:{type:'string',value:'textarea'}},children:[]}]},{document,parentWidget:$tw.rootWidget});
 const box=document.createElement('div');document.body.appendChild(box);widget.render(box,null);
 const input=box.querySelector('textarea');check(!!input,'edit-text rendered textarea');input.value=value;input.dispatchEvent(new Event('input',{bubbles:true}));
};
`;
try {
for(const source of mode==='baseline'?['test/baseline.browser.js']:['test/recovery.browser.js','examples/recovery.browser.js']){
 const preload=`<script>if(!sessionStorage.getItem(${JSON.stringify('seed:'+source)})){sessionStorage.setItem(${JSON.stringify('seed:'+source)},'1');localStorage.clear();const data=${JSON.stringify(legacy)};for(const [title,value] of Object.entries(data))localStorage.setItem('tw5#'+location.pathname+'#'+title,value===''?'':JSON.stringify(value));}</script>`;
 const code=readFileSync(source,'utf8');
 const run=`<script>(async()=>{try{let n=0;while(!window.$tw||!$tw.browserStorage){if(n++>500)throw Error('browser-storage startup timed out');await new Promise(r=>setTimeout(r,10));}${helpers}\n${code}\nconst result=await taskRun({check,tick,navigate,edit});check(assertions>=8,'at least eight real assertions');const out=document.createElement('pre');out.id='task-result';out.textContent=JSON.stringify({ok:true,assertions,result});document.body.appendChild(out);}catch(e){const out=document.createElement('pre');out.id='task-result';out.textContent=JSON.stringify({ok:false,error:e.stack||String(e)});document.body.appendChild(out);}})();</script>`;
 const html=base.replace('<head>','<head>'+preload).replace('</body>',run+'</body>');
 const dest=path.join(build,'check.html');writeFileSync(dest,html);
 const result=spawnSync(chrome,['--headless','--single-process','--no-zygote','--no-sandbox','--disable-gpu','--disable-dev-shm-usage','--no-first-run','--no-default-browser-check','--allow-file-access-from-files','--user-data-dir='+path.join(work,'profile'),'--virtual-time-budget=12000','--dump-dom',pathToFileURL(dest).href],{encoding:'utf8',maxBuffer:32*1024*1024,timeout:60000});
 writeFileSync(path.join(build,'browser.stderr.log'),result.stderr||'');
 const match=(result.stdout||'').match(/<pre id="task-result">([\s\S]*?)<\/pre>/);
 if(!match){writeFileSync(path.join(build,'failed-dom.html'),result.stdout||'');throw Error('No browser result: '+result.status+' '+result.error+'; inspect .task-build/browser.stderr.log');}
 const obj=JSON.parse(match[1].replaceAll('&quot;','"').replaceAll('&lt;','<').replaceAll('&gt;','>').replaceAll('&amp;','&'));
 console.log(source,JSON.stringify(obj));if(!obj.ok)throw Error(obj.error);
}
console.log(mode==='baseline'?'TW_EXISTING_PATHS_OK':'TW_RECOVERY_TARGET_OK');
}finally{rmSync(work,{recursive:true,force:true});}
