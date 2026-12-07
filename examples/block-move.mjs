import {mountEditor} from '../src/app.mjs';

// Mounts the real editor on the given document, moves 乙 above 甲 with
// moveBlocks, then undoes and redoes the move, returning the visible block
// order after each step.
export async function runDemo(document){
  const host=document.createElement('main');
  document.body.append(host);
  const app=mountEditor(host,'<div>甲</div><div>乙</div><div>丙</div>');
  const view=document.defaultView;
  app.content.focus();
  const order=()=>[...app.content.children].map(block=>block.textContent);
  const second=app.content.children[1];
  view.getSelection().setBaseAndExtent(second.firstChild,0,second.firstChild,0);
  app.moveBlocks('up');
  const movedOrder=order();
  app.undo();
  const undoOrder=order();
  app.redo();
  const redoOrder=order();
  app.dispose();
  return {order:movedOrder,undoOrder,redoOrder};
}
