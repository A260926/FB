import Spreadsheet from '../.build/src/index.js';
export {Spreadsheet};
const style=document.createElement('link');style.rel='stylesheet';style.href=new URL('../styles/xspreadsheet.css',import.meta.url).href;
await new Promise((resolve,reject)=>{style.onload=resolve;style.onerror=()=>reject(Error('Production stylesheet failed to load'));document.head.append(style);});
export const fixture={name:'Merged',freeze:'B2',merges:['B2:C3','E2:E4'],rows:{len:20,0:{cells:{0:{text:'A1'},2:{text:'C1'}}},1:{cells:{1:{text:'header',merge:[1,1]},4:{text:'vertical',merge:[2,0]},3:{text:'D2'}}},2:{cells:{0:{text:'A3'},3:{text:'D3'}}},3:{cells:{2:{text:'C4'}}}},cols:{len:10}};
export function createGrid(){
 const root=document.createElement('div');document.body.append(root);
 const grid=new Spreadsheet(root,{showToolbar:false,showBottomBar:false,showContextmenu:false,view:{height:()=>440,width:()=>900},row:{len:20,height:25},col:{len:10,width:80,indexWidth:60,minWidth:60}});
 grid.loadData(JSON.parse(JSON.stringify(fixture)));
 const sheet=grid.sheet;
 function select(ri,ci){sheet.selector.set(ri,ci);sheet.table.render();}
 function key(key,keyCode,extra={}){window.dispatchEvent(new KeyboardEvent('keydown',{key,keyCode,which:keyCode,bubbles:true,cancelable:true,...extra}));}
 function focus(){sheet.overlayerEl.el.dispatchEvent(new MouseEvent('click',{bubbles:true}));}
 focus();return {grid,sheet,data:sheet.data,root,select,key,focus};
}
