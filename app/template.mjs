import{once}from'node:events';import{createHash}from'node:crypto';import{PDFDocument}from'./pdf.mjs';
export function validateDefinition(input){
 if(!input||!Array.isArray(input.fields)||!input.fields.length||!Array.isArray(input.widgets)||!input.widgets.length)throw new TypeError('invalid definition');const fields=new Map(),ids=new Set();const name=/^[A-Za-z][A-Za-z0-9_-]*$/;
 for(const f of input.fields){if(!name.test(f.id)||fields.has(f.id)||!Array.isArray(f.values)||!f.values.length||new Set(f.values).size!==f.values.length||f.values.some(v=>!name.test(v)||v==='Off')||typeof f.label!=='string')throw new TypeError('invalid field');fields.set(f.id,f);}
 for(const w of input.widgets){if(!name.test(w.id)||ids.has(w.id)||!fields.get(w.fieldId)?.values.includes(w.value)||!Number.isInteger(w.page)||w.page<1||w.page>10||!Array.isArray(w.rect)||w.rect.length!==4||w.rect.some(n=>!Number.isFinite(n))||w.rect[0]<0||w.rect[1]<0||w.rect[2]<6||w.rect[3]<6||w.rect[0]+w.rect[2]>360||w.rect[1]+w.rect[3]>480)throw new TypeError('invalid widget');ids.add(w.id);}
 for(const f of input.fields)for(const v of f.values)if(!input.widgets.some(w=>w.fieldId===f.id&&w.value===v))throw new TypeError('option has no widget');
}
export async function compileTemplate(input){
 validateDefinition(input);const doc=new PDFDocument({size:[360,480],margin:36,compress:false,bufferPages:true,autoFirstPage:false,info:{Title:'Review form',CreationDate:new Date('2025-01-01T00:00:00Z')}}),chunks=[];doc.on('data',b=>chunks.push(b));const ended=once(doc,'end');doc.font('Helvetica').fontSize(11);doc.initForm();doc._root.data.AcroForm.data.ReviewRevision=0;
 const refs=new Map(),fields=[],widgets=[];
 for(const f of input.fields){const ref=doc.formField(f.id,{TU:new String(f.label)});ref.data.FT='Btn';ref.data.Ff=0x8000|0x2000000;ref.data.V='Off';refs.set(f.id,ref);fields.push({id:f.id,ref:ref.id,values:[...f.values]});}
 const pageCount=Math.max(...input.widgets.map(w=>w.page));
 for(let page=1;page<=pageCount;page++){doc.addPage();doc.font('Helvetica').fontSize(11).text('Review document, page '+page,36,36);doc.text('Literal text: xref endobj trailer (not PDF syntax).',36,60,{width:288});
  for(const w of input.widgets.filter(w=>w.page===page)){const[x,y,width,height]=w.rect;doc.save().lineWidth(1).circle(x+width/2,y+height/2,Math.min(width,height)/2-1).stroke().restore();doc.text(w.fieldId+': '+w.value,x+width+10,y,{lineBreak:false});doc.annotate(x,y,width,height,{Subtype:'Widget',Parent:refs.get(w.fieldId),AS:'Off',F:4,NM:new String(w.id)});const ref=doc.page.annotations.at(-1);doc._addToParent(ref);widgets.push({...structuredClone(w),ref:ref.id});}}
 doc.end();await ended;const bytes=Buffer.concat(chunks),manifest={version:1,baseLength:bytes.length,baseSha256:createHash('sha256').update(bytes).digest('hex'),acroformRef:doc._root.data.AcroForm.id,fields,widgets};return {bytes,manifest};
}
