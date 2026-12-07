import assert from 'node:assert/strict';
export function boxes(input,start=0,end=input.length){
 const b=Buffer.from(input.buffer,input.byteOffset,input.byteLength),out=[];
 for(let at=start;at<end;){assert(at+8<=end,'short box header');let n=b.readUInt32BE(at),header=8;
  const type=b.toString('ascii',at+4,at+8);
  if(n===1){assert(at+16<=end);n=Number(b.readBigUInt64BE(at+8));header=16;}
  if(n===0)n=end-at;assert(Number.isSafeInteger(n)&&n>=header&&at+n<=end,'bad box length');
  out.push({type,start:at,data:at+header,end:at+n,size:n,bytes:b});at+=n;
 }return out;
}
export function children(box){return boxes(box.bytes,box.data,box.end);}
export function child(box,name){const b=children(box).filter(x=>x.type===name);assert(b.length===1,'missing/duplicate '+name);return b[0];}
export function maybeChild(box,name){const b=children(box).filter(x=>x.type===name);assert(b.length<=1);return b[0];}
export function table(box,width,read=(b,p)=>b.readUInt32BE(p)){
 const count=box.bytes.readUInt32BE(box.data+4);assert(box.data+8+count*width===box.end,'table length '+box.type);
 return Array.from({length:count},(_,i)=>read(box.bytes,box.data+8+i*width));
}
export function timing(track){
 const mdia=child(track,'mdia'),mdhd=child(mdia,'mdhd'),stbl=child(child(mdia,'minf'),'stbl'),b=track.bytes;
 const version=b[mdhd.data];assert(version===0||version===1);
 const timescale=b.readUInt32BE(mdhd.data+(version?20:12));
 const duration=version?Number(b.readBigUInt64BE(mdhd.data+24)):b.readUInt32BE(mdhd.data+16);
 const stts=child(stbl,'stts'),deltas=table(stts,8,(x,p)=>[x.readUInt32BE(p),x.readUInt32BE(p+4)]).flatMap(([n,d])=>Array(n).fill(d));
 const ctts=maybeChild(stbl,'ctts');const offsets=ctts?table(ctts,8,(x,p)=>[x.readUInt32BE(p),b[ctts.data]===1?x.readInt32BE(p+4):x.readUInt32BE(p+4)]).flatMap(([n,v])=>Array(n).fill(v)):Array(deltas.length).fill(0);
 assert(deltas.length===offsets.length);let dts=0;
 const samples=deltas.map((duration,i)=>{const item={dts,pts:dts+offsets[i],duration,offset:offsets[i]};dts+=duration;return item;});
 const stsz=child(stbl,'stsz'),fixed=b.readUInt32BE(stsz.data+4),count=b.readUInt32BE(stsz.data+8);
 const sizes=Array.from({length:count},(_,i)=>fixed||b.readUInt32BE(stsz.data+12+4*i));assert(count===samples.length);
 const stco=maybeChild(stbl,'stco')||child(stbl,'co64');const locations=table(stco,stco.type==='co64'?8:4,(x,p)=>stco.type==='co64'?Number(x.readBigUInt64BE(p)):x.readUInt32BE(p));
 const runs=table(child(stbl,'stsc'),12,(x,p)=>[x.readUInt32BE(p),x.readUInt32BE(p+4),x.readUInt32BE(p+8)]);let si=0,ri=0;
 for(let ci=0;ci<locations.length;ci++){
  while(ri+1<runs.length&&runs[ri+1][0]<=ci+1)ri++;
  assert(runs[ri][0]<=ci+1);let position=locations[ci];
  for(let n=0;n<runs[ri][1];n++){assert(si<samples.length);assert(position+sizes[si]<=b.length);Object.assign(samples[si],{position,size:sizes[si],description:runs[ri][2],payload:b.subarray(position,position+sizes[si])});position+=sizes[si++];}
 }assert(si===samples.length,'chunk coverage');
 const edts=maybeChild(track,'edts');let edits=[];
 if(edts){const elst=child(edts,'elst'),v=b[elst.data];assert(v===0||v===1);edits=table(elst,v?20:12,(x,p)=>({duration:v?Number(x.readBigUInt64BE(p)):x.readUInt32BE(p),mediaTime:v?Number(x.readBigInt64BE(p+8)):x.readInt32BE(p+4),rateInteger:x.readInt16BE(p+(v?16:8)),rateFraction:x.readInt16BE(p+(v?18:10))}));}
 const tkhd=child(track,'tkhd'),tv=b[tkhd.data];assert(tv===0||tv===1);
 const movieDuration=tv?Number(b.readBigUInt64BE(tkhd.data+28)):b.readUInt32BE(tkhd.data+20);
 return {timescale,duration,samples,edits,cttsVersion:ctts?b[ctts.data]:null,movieDuration};
}
export function inspect(input){const bytes=Buffer.from(input),top=boxes(bytes),moov=top.find(x=>x.type==='moov');assert(moov);
 const mvhd=child(moov,'mvhd'),v=bytes[mvhd.data];assert(v===0||v===1);
 return {top,tracks:children(moov).filter(x=>x.type==='trak').map(timing),movieTimescale:bytes.readUInt32BE(mvhd.data+(v?20:12)),movieDuration:v?Number(bytes.readBigUInt64BE(mvhd.data+24)):bytes.readUInt32BE(mvhd.data+16)};
}
