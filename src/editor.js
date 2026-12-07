import {Scenes,Shots,Selection} from './components.js';
import {CommandPolicy} from './policy.js';
export class Editor {
  constructor(data){
    this.listeners=new Set();this.policy=new CommandPolicy();this.history=new window.UndoManager();
    this.scenes=new Scenes(this,data.scenes);this.shots=new Shots(this,data.shots);this.selection=new Selection(this,data.selected);
    this.history.setCallback(()=>this.publish());
  }
  command(label,redo,undo){
    const wrap=(direction,fn)=>()=>{this.policy.check(label,direction);fn();this.changed();};
    return {label,redo:wrap('redo',redo),undo:wrap('undo',undo)};
  }
  perform(command){command.redo();this.history.add(command);}
  changed(){this.publish();}
  publish(){for(const listener of [...this.listeners])listener(this.snapshot());}
  subscribe(listener){this.listeners.add(listener);return()=>this.listeners.delete(listener);}
  moveScene(id,to){this.scenes.move(id,to);this.selection.set(id);}
  removeScene(id,fallback){
    this.shots.retarget(id,fallback);
    if(this.selection.id===id)this.selection.set(fallback);
    this.scenes.remove(id);
  }
  validate(){
    const ids=new Set(this.scenes.items.map(s=>s.id));
    if(ids.size!==this.scenes.items.length||!ids.has(this.selection.id)||this.shots.items.some(q=>!ids.has(q.scene)))throw Error('InvalidStoryboard');
  }
  undo(){this.history.undo();}
  redo(){this.history.redo();}
  snapshot(){return {scenes:this.scenes.items.map(s=>({...s})),shots:this.shots.items.map(q=>({...q})),selected:this.selection.id,index:this.history.getIndex(),undo:this.history.hasUndo(),redo:this.history.hasRedo()};}
}
