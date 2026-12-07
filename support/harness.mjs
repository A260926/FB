import {jsPanel} from '../es6module/jspanel.js';
import '../es6module/extensions/dock/jspanel.dock.js';
const mode = new URL(location.href).searchParams.get('mode');
const groups = {}; let baselineChecks = 0;
function check(ok, message) { if(!ok) throw Error(message); baselineChecks++; }
try {
 const make=(id,x,y,w,h)=>jsPanel.create({id,headerTitle:id,panelSize:{width:w,height:h},position:`left-top ${x} ${y}`,animateIn:false,animateOut:false,dragit:{snap:false},resizeit:{},content:'<input value="kept">'});
 const master=make('baseline-master',30,40,300,200);
 const slave=make('baseline-slave',500,80,180,130);
 check(master.status==='normalized','normal status');
 check(Math.abs(master.getBoundingClientRect().width-300)<0.1,'master numeric width');
 const input=slave.content.querySelector('input');let events=0;input.addEventListener('change',()=>events++);
 slave.dock({master,position:{my:'left-top',at:'right-top'},linkSlaveHeight:true});
 check(slave.dockedTo===master.id && master.slaves.has(slave),'real dock membership');
 check(Math.abs(slave.getBoundingClientRect().left-master.getBoundingClientRect().right)<0.1,'real dock position');
 check(Math.abs(slave.getBoundingClientRect().height-master.getBoundingClientRect().height)<0.1,'linked height');
 master.resize({width:320,height:220}); master.reposition('left-top 60 70');
 check(Math.abs(master.getBoundingClientRect().width-320)<0.1,'real resize width');
 check(Math.abs(slave.getBoundingClientRect().left-master.getBoundingClientRect().right)<0.1,'real reposition follows');
 check(slave.content.querySelector('input')===input && input.value==='kept','content identity');
 input.dispatchEvent(new Event('change'));check(events===1,'listener survives');
 master.minimize();check(master.status==='minimized' && slave.status==='minimized','real status cascade');
 master.normalize();check(master.status==='normalized' && slave.status==='normalized','real normalize cascade');
 master.close();check(!master.isConnected && !slave.isConnected,'real close cascade');
 console.log('BASELINE panel=320x220 dock=right linkedHeight=true contentIdentity=true cascaded=3 checks='+baselineChecks);
 if(mode==='target') {
  const mod=await import('../tests/tab-dock.mjs');
  if(typeof mod.run!=='function') throw Error('tests/tab-dock.mjs must export run');
  await mod.run({jsPanel,check:(group,ok,message)=>{if(!['membership','geometry','lifecycle'].includes(group)) throw Error('unknown group');if(!ok) throw Error(message||group);groups[group]=(groups[group]||0)+1;}});
  for(const name of ['membership','geometry','lifecycle']) if(!groups[name]) throw Error('No checks in '+name);
 }
 finish({ok:true,mode,baselineChecks,groups,production:'jsPanel.create/dock/resize/reposition/minimize/normalize/close',width:320,height:220});
} catch(e) {finish({ok:false,mode,baselineChecks,groups,error:e.stack||String(e)});}
function finish(result) { const pre=document.createElement('pre');pre.id='report';pre.textContent=btoa(String.fromCharCode(...new TextEncoder().encode(JSON.stringify(result))));document.body.appendChild(pre); }
