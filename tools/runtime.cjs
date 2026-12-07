const fs=require('node:fs');
const path=require('node:path');
const vm=require('node:vm');
const domino=require('../vendor/domino');
const root=path.resolve(__dirname,'..');
// Same source order as the upstream Grunt srcCore concat; wildcards sort by filename.
function sourceFiles() {
 const group=(dir)=>fs.readdirSync(path.join(root,dir)).filter(x=>x.endsWith('.js')).sort().map(x=>dir+'/'+x);
 return ['src/hammer.prefix.js','src/utils.js','src/input.js',...group('src/input'),
  'src/touchaction.js','src/recognizer.js',...group('src/recognizers'),
  'src/hammer.js','src/manager.js','src/expose.js','src/hammer.suffix.js'];
}
function clock() {
 let time=1000, next=1;const jobs=new Map();
 return {now:()=>time,setTimeout(fn,delay=0){const id=next++;jobs.set(id,{at:time+Math.max(0,Number(delay)||0),fn});return id;},
  clearTimeout(id){jobs.delete(id);},pending:()=>jobs.size,
  tick(ms){const end=time+ms;let count=0;while(true){
   const ready=[...jobs.entries()].filter(([,x])=>x.at<=end).sort((a,b)=>a[1].at-b[1].at||a[0]-b[0])[0];
   if(!ready) break;if(++count>10000) throw Error('timer loop');
   jobs.delete(ready[0]);time=ready[1].at;ready[1].fn();
  }time=end;}};
}
function createRealm() {
 const timers=clock();
 const window=domino.createWindow('<!doctype html><html><body></body></html>');
 class ClockDate extends Date {static now(){return timers.now();}}
 const module={exports:{}};
 const context={window,document:window.document,navigator:window.navigator,module,console,
  Date:ClockDate,setTimeout:timers.setTimeout,clearTimeout:timers.clearTimeout};
 window.setTimeout=timers.setTimeout;window.clearTimeout=timers.clearTimeout;
 vm.runInNewContext(sourceFiles().map(file=>fs.readFileSync(path.join(root,file),'utf8')).join('\n'),context,{filename:'hammer-source-concat.js'});
 return {Hammer:module.exports,window,document:window.document,clock:timers};
}
function area(realm){const el=realm.document.createElement('div');realm.document.body.appendChild(el);return el;}
function pointer(realm,el,type,id,x,y=0){
 const e=realm.document.createEvent('Event');e.initEvent(type,true,true);
 Object.assign(e,{pointerId:id,pointerType:'touch',button:0,buttons:type==='pointerup'||type==='pointercancel'?0:1,clientX:x,clientY:y});
 (type==='pointerdown'?el:realm.window).dispatchEvent(e);
}
function touch(realm,el,type,touches,changed){
 const convert=([identifier,clientX,clientY=0])=>({identifier,clientX,clientY,target:el});
 const e=realm.document.createEvent('Event');e.initEvent(type,true,true);
 Object.assign(e,{touches:touches.map(convert),changedTouches:changed.map(convert)});el.dispatchEvent(e);
}
module.exports={createRealm,area,pointer,touch,sourceFiles};
