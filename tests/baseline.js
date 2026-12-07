import printJS from '../task_support/entry.js';
import Browser from '../src/js/browser.js';
const waitFor=async f=>{for(let n=0;n<200;n++){if(f())return;await new Promise(r=>setTimeout(r,15));}throw Error('iframe preparation timed out');};
export async function run(check){
 const host=document.createElement('div');host.innerHTML=await(await fetch('/fixtures/form.html')).text();document.body.append(host);
 const source=host.querySelector('#editor'),select=host.querySelector('#status'),canvas=host.querySelector('canvas');
 select.selectedIndex=1;canvas.getContext('2d').fillStyle='#f00';canvas.getContext('2d').fillRect(0,0,8,8);
 const memo=host.querySelector('#memo');memo.value='live memo';memo.focus();memo.setSelectionRange(2,5);
 const frameId='baseline-print-frame';let printed=0,loading=0,closed=0;
 printJS({printable:source,type:'html',frameId,scanStyles:false,style:'thead{display:table-header-group}',onLoadingEnd(){loading++;},onPrintDialogClose(){closed++;}});
 await waitFor(()=>document.getElementById(frameId)?.contentDocument?.querySelector('table'));
 const frame=document.getElementById(frameId),doc=frame.contentDocument;
 frame.contentWindow.print=()=>{printed++;};
 check(doc.querySelector('#status').selectedIndex===1,'HTML path copies live single selection');
 check(doc.querySelector('canvas').getContext('2d').getImageData(1,1,1,1).data[0]===255,'HTML path copies canvas pixels');
 check(doc.querySelectorAll('thead th').length===2,'real table DOM reaches print iframe');
 check(doc.head.querySelector('style').textContent.includes('table-header-group'),'custom print style reaches iframe');
 check(source.parentNode===host&&memo.value==='live memo','source subtree and live value retained');
 await waitFor(()=>printed===1);
 check(loading===1,'existing loading callback ran once');
 window.dispatchEvent(new Event(Browser.isChrome()||Browser.isFirefox()?'focus':'mouseover'));await waitFor(()=>!frame.isConnected);
 check(closed===1,'existing browser-selected cleanup closes one iframe');
 host.remove();return 'PRINT_BASELINE_SELECT_CANVAS_IFRAME_CLEANUP_OK';
}
