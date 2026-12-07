const {Document}=require('../vendor/ace/src/document');
const {EditSession}=require('../vendor/ace/src/edit_session');
const {UndoManager}=require('../vendor/ace/src/undomanager');
class Workspace {
  constructor(){this.documents=new Map();this.serial=0;this.subscribers=new Set();this.panes=new Map(['left','right'].map(id=>[id,{id,docId:null,sessions:new Map(),session:new EditSession(''),editor:null}]));}
  onChange(fn){this.subscribers.add(fn);return()=>this.subscribers.delete(fn);}
  signal(event){for(const fn of [...this.subscribers])fn(event);}
  createDocument(name,text){const id='doc-'+(++this.serial);const record={id,name,document:new Document(text),undo:new UndoManager()};this.documents.set(id,record);this.signal({type:'created',docId:id});return id;}
  pane(id){const p=this.panes.get(id);if(!p)throw Error('unknown pane '+id);return p;}
  attachEditor(id,editor){const p=this.pane(id);p.editor=editor;editor.setSession(p.session);}
  capture(id){const p=this.pane(id),s=p.session;return {docId:p.docId,selection:JSON.parse(JSON.stringify(s.selection.toJSON())),scrollTop:s.getScrollTop(),scrollLeft:s.getScrollLeft()};}
  openInPane(id,docId,view){const p=this.pane(id),d=this.documents.get(docId);if(!d)throw Error('closed document '+docId);let s=p.sessions.get(docId);if(!s){s=new EditSession(d.document);s.setUseWorker(false);s.setUndoManager(d.undo);p.sessions.set(docId,s);}p.docId=docId;p.session=s;if(p.editor)p.editor.setSession(s);if(view){if(view.selection)s.selection.fromJSON(view.selection);if(view.scrollTop!==undefined)s.setScrollTop(view.scrollTop);if(view.scrollLeft!==undefined)s.setScrollLeft(view.scrollLeft);}this.signal({type:'view',pane:id,docId});return this.capture(id);}
  edit(id,range,text){const s=this.pane(id).session;s.markUndoGroup();s.replace(range,text);s.markUndoGroup();}
  undo(id){const s=this.pane(id).session;s.markUndoGroup();s.getUndoManager().undo(s);}
  redo(id){const s=this.pane(id).session;s.getUndoManager().redo(s);}
  closeDocument(docId){if(!this.documents.has(docId))return false;for(const p of this.panes.values()){const s=p.sessions.get(docId);if(p.docId===docId){p.docId=null;p.session=new EditSession('');if(p.editor)p.editor.setSession(p.session);}if(s){s.destroy();p.sessions.delete(docId);}}this.documents.delete(docId);this.signal({type:'closed',docId});return true;}
  dispose(){for(const id of [...this.documents.keys()])this.closeDocument(id);for(const p of this.panes.values()){if(p.editor)p.editor.destroy();p.session.destroy();}this.subscribers.clear();}
}
module.exports={Workspace};
