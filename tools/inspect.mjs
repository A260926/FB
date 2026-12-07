import assert from'node:assert/strict';
// Inspection only: no serialization, form editing, appearance creation or update API.
export function inspect(bytes){
 const text=Buffer.from(bytes).toString('latin1');assert.match(text,/^%PDF-/);const m=text.match(/startxref\s+(\d+)\s+%%EOF\s*$/);assert.ok(m,'last startxref missing');let at=+m[1];const latest=at,refs=new Map(),chain=[],seen=new Set();
 while(at){assert.ok(!seen.has(at),'Prev loop');seen.add(at);assert.equal(text.slice(at,at+4),'xref','bad absolute xref offset');const lines=text.slice(at).split(/\r?\n/);let i=1;
  while(lines[i]?.trim()!=='trailer'){if(!lines[i]?.trim()){i++;continue;}const head=lines[i++].trim().match(/^(\d+)\s+(\d+)$/);assert.ok(head,'xref subsection');for(let j=0;j<+head[2];j++){const entry=lines[i++].trim().match(/^(\d{10})\s+(\d{5})\s+([nf])$/);assert.ok(entry,'xref entry');const id=+head[1]+j;if(!refs.has(id))refs.set(id,entry[3]==='n'?+entry[1]:null);}}
  const trailer=lines.slice(i+1).join('\n').match(/^\s*<<([\s\S]*?)>>/);assert.ok(trailer,'trailer');const d=trailer[1],prev=+(d.match(/\/Prev\s+(\d+)/)?.[1]||0),size=+(d.match(/\/Size\s+(\d+)/)?.[1]||0);chain.push({offset:at,prev,size,dict:d});at=prev;
 }
 function object(id){const offset=refs.get(id);assert.ok(Number.isInteger(offset)&&offset>0,'missing object '+id);const h=text.slice(offset).match(new RegExp('^'+id+' 0 obj\\s*'));assert.ok(h,'xref object header '+id);let pos=offset+h[0].length,start=pos,depth=0,literal=0,hex=false,comment=false;
  for(;pos<text.length;pos++){const c=text[pos],n=text[pos+1];if(comment){if(c==='\n'||c==='\r')comment=false;continue;}if(literal){if(c==='\\'){pos++;continue;}if(c==='(')literal++;if(c===')')literal--;continue;}if(hex){if(c==='>')hex=false;continue;}if(c==='%'){comment=true;continue;}if(c==='('){literal=1;continue;}if(c==='<'&&n==='<'){depth++;pos++;continue;}if(c==='>'&&n==='>'){depth--;pos++;if(depth===0){return {dict:text.slice(start,pos+1),rest:text.slice(pos+1),offset};}continue;}if(c==='<')hex=true;}
  throw Error('unterminated dictionary '+id);
 }
 function stream(id){const o=object(id),length=+(o.dict.match(/\/Length\s+(\d+)/)?.[1]||0),head=o.rest.match(/^\s*stream\r?\n/);assert.ok(head&&length>0,'appearance stream');assert.ok(!o.dict.includes('/Filter'),'appearance must be uncompressed');return {dict:o.dict,data:o.rest.slice(head[0].length,head[0].length+length)};}
 return {text,chain,refs,latest,object,stream};
}
export function name(dict,key){return dict.match(new RegExp('/'+key+'\\s+/([A-Za-z][A-Za-z0-9_-]*)'))?.[1];}
export function appearanceRefs(dict,value){assert.ok(dict.includes('/AP'),'AP missing');const n=dict.match(/\/N\s*<<([\s\S]*?)>>/);assert.ok(n,'direct AP/N state dictionary');const off=n[1].match(/\/Off\s+(\d+)\s+0\s+R/),on=n[1].match(new RegExp('/'+value+'\\s+(\\d+)\\s+0\\s+R'));assert.ok(off&&on,'appearance states');return [+off[1],+on[1]];}
export function stringValue(dict,key){
 const m=dict.match(new RegExp('/'+key+'\\s*(\\(|<(?!<))'));assert.ok(m,'missing string '+key);let i=m.index+m[0].length,bytes=[];
 if(m[1]==='<'){const end=dict.indexOf('>',i);assert.ok(end>=i);bytes=[...Buffer.from(dict.slice(i,end).replace(/\s/g,''),'hex')];}
 else{let depth=1;for(;i<dict.length;i++){let c=dict[i];if(c==='\\'){c=dict[++i];if(c==='\n')continue;if(c==='\r'){if(dict[i+1]==='\n')i++;continue;}if(/[0-7]/.test(c)){const digits=dict.slice(i).match(/^[0-7]{1,3}/)[0];bytes.push(parseInt(digits,8));i+=digits.length-1;continue;}const escaped={n:10,r:13,t:9,b:8,f:12};bytes.push(escaped[c]??c.charCodeAt(0));continue;}if(c==='(')depth++;if(c===')'&&!--depth)break;bytes.push(c.charCodeAt(0));}}
 const b=Buffer.from(bytes);if(b[0]===0xfe&&b[1]===0xff){const s=Buffer.from(b.subarray(2));s.swap16();return s.toString('utf16le');}return b.toString('latin1');
}
