export function mount(host) {
  host.innerHTML='<section class="editor"><label>Left <input id="left" class="field" value="document A"></label><label>Right <input id="right" class="field" value="document B"></label></section><button id="readonly">Toggle readonly</button><button id="run">Run action</button><output id="status"></output>';
  const registry=new Lumino.commands.CommandRegistry();const calls=[];let readonly=false;
  registry.addCommand('edit:mark',{isEnabled:()=>!readonly,execute:args=>{calls.push({command:'edit:mark',args});paint();}});
  registry.addKeyBinding({command:'edit:mark',keys:['Ctrl K'],selector:'.field'});
  function paint(){host.querySelector('#status').textContent='readonly='+readonly+' calls='+calls.length;host.querySelector('#run').disabled=!registry.isEnabled('edit:mark');}
  const listener=event=>registry.processKeydownEvent(event);host.addEventListener('keydown',listener);
  registry.commandChanged.connect(paint);
  function setReadonly(value){readonly=value;registry.notifyCommandChanged('edit:mark');paint();}
  host.querySelector('#readonly').onclick=()=>setReadonly(!readonly);
  host.querySelector('#run').onclick=()=>{if(registry.isEnabled('edit:mark'))registry.execute('edit:mark');};paint();
  return {registry,calls,setReadonly,left:host.querySelector('#left'),right:host.querySelector('#right'),dispose(){host.removeEventListener('keydown',listener);host.replaceChildren();}};
}
export function key(node,letter){const event=new KeyboardEvent('keydown',{key:letter.toLowerCase(),code:'Key'+letter.toUpperCase(),keyCode:letter.toUpperCase().charCodeAt(0),which:letter.toUpperCase().charCodeAt(0),ctrlKey:true,bubbles:true,cancelable:true});node.dispatchEvent(event);return event;}
