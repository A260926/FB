const fs=require('node:fs'),path=require('node:path'),vm=require('node:vm'),assert=require('node:assert/strict');
const {JSDOM}=require('./runtime/node_modules/jsdom');
const root=path.resolve(__dirname,'..');
const dom=new JSDOM('<!doctype html><div id="editor" contenteditable="true">alpha beta</div>',{runScripts:'outside-only',pretendToBeVisual:true,url:'http://localhost/'});
const w=dom.window;
// Follow upstream Gruntfile's source order, without installing Grunt or using stale dist output.
const base=vm.runInNewContext(fs.readFileSync(path.join(root,'Gruntfile.js'),'utf8').match(/var base = (\[[\s\S]*?\]);/)[1]);
const sourceFiles=base.flatMap(pattern=>{if(!pattern.includes('*'))return [pattern];const dir=path.dirname(pattern),suffix=pattern.slice(pattern.indexOf('*')+1);return fs.readdirSync(path.join(root,dir)).filter(f=>f.endsWith(suffix)).sort().map(f=>dir+'/'+f);});
try {
 for(const file of sourceFiles)w.eval(fs.readFileSync(path.join(root,file),'utf8').replaceAll('@VERSION','0.6.0-beta1'));
 const wysihtml=w.wysihtml,element=w.document.getElementById('editor');
 // Use the real host dispatcher and Composer prototype. The browser-only Editor boot path is outside this baseline.
 const editor=new wysihtml.lang.Dispatcher();
 const composer=Object.create(wysihtml.views.Composer.prototype);
 Object.assign(composer,{element,editableArea:element,doc:w.document,win:w,parent:editor,config:{noTextarea:true,classNames:{uneditableContainer:'wysihtml-uneditable-container'}}});
 editor.composer=composer;
 composer.selection=new wysihtml.Selection(editor,element,'wysihtml-uneditable-container');
 composer.commands=new wysihtml.Commands(editor);
 let before=0,after=0;editor.on('beforecommand:composer',()=>before++);editor.on('aftercommand:composer',()=>after++);
 const select=(a,off,b,end)=>{const r=composer.selection.createRange();r.setStart(a,off);r.setEnd(b,end);composer.selection.setSelection(r);};
 select(element.firstChild,0,element.firstChild,5);
 composer.commands.exec('formatInline',{nodeName:'STRONG',toggle:false});
 assert.equal(element.querySelector('strong')?.textContent,'alpha');
 assert.equal(element.textContent,'alpha beta');
 const formatted=element.innerHTML;
 composer.commands.exec('formatInline',{nodeName:'STRONG',toggle:false});
 assert.equal(element.innerHTML,formatted,'non-toggle inline formatting is idempotent');
 composer.commands.remove('formatInline',{nodeName:'STRONG'});
 assert.equal(element.querySelector('strong'),null);assert.equal(element.textContent,'alpha beta');
 element.innerHTML='left<span class="wysihtml-uneditable-container" contenteditable="false"><b>card</b></span>right';
 const card=element.querySelector('span');let clicked=0;card.addEventListener('click',()=>clicked++);
 select(element.firstChild,0,element.lastChild,5);
 const ownRanges=composer.selection.getOwnRanges();
 assert.equal(ownRanges.length,2);assert.deepEqual(Array.from(ownRanges,r=>r.toString()),['left','right']);
 composer.commands.exec('formatInline',{nodeName:'EM',toggle:false});
 assert.equal(element.querySelector('span'),card);assert.equal(card.innerHTML,'<b>card</b>');
 card.dispatchEvent(new w.Event('click'));assert.equal(clicked,1);
 assert.equal(element.textContent,'leftcardright');assert.equal(element.querySelectorAll('em').length,2);
 assert.equal(before,3);assert.equal(after,3);
 console.log('WYSIHTML_BASELINE_OK format-idempotent=true card-identity=true own-ranges='+ownRanges.length+' command-events='+before+'/'+after);
 console.log('SCOPE: production Selection + formatInline + Commands + Dispatcher on jsdom; no Editor browser boot, native execCommand, undo manager or new format-painter API');
} finally {dom.window.close();}
