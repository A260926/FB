import assert from 'node:assert/strict';
import {world,settle,select} from '../task_support/world.mjs';
import {mountEditor} from '../src/app.mjs';

const texts=app=>[...app.content.children].map(node=>node.textContent);
const html=app=>app.editor.getHTML();

async function withEditor(source,fn){
  const w=world();
  try{
    const app=mountEditor(w.host,source);
    app.content.focus();
    await fn(w,app);
    app.dispose();
  }finally{
    await w.close();
  }
}

export const cases=[
  {
    group:'structure',
    name:'nested-list-moves-with-li',
    async run(check){
      await withEditor('<ul><li>甲<ul><li>子一</li><li>子二</li></ul></li><li>乙</li><li>丙</li></ul>',async(w,app)=>{
        const ul=app.content.firstChild,[liA,liB,liC]=ul.children,nested=liA.querySelector('ul');
        select(w.window,liB.firstChild,0,liB.firstChild,0);
        check(app.moveBlocks('up')===true,'collapsed cursor in 乙 moves its LI up');
        check(app.content.firstChild===ul,'list node identity preserved');
        check(ul.children[0]===liB&&ul.children[1]===liA&&ul.children[2]===liC,'top-level LIs swapped as whole units');
        check(liA.contains(nested)&&nested.children.length===2,'nested list follows its LI');
        const zi2=nested.children[1];
        select(w.window,zi2.firstChild,0,zi2.firstChild,0);
        check(app.moveBlocks('up')===true,'move inside the nested list');
        check(nested.children[0].textContent==='子二'&&nested.children[1].textContent==='子一','nested LIs swapped at their own level');
        check(ul.children[1]===liA&&app.content.children.length===1,'outer structure untouched by inner move');
      });
    },
  },
  {
    group:'structure',
    name:'half-open-range-end',
    async run(check){
      await withEditor('<div>一</div><div>二</div><div>三</div><div>四</div>',async(w,app)=>{
        let [d1,d2,d3]=app.content.children;
        select(w.window,d1.firstChild,0,d3.firstChild,0);
        check(app.moveBlocks('down')===true,'run of consecutive units moves down');
        check(texts(app).join('')==='三一二四','covered run {一,二} swapped with 三 as a whole');
        app.undo();await settle();
        check(texts(app).join('')==='一二三四','undo restores the original order');
        [d1,d2,d3]=app.content.children;
        select(w.window,d2.firstChild,0,d3.firstChild,0);
        check(app.moveBlocks('down')===true,'second move down');
        check(texts(app).join('')==='一三二四','end exactly at the start of 三 excludes 三 (half-open)');
      });
    },
  },
  {
    group:'structure',
    name:'list-is-single-unit-across-blocks',
    async run(check){
      await withEditor('<div>首</div><ol start="5"><li>甲</li><li>乙</li></ol><div>尾</div>',async(w,app)=>{
        const [head,ol,tail]=app.content.children;
        const headText=head.firstChild,itemText=ol.children[1].firstChild;
        select(w.window,headText,0,itemText,1);
        check(app.moveBlocks('down')===true,'selection spanning paragraph and list moves');
        check(app.content.children[0]===tail&&app.content.children[1]===head&&app.content.children[2]===ol,'whole list moved as one unit');
        check(ol.getAttribute('start')==='5','OL start attribute unchanged');
        check([...ol.children].map(li=>li.textContent).join('')==='甲乙','list items not split or renumbered');
        const sel=w.window.getSelection();
        check(sel.anchorNode===headText&&sel.anchorOffset===0&&sel.focusNode===itemText&&sel.focusOffset===1,'forward anchor/focus nodes and offsets preserved');
      });
    },
  },
  {
    group:'structure',
    name:'empty-paragraph-and-blockquote',
    async run(check){
      await withEditor('<blockquote><div>引一</div><div>引二</div></blockquote><div><br></div><div>末</div>',async(w,app)=>{
        const [quote,empty,last]=app.content.children,[q1,q2]=quote.children;
        select(w.window,q2.firstChild,0,q2.firstChild,0);
        check(app.moveBlocks('up')===true,'move inside a blockquote');
        check(quote.children[0]===q2&&quote.children[1]===q1,'blockquote children swapped');
        check(app.content.children[0]===quote&&app.content.children.length===3,'blockquote itself stays in place');
        const [top,second]=quote.children;
        select(w.window,top.firstChild,0,second.firstChild,1);
        const before=html(app);
        check(app.moveBlocks('down')===false,'cannot move past the edge of the quote container');
        check(html(app)===before,'failed move leaves HTML untouched');
        select(w.window,empty,0,empty,0);
        check(app.moveBlocks('down')===true,'empty BR paragraph is a valid unit');
        check(app.content.children[1]===last&&app.content.children[2]===empty,'empty paragraph swapped with 末');
        check(empty.firstChild.nodeName==='BR','empty paragraph kept its BR and identity');
      });
    },
  },
  {
    group:'structure',
    name:'invalid-direction-and-missing-neighbour',
    async run(check){
      await withEditor('<div>一</div><div>二</div>',async(w,app)=>{
        assert.throws(()=>app.moveBlocks('left'),TypeError,'invalid direction throws TypeError');
        assert.throws(()=>app.moveBlocks(),TypeError,'missing direction throws TypeError');
        const before=html(app),d1=app.content.children[0];
        select(w.window,d1.firstChild,0,d1.firstChild,0);
        check(app.moveBlocks('up')===false,'first unit cannot move up');
        check(html(app)===before,'failed move leaves HTML untouched');
        const sel=w.window.getSelection();
        check(sel.anchorNode===d1.firstChild&&sel.anchorOffset===0,'failed move leaves the selection untouched');
        check(app.preview.textContent===before,'failed move leaves the preview untouched');
        app.undo();await settle();
        check(texts(app).join('')==='一二','failed move recorded no phantom undo step');
      });
    },
  },
  {
    group:'selection',
    name:'backward-selection-across-inline-styles',
    async run(check){
      await withEditor('<div>甲<b>乙</b></div><div>丙<i>丁</i></div><div>戊</div>',async(w,app)=>{
        const [d1,d2,d3]=app.content.children;
        const bText=d1.querySelector('b').firstChild,iText=d2.querySelector('i').firstChild;
        select(w.window,iText,1,bText,0);
        check(app.moveBlocks('down')===true,'backward cross-style selection moves down');
        check(app.content.children[0]===d3&&app.content.children[1]===d1&&app.content.children[2]===d2,'covered blocks swapped with 戊 keeping identity');
        const sel=w.window.getSelection();
        check(sel.anchorNode===iText&&sel.anchorOffset===1,'anchor node and UTF-16 offset preserved');
        check(sel.focusNode===bText&&sel.focusOffset===0,'focus node and offset preserved, still backward');
        check(d1.querySelector('b').firstChild===bText&&d2.querySelector('i').firstChild===iText,'inline structure and nodes intact');
      });
    },
  },
  {
    group:'selection',
    name:'toolbar-buttons-keep-backward-selection',
    async run(check){
      await withEditor('<div>一</div><div>二</div><div>三</div>',async(w,app)=>{
        const [,d2,d3]=app.content.children;
        select(w.window,d3.firstChild,1,d2.firstChild,0);
        const up=app.toolbar.querySelector('[data-command="move-up"]'),down=app.toolbar.querySelector('[data-command="move-down"]');
        check(!!up&&!!down,'toolbar has move-up and move-down buttons');
        const pointerDown=new w.window.Event('pointerdown',{cancelable:true,bubbles:true});
        up.dispatchEvent(pointerDown);
        check(pointerDown.defaultPrevented===true,'pointerdown is prevented so the selection survives');
        up.dispatchEvent(new w.window.Event('click',{bubbles:true}));
        await settle();
        check(texts(app).join('')==='二三一','toolbar move-up moved the covered run');
        const sel=w.window.getSelection();
        check(sel.anchorNode===d3.firstChild&&sel.anchorOffset===1&&sel.focusNode===d2.firstChild&&sel.focusOffset===0,'backward selection kept through the toolbar move');
        down.dispatchEvent(new w.window.Event('pointerdown',{cancelable:true,bubbles:true}));
        down.dispatchEvent(new w.window.Event('click',{bubbles:true}));
        await settle();
        check(texts(app).join('')==='一二三','toolbar move-down moves the run back');
        check(app.preview.textContent===html(app),'preview shows the actual HTML');
      });
    },
  },
  {
    group:'selection',
    name:'keyboard-alt-shift-arrow',
    async run(check){
      await withEditor('<div>一</div><div>二</div>',async(w,app)=>{
        const d2=app.content.children[1];
        select(w.window,d2.firstChild,0,d2.firstChild,0);
        const key=(k,init={})=>new w.window.KeyboardEvent('keydown',{key:k,bubbles:true,cancelable:true,...init});
        const upEvent=key('ArrowUp',{altKey:true,shiftKey:true});
        app.content.dispatchEvent(upEvent);
        check(upEvent.defaultPrevented===true,'Alt+Shift+ArrowUp is preventDefault-ed');
        check(texts(app).join('')==='二一','cursor unit moved up by keyboard');
        const downEvent=key('ArrowDown',{altKey:true,shiftKey:true});
        app.content.dispatchEvent(downEvent);
        check(downEvent.defaultPrevented===true&&texts(app).join('')==='一二','Alt+Shift+ArrowDown moves it back down');
        const plain=key('ArrowUp');
        app.content.dispatchEvent(plain);
        check(plain.defaultPrevented===false&&texts(app).join('')==='一二','plain ArrowUp is left alone');
        select(w.window,w.document.body,0,w.document.body,0);
        const external=key('ArrowUp',{altKey:true,shiftKey:true});
        app.content.dispatchEvent(external);
        check(external.defaultPrevented===false&&texts(app).join('')==='一二','selection outside the editor is not taken over');
      });
    },
  },
  {
    group:'selection',
    name:'foreign-editor-selection-ignored',
    async run(check){
      const w=world();
      try{
        const hostB=w.document.createElement('section');w.document.body.append(hostB);
        const appA=mountEditor(w.host,'<div>甲一</div><div>甲二</div>');
        const appB=mountEditor(hostB,'<div>乙一</div><div>乙二</div>');
        appB.content.focus();
        const b2=appB.content.children[1];
        select(w.window,b2.firstChild,0,b2.firstChild,0);
        const htmlA=html(appA),htmlB=html(appB);
        check(appA.moveBlocks('up')===false,'selection in another editor cannot move this one');
        check(html(appA)===htmlA&&html(appB)===htmlB,'both editors untouched');
        const ev=new w.window.KeyboardEvent('keydown',{key:'ArrowUp',altKey:true,shiftKey:true,bubbles:true,cancelable:true});
        appA.content.dispatchEvent(ev);
        check(ev.defaultPrevented===false&&html(appA)===htmlA,'shortcut ignores a foreign selection too');
        const a2=appA.content.children[1];
        select(w.window,a2.firstChild,0,a2.firstChild,0);
        check(appA.moveBlocks('up')===true,'own selection moves normally');
        check(texts(appA).join('')==='甲二甲一'&&html(appB)===htmlB,'only the owning editor changed');
        check(appB.moveBlocks('down')===false,'the other editor still cannot use that selection');
        appA.dispose();appB.dispose();
      }finally{await w.close();}
    },
  },
  {
    group:'history',
    name:'one-undo-step-and-consecutive-moves',
    async run(check){
      await withEditor('<div>一</div><div>二</div><div>三</div>',async(w,app)=>{
        const d3=app.content.children[2];
        select(w.window,d3.firstChild,0,d3.firstChild,0);
        check(app.moveBlocks('up')===true,'first move up');
        check(texts(app).join('')==='一三二','三 moved above 二');
        check(app.moveBlocks('up')===true,'second consecutive move up');
        check(texts(app).join('')==='三一二','三 moved to the top');
        app.undo();await settle();
        check(texts(app).join('')==='一三二','one undo reverts exactly one move');
        app.undo();await settle();
        check(texts(app).join('')==='一二三','second undo reverts the other move');
        app.redo();await settle();
        check(texts(app).join('')==='一三二','redo reapplies one move');
        app.redo();await settle();
        check(texts(app).join('')==='三一二','redo reapplies both moves');
        check(app.preview.textContent===html(app),'preview matches the exported HTML throughout');
      });
    },
  },
  {
    group:'history',
    name:'undo-redo-restore-directed-selection',
    async run(check){
      await withEditor('<div>甲</div><div>乙<b>丙</b></div><div>丁</div>',async(w,app)=>{
        const b=app.content.children[1],left=b.firstChild,right=b.lastChild.firstChild;
        select(w.window,right,1,left,0);
        check(app.moveBlocks('up')===true,'move up with a backward selection');
        app.undo();await settle();
        let sel=w.window.getSelection();
        check(texts(app).join(',')==='甲,乙丙,丁','undo restores the original order');
        check(sel.anchorNode.textContent==='丙'&&sel.anchorOffset===1,'undo restores the anchor position');
        check(sel.focusNode.textContent==='乙'&&sel.focusOffset===0,'undo restores the focus, direction still backward');
        app.redo();await settle();
        sel=w.window.getSelection();
        check(texts(app).join(',')==='乙丙,甲,丁','redo restores the moved order');
        check(sel.anchorNode.textContent==='丙'&&sel.focusNode.textContent==='乙','redo keeps the backward direction too');
        const out=html(app);
        check(!out.includes('squire-selection')&&!out.includes('data-block-move-backward'),'export has no bookmark or marker residue');
      });
    },
  },
  {
    group:'history',
    name:'typing-and-move-after-undo-truncate-redo',
    async run(check){
      await withEditor('<div>一</div><div>二</div><div>三</div>',async(w,app)=>{
        const d2=app.content.children[1];
        select(w.window,d2.firstChild,0,d2.firstChild,0);
        check(app.moveBlocks('up')===true,'move 二 up');
        check(texts(app).join('')==='二一三','moved');
        const d3=app.content.children[2];
        select(w.window,d3.firstChild,1,d3.firstChild,1);
        app.editor.insertHTML('新');
        await settle();
        check(app.content.children[2].textContent==='三新','normal typing after the move');
        app.undo();await settle();
        check(texts(app).join('')==='二一三','undo reverts the typing, not the move');
        app.undo();await settle();
        check(texts(app).join('')==='一二三','second undo reverts the move');
        app.redo();await settle();
        check(texts(app).join('')==='二一三','redo returns to the moved state');
        const three=app.content.children[2];
        select(w.window,three.firstChild,0,three.firstChild,0);
        check(app.moveBlocks('up')===true,'fresh move after undo');
        check(texts(app).join('')==='二三一','moved again');
        app.redo();await settle();
        check(texts(app).join('')==='二三一','redo tail was truncated by the new move');
        app.undo();await settle();
        check(texts(app).join('')==='二一三','undo still walks back cleanly');
      });
    },
  },
];
