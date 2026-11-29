'use strict';
const fs=require('node:fs'),vm=require('node:vm'),path=require('node:path');
const {fixture}=require('./exact-fixture.cjs');
module.exports=function(options={}){
 let now=10;const rendered=[],nodes=[],contexts=[];
 class Context{
  constructor(){this.destination={};this.currentTime=now;contexts.push(this);}
  createGain(){return {gain:{value:1},connect(){},disconnect(){}};}
  createBuffer(ch,n,rate){const planes=Array.from({length:ch},()=>new Float32Array(n));return {duration:n/rate,length:n,sampleRate:rate,getChannelData:i=>planes[i]};}
  createBufferSource(){const node={connect(){},disconnect(){this.disconnected=true;},start(t){this.at=t;},stop(){this.stopped=true;}};nodes.push(node);return node;}
  close(){this.closed=true;}
 }
 const J={Decoder:{},Demuxer:{},AudioOutput:{},Renderer:{},Source:{},Now:()=>now,Fill:(a,v)=>a.fill(v)};
 const scope=vm.createContext({JSMpeg:J,console,window:{AudioContext:Context},navigator:{userAgent:'Node'},requestAnimationFrame:()=>1,cancelAnimationFrame(){},setTimeout,clearTimeout});
 for(const name of ['buffer.js','decoder.js','ts.js','mpeg1.js','mp2.js','webaudio.js','player.js']){
  const filename=path.join(__dirname,'../src',name);vm.runInContext(fs.readFileSync(filename,'utf8'),scope,{filename});
 }
 J.Renderer.Canvas2D=class {resize(w,h){this.width=w;this.height=h;}render(y,cr,cb){rendered.push({at:now,y:Uint8Array.from(y),cr:Uint8Array.from(cr),cb:Uint8Array.from(cb)});}renderProgress(){}destroy(){}};
 class Source{constructor(){this.streaming=false;this.established=true;this.completed=false;this.progress=1;}connect(d){this.destination=d;}start(){}resume(){}destroy(){}}
 function create(extra={}){const p=new J.Player('',{source:Source,disableGl:true,disableWebAssembly:true,loop:false,pauseWhenHidden:false,decodeFirstFrame:false,...options,...extra});return p;}
 function feed(p,data=fixture().ts,chunk=7){for(let at=0;at<data.length;at+=chunk)p.source.destination.write(data.subarray(at,at+chunk));p.source.completed=true;}
 const player=create();feed(player);
 return {J,player,create,feed,rendered,nodes,contexts,clock(t){now=t;for(const c of contexts)c.currentTime=t;}};
};
