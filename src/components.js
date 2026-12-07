export class Scenes {
  constructor(editor,items){this.editor=editor;this.items=items.map(x=>({...x}));}
  get(id){const item=this.items.find(x=>x.id===id);if(!item)throw Error('SceneMissing '+id);return item;}
  move(id,to){
    const item=this.get(id),from=this.items.indexOf(item);
    if(!Number.isInteger(to)||to<0||to>=this.items.length)throw Error('IndexRange');
    if(from===to)return;
    const place=index=>{const current=this.items.indexOf(item);if(current<0)throw Error('SceneMissing '+id);this.items.splice(current,1);this.items.splice(index,0,item);};
    this.editor.perform(this.editor.command('scene.move',()=>place(to),()=>place(from)));
  }
  remove(id){
    const item=this.get(id),at=this.items.indexOf(item);
    this.editor.perform(this.editor.command('scene.remove',()=>{this.get(id);this.items.splice(this.items.indexOf(item),1);},()=>{if(this.items.some(x=>x.id===id))throw Error('SceneDuplicate');this.items.splice(at,0,item);}));
  }
}
export class Shots {
  constructor(editor,items){this.editor=editor;this.items=items.map(x=>({...x}));}
  retarget(from,to){
    this.editor.scenes.get(to);
    for(const shot of this.items.filter(x=>x.scene===from)){
      this.editor.perform(this.editor.command('shot.retarget:'+shot.id,()=>{shot.scene=to;},()=>{shot.scene=from;}));
    }
  }
}
export class Selection {
  constructor(editor,id){this.editor=editor;this.id=id;}
  set(id){
    this.editor.scenes.get(id);const before=this.id;if(id===before)return;
    this.editor.perform(this.editor.command('selection.set',()=>{this.id=id;},()=>{this.id=before;}));
  }
}
