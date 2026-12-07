import {applyTextInput} from '../src/input/input.js';
export async function ordinary({CodeMirror,check}) {
 const raw='A\r\nB\rC\nD';
 const plain=new CodeMirror.Doc(raw);
 check(plain.getValue()==='A\nB\nC\nD','normal normalization');
 check(JSON.stringify(plain.getValue(false))===JSON.stringify(['A','B','C','D']),'four logical lines');
 check(plain.getValue('\r\n')==='A\r\nB\r\nC\r\nD','explicit separator');
 const proposed=new CodeMirror.Doc(raw,null,0,null,null,{preserveLineSeparators:true});
 check(proposed.getValue()!==raw,'gap original separators discarded');
 check(proposed.indexFromPos({line:2,ch:0})===4,'gap fixed separator offset');
 check(proposed.getRange({line:0,ch:1},{line:2,ch:0})==='\nB\n','gap range normalized');
 const child=proposed.linkedDoc({from:1,to:3,sharedHist:true});
 check(child.firstLine()===1&&child.getValue()==='B\nC','linked range uses real Doc');
 proposed.unlinkDoc(child);
 const cm=CodeMirror(document.body,{value:plain,lineNumbers:true});
 cm.setSelection({line:1,ch:1});cm.clearHistory();
 cm.operation(()=>applyTextInput(cm,'X',0,null,'+input'));
 check(cm.getValue()==='A\nBX\nC\nD','real input applied');
 cm.undo();check(cm.getValue()==='A\nB\nC\nD','real undo');
 cm.redo();check(cm.getValue()==='A\nBX\nC\nD','real redo');
 const history=JSON.parse(JSON.stringify(cm.getHistory()));
 const copy=cm.doc.copy(true);check(copy.getValue()===cm.getValue(),'copy production');
 check(history.done.length>0&&copy.history!==cm.doc.history,'independent copied history');
 cm.getWrapperElement().remove();
}
