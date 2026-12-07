import {createDocument} from './document.js';
export function createWorkspace(inputs){
 const listeners=new Set();
 const documents=new Map(inputs.map(input=>[input.id,createDocument(input,(id,elements)=>{for(const fn of listeners)fn({id,elements});})]));
 return {documents,document(id){const d=documents.get(id);if(!d)throw Error('MissingDocument');return d;},
  subscribe(fn){listeners.add(fn);return()=>listeners.delete(fn);},
  undo(id){const d=this.document(id);if(!d.stack.canUndo())return 'empty';d.stack.undo();return 'undone';},
  redo(id){const d=this.document(id);if(!d.stack.canRedo())return 'empty';d.stack.redo();return 'redone';}
 };
}
