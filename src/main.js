import {Editor} from './editor.js';
export async function createApp(root,data=null){
  data??=await fetch('/fixtures/storyboard.json').then(r=>r.json());
  const editor=new Editor(data);
  root.innerHTML='<div class="controls"><select data-scene></select><button data-move>移到最后并选择</button><button data-remove>删除并把镜头移到后一场</button><button data-undo>撤销</button><button data-redo>重做</button><button data-reject>拒绝下一次移动</button></div><p data-error></p><div class="panes"><section><h2>场景</h2><ol data-outline></ol></section><section><h2>镜头引用</h2><ul data-shots></ul></section><section><h2>选择与历史</h2><pre data-history></pre></section></div>';
  const select=root.querySelector('[data-scene]'),error=root.querySelector('[data-error]');
  function render(){const state=editor.snapshot(),selected=select.value;
    select.replaceChildren(...state.scenes.map(s=>new Option(s.title,s.id)));if(state.scenes.some(s=>s.id===selected))select.value=selected;
    root.querySelector('[data-outline]').replaceChildren(...state.scenes.map(s=>Object.assign(document.createElement('li'),{textContent:s.id+' '+s.title})));
    root.querySelector('[data-shots]').replaceChildren(...state.shots.map(q=>Object.assign(document.createElement('li'),{textContent:q.id+' → '+q.scene+' '+q.caption})));
    root.querySelector('[data-history]').textContent=JSON.stringify({selected:state.selected,index:state.index,undo:state.undo,redo:state.redo},null,2);
  }
  const action=fn=>()=>{try{fn();error.textContent='';}catch(e){error.textContent=e.message;}render();};
  root.querySelector('[data-move]').onclick=action(()=>editor.moveScene(select.value,editor.scenes.items.length-1));
  root.querySelector('[data-remove]').onclick=action(()=>{const id=select.value;const fallback=editor.scenes.items.find(s=>s.id!==id)?.id;if(fallback)editor.removeScene(id,fallback);});
  root.querySelector('[data-undo]').onclick=action(()=>editor.undo());root.querySelector('[data-redo]').onclick=action(()=>editor.redo());
  root.querySelector('[data-reject]').onclick=()=>editor.policy.rejectNext('scene.move','redo');
  const unsub=editor.subscribe(render);render();return {root,editor,render,dispose:()=>{unsub();root.replaceChildren();}};
}
if(document.querySelector('#app'))createApp(document.querySelector('#app'));
