import vm from 'node:vm';import fs from 'node:fs';import path from 'node:path';import {createRequire} from 'node:module';import {fileURLToPath} from 'node:url';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const require=createRequire(path.join(root,'package.json'));
const {RenderingAudioContext}=require('web-audio-engine');
export function createRuntime({blockSize=128,sampleRate=48000}={}){
 const audio=new RenderingAudioContext({sampleRate,numberOfChannels:1,blockSize});
 const widgets=new Map();const prototypes=new Map();const uiEvents=[];const timers=new Map();let timerId=0;
 const document={getElementById(id){
  if(!widgets.has(id)){
    const p=prototypes.get('webaudio-knob');
    const knob=p&&['fFreq','osc1mix'].includes(id)?Object.assign(Object.create(p),{id,min:id==='fFreq'?Math.log2(20):0,max:id==='fFreq'?Math.log2(20000):100,log:id==='fFreq',value:id==='fFreq'?8:50,digits:0,redraw(){},fire(type){uiEvents.push({id,type,value:this.value});if(this.onchange)this.onchange({currentTarget:this,target:this});}}):{value:0,setValue(v){this.value=v},setRatioValue(v){this.value=v}};
    knob.classList={add(){},remove(){}};knob.addEventListener=()=>{};widgets.set(id,knob);
  }return widgets.get(id)}};
 function AudioContext(){return audio;}
 const window={AudioContext,addEventListener(){}};
 const context=vm.createContext({console:{log(){}},window,AudioContext,navigator:{userAgent:'Android offline'},document,Polymer(name,prototype){prototypes.set(name,prototype)},setupSynthUI(){document.getElementById('osc1mix').onchange=e=>context.onUpdateOsc1Mix(e);document.getElementById('fFreq').onchange=e=>context.onUpdateFilterCutoff(e)},alert(message){throw Error(message)},setInterval(fn){const id=++timerId;timers.set(id,fn);return id},clearInterval(id){timers.delete(id)},setTimeout(fn){const id=++timerId;timers.set(id,fn);return id},clearTimeout(id){timers.delete(id)},requestAnimationFrame(fn){const id=++timerId;timers.set(id,fn);return id},cancelAnimationFrame(id){timers.delete(id)}});
 window.setInterval=context.setInterval;window.clearInterval=context.clearInterval;
 const controls=fs.readFileSync(path.join(root,'webcomponents/controls.html'),'utf8');
 vm.runInContext(controls.match(/<script>([\s\S]*?)<\/script>/)[1],context,{filename:'webcomponents/controls.html:knob'});
 for(const file of ['js/waveshaper.js','js/synth.js','js/midi.js'])vm.runInContext(fs.readFileSync(path.join(root,file),'utf8'),context,{filename:file});
 const automation=path.join(root,'js/automation.js');if(fs.existsSync(automation))vm.runInContext(fs.readFileSync(automation,'utf8'),context,{filename:'js/automation.js'});
 const evaluate=code=>vm.runInContext(code,context);
 evaluate('initAudio()');
 return {audio,context,widgets,timers,uiEvents,evaluate,processTo(time){audio.processTo(time);return audio.exportAsAudioData().channelData[0]},tick(){for(const fn of [...timers.values()])fn()}};
}
export function rms(data,start=0,end=data.length){let sum=0;for(let i=start;i<end;i++)sum+=data[i]*data[i];return Math.sqrt(sum/Math.max(1,end-start))}
