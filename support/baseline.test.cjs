const {test} = require('node:test');
const assert = require('node:assert/strict');
const {default:Quill,Delta,Range,dom}=require('./runtime.cjs');
function editor(){const el=document.createElement('div');document.body.append(el);return new Quill(el,{modules:{history:{delay:0}}});}
function uploadFiles(q,files,range=new Range(1,0)) {
 return new Promise((resolve,reject)=>{
  const timer=setTimeout(()=>reject(new Error('image read timeout')),2000);
  q.once('text-change',()=>{clearTimeout(timer);resolve();});
  q.getModule('uploader').upload(range,files);
 });
}
test('local FileReader produces images in input order',async()=>{
 const q=editor();q.setText('AB');q.history.clear();
 // Selection geometry is outside this headless baseline; the real model/history run.
 q.scrollSelectionIntoView=()=>{};
 await uploadFiles(q,[new File(['first'],'a.png',{type:'image/png'}),new File(['second'],'b.jpg',{type:'image/jpeg'})]);
 const images=q.getContents().ops.filter(op=>op.insert?.image).map(op=>op.insert.image);
 assert.deepEqual(images,['data:image/png;base64,Zmlyc3Q=','data:image/jpeg;base64,c2Vjb25k']);
 assert.equal(q.getText(),'AB\n');
 console.log('LOCAL_IMAGES_OK count=2 order=png,jpeg');
 q.history.undo();
 assert.deepEqual(q.getContents().ops,[{insert:'AB\n'}]);
 q.history.redo();assert.equal(q.getContents().ops.filter(op=>op.insert?.image).length,2);
 console.log('IMAGE_HISTORY_OK undo=AB redo=2-images');
});
test('uploader rejects unsupported MIME types without editing',async()=>{
 const q=editor();q.setText('keep');q.history.clear();
 q.getModule('uploader').upload(new Range(2,1),[new File(['plain'],'x.txt',{type:'text/plain'})]);
 await new Promise(r=>setTimeout(r,15));
 assert.deepEqual(q.getContents().ops,[{insert:'keep\n'}]);
 assert.equal(q.history.stack.undo.length,0);
 console.log('MIME_FILTER_OK text=keep history=0');
});
