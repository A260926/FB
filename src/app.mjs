import {trustedFragment,renderPreview} from './content.mjs';
import {bindCommands} from './commands.mjs';
export function mountEditor(host,html='') {
  const document=host.ownerDocument,view=document.defaultView;
  const toolbar=document.createElement('nav'),content=document.createElement('div'),preview=document.createElement('pre');
  content.className='note-content';preview.className='note-preview';host.append(toolbar,content,preview);
  const editor=new view.Squire(content,{sanitizeToDOMFragment:value=>trustedFragment(document,value)});
  const update=()=>renderPreview(preview,editor);
  editor.setHTML(html);editor.addEventListener('input',update);update();
  const app={content,toolbar,preview,editor,
    undo(){editor.undo();update();},redo(){editor.redo();update();},
    dispose(){unbind();editor.destroy();host.replaceChildren();}
  };
  const unbind=bindCommands(toolbar,content,{bold:()=>editor.bold(),list:()=>editor.makeUnorderedList(),undo:()=>app.undo(),redo:()=>app.redo()});
  return app;
}
