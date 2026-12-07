import {trustedFragment,renderPreview} from './content.mjs';
import {bindCommands} from './commands.mjs';
import {moveBlocks,recordPendingCheckpoint,applyCheckpointDirection,moveKeyDirection,directedSelection} from './block-move.mjs';
export function mountEditor(host,html='') {
  const document=host.ownerDocument,view=document.defaultView;
  const toolbar=document.createElement('nav'),content=document.createElement('div'),preview=document.createElement('pre');
  content.className='note-content';preview.className='note-preview';host.append(toolbar,content,preview);
  const editor=new view.Squire(content,{sanitizeToDOMFragment:value=>trustedFragment(document,value)});
  const update=()=>renderPreview(preview,editor);
  editor.setHTML(html);editor.addEventListener('input',update);update();
  const app={content,toolbar,preview,editor,
    moveBlocks(direction){const moved=moveBlocks(editor,view,direction);if(moved)update();return moved;},
    undo(){recordPendingCheckpoint(editor,view);editor.undo();applyCheckpointDirection(editor,view);update();},
    redo(){editor.redo();applyCheckpointDirection(editor,view);update();},
    dispose(){unbind();unbindKeys();editor.destroy();host.replaceChildren();}
  };
  const onKeyDown=event=>{
    const direction=moveKeyDirection(event);
    if(!direction)return;
    if(!directedSelection(view,content))return;
    event.preventDefault();app.moveBlocks(direction);
  };
  content.addEventListener('keydown',onKeyDown);
  const unbindKeys=()=>content.removeEventListener('keydown',onKeyDown);
  const unbind=bindCommands(toolbar,content,{bold:()=>editor.bold(),list:()=>editor.makeUnorderedList(),'move-up':()=>app.moveBlocks('up'),'move-down':()=>app.moveBlocks('down'),undo:()=>app.undo(),redo:()=>app.redo()});
  return app;
}
