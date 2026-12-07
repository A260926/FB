import {createGrid} from '../examples/workbench.mjs';
export async function run(check){
 const r=createGrid();const {sheet,data,select,key}=r;
 check(sheet.tableEl.el instanceof HTMLCanvasElement,'real canvas table mounted');
 check(sheet.tableEl.el.width>0&&sheet.tableEl.el.height>0,'canvas has real render dimensions');
 check(sheet.overlayerEl.el.isConnected,'real DOM selection overlay mounted');
 check(getComputedStyle(sheet.overlayerEl.el).position==='absolute','upstream production CSS applied to selection overlay');
 check(data.merges.getData().includes('B2:C3'),'production merge model loaded');
 check(data.getCell(1,1).merge.join(',')==='1,1','anchor merge metadata loaded');
 check(sheet.focusing===true,'real click enables sheet keyboard handling');
 select(2,0);key('ArrowRight',39);
 check(sheet.selector.range.toString()==='B2:C3','ArrowRight enters full merged range');
 check(data.selector.ri===2&&data.selector.ci===1,'baseline witness: active data coordinate remains covered B3');
 select(2,3);key('ArrowLeft',37);
 check(sheet.selector.range.toString()==='B2:C3','ArrowLeft enters merged range');
 key('ArrowLeft',37);
 check(sheet.selector.range.toString()==='B2:C3','baseline witness: second ArrowLeft remains stuck in merge');
 select(6,0);data.pasteFromText('one\ttwo\nthree\tfour');
 check(data.getCell(6,0).text==='one'&&data.getCell(7,1).text==='four','production TSV matrix writes ordinary cells');
 check(data.history.canUndo(),'text paste recorded in production history');
 sheet.undo();check(!data.getCell(6,0)?.text,'real Sheet.undo restores original cells');
 sheet.redo();check(data.getCell(7,1).text==='four','real Sheet.redo restores pasted matrix');
 check(data.merges.getData().includes('B2:C3'),'ordinary paste undo redo retains merges');
 check(data.freeze[0]===1&&data.freeze[1]===1,'freeze state retained through render and history');
}
