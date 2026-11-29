'use strict';
const {Bits}=require('./fixture.cjs'),{packets}=require('./transport-fixture.cjs');
// Synthetic fixture only: MPEG-1 I/P 25fps; each six-picture GOP changes DC.
function picture(n){
 const b=new Bits();if(n===0)b.start(0xb3).put(16,12).put(16,12).put(1,4).put(3,4).put(100,18).put(1,1).put(20,10).put(0,1).put(0,1).put(0,1);
 const intra=n%6===0,gop=Math.floor(n/6);
 b.start(0).put(n%6,10).put(intra?1:2,3).put(65535,16);
 if(!intra)b.put(0,1).put(1,3);
 b.put(0,1).start(1).put(8,5).put(0,1).code('1');
 if(!intra)b.code('001').code('1').code('1'); // forward-only macroblock, zero motion
 else {b.code('1');for(let k=0;k<6;k++){
   if(k===0&&gop){const diff=gop*8,size=Math.floor(Math.log2(diff))+1;const codes={4:'110',5:'1110',6:'11110'};b.code(codes[size]).put(diff,size);}
   else b.code(k<4?'100':'00');
   if(k===0)b.code('110'); // nonzero AC, positive sign
   b.code('10');
 }}
 return b.bytes();
}
function audio(n){
 const b=new Bits();b.put(0xfffd8400,32);
 for(let sb=0;sb<27;sb++)for(let ch=0;ch<2;ch++)b.put(sb===0?1:0,sb<11?4:sb<23?3:2);
 b.put(2,2).put(2,2).put(n%5,6).put(3+n%3,6);
 for(let gr=0;gr<12;gr++)b.put((gr+n)%2?26:0,5).put((gr+n)%3?13:26,5);
 const out=Buffer.alloc(384);b.bytes().copy(out);return out;
}
function fixture(){
 const video=Array.from({length:24},(_,i)=>picture(i));video[23]=Buffer.concat([video[23],Buffer.from([0,0,1,0xb7])]);
 const sound=Array.from({length:40},(_,i)=>audio(i)),events=[];
 for(let i=0;i<video.length;i+=3)events.push({t:i/25,pid:256,id:0xe0,data:Buffer.concat(video.slice(i,i+3))});
 for(let i=0;i<sound.length;i+=5)events.push({t:i*1152/48000,pid:257,id:0xc0,data:Buffer.concat(sound.slice(i,i+5))});
 events.sort((a,b)=>a.t-b.t||a.id-b.id);const cc={256:0,257:0};
 const ts=Buffer.concat(events.map(e=>{const p=packets(e.pid,e.id,90000+Math.round(e.t*90000),e.data,cc[e.pid]);cc[e.pid]+=p.length/188;return p;}));
 return {ts,video:Buffer.concat(video),audio:Buffer.concat(sound),duration:0.96};
}
module.exports={fixture,picture,audio};
