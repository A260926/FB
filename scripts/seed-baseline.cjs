// Author support: run existing main-process handlers with a small Electron host adapter.
// No session/window-set feature is supplied here. All file IO uses the original main.js.
'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const fsp = require('node:fs/promises');
const os = require('node:os');
const path = require('node:path');
const vm = require('node:vm');
const {EventEmitter} = require('node:events');
const root = path.resolve(__dirname, '..');
const all = [], handlers = new Map();
let focused, menu;
class Window extends EventEmitter {
  constructor(options) {
    super(); this.options = options; this.sent = [];
    this.webContents = new EventEmitter();
    this.webContents.send = (...args) => this.sent.push(args);
    this.webContents.setWindowOpenHandler = () => {};
    all.push(this); focused = this;
  }
  loadFile(file) { this.loaded = file; return Promise.resolve(); }
  getBounds() { return {x:10,y:20,width:1280,height:820}; }
  show() { this.shown = true; }
  static getFocusedWindow() { return focused; }
  static getAllWindows() { return all; }
  static fromWebContents(wc) { return all.find(w => w.webContents === wc); }
}
const app = new EventEmitter();
Object.assign(app, {requestSingleInstanceLock:()=>true, whenReady:()=>Promise.resolve(), isReady:()=>true, quit:()=>{}});
const electron = {app, BrowserWindow:Window,
  Menu:{buildFromTemplate:t=>t, setApplicationMenu:m=>{menu=m;}},
  dialog:{showOpenDialog:async()=>({canceled:true,filePaths:[]}), showSaveDialog:async()=>({canceled:true})},
  ipcMain:{handle:(name,fn)=>handlers.set(name,fn)}, shell:{openExternal:()=>{}}
};
const context = vm.createContext({require:name=>name==='electron'?electron:require(name),
  __dirname:root, __filename:path.join(root,'main.js'), process:{platform:'linux',argv:['app'],env:{}}, console, URL});
(async()=>{
  const folder=await fsp.mkdtemp(path.join(os.tmpdir(),'markdown-reader-baseline-'));
  try {
    new vm.Script(fs.readFileSync(path.join(root,'main.js'),'utf8'),{filename:'main.js'}).runInContext(context);
    await Promise.resolve();
    assert.equal(all.length,1);
    assert.equal(all[0].loaded,path.join(root,'renderer','index.html'));
    const first=all[0], event={sender:first.webContents};
    const file=path.join(folder,'document.md');
    const write=await handlers.get('file:save')(event,{filePath:file,content:'# baseline\n保留原文'});
    assert.equal(write.filePath,file);
    const read=await handlers.get('file:read')(event,{filePath:file});
    assert.equal(read.content,'# baseline\n保留原文');
    const missing=await handlers.get('file:read')(event,{filePath:path.join(folder,'missing.md')});
    assert.match(missing.error,/ENOENT/);
    const fileMenu=menu.find(v=>v.label==='File').submenu;
    fileMenu.find(v=>v.label==='New Window').click();
    assert.equal(all.length,2);
    assert.equal(all[1].options.x,38);
    fileMenu.find(v=>v.label==='Save').click();
    assert.equal(all[1].sent.at(-1)[0],'menu:save');
    assert.equal(first.sent.length,0);
    const canceled=await handlers.get('dialog:open')(event);
    assert.equal(canceled.canceled,true);
    all[1].emit('ready-to-show'); assert.equal(all[1].shown,true);
    console.log('PASS upstream main: startup, two windows, focused menu dispatch, real file roundtrip, missing file, canceled dialog');
  } finally { await fsp.rm(folder,{recursive:true,force:true}); }
})().catch(error=>{console.error(error);process.exitCode=1;});
