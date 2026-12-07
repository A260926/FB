import Notyf from '/build/notyf.js';
const results=[];
function check(condition, name) {if (!condition) throw new Error(name); results.push(`OBS ${name}`);}
// Replace only scheduling. Every element, event and mutation below belongs to the real browser DOM.
let now=0, serial=0;
const jobs=new Map();
window.setTimeout=(fn, delay=0)=>{const id=++serial;jobs.set(id,{fn,at:now+Number(delay)});return id;};
window.clearTimeout=id=>jobs.delete(id);
function tick(to){
 for (;;) {
  const due=[...jobs].filter(([,j])=>j.at<=to).sort((a,b)=>a[1].at-b[1].at||a[0]-b[0])[0];
  if(!due)break;now=due[1].at;jobs.delete(due[0]);due[1].fn();
 }
 now=to;
}
const live=container=>[...container.querySelectorAll('.notyf__toast:not(.notyf__toast--disappear)')];
try {
 const n=new Notyf({duration:1000,dismissible:true});
 const container=document.querySelector('.notyf');
 const one=n.success('上传完成');const two=n.error({message:'连接失败',duration:0});
 check(one!==two && live(container).length===2,'success/error create distinct notifications and DOM nodes');
 check(live(container)[0].classList.contains('notyf__toast--success') && live(container)[1].classList.contains('notyf__toast--error'),'type classes resolved by production view');
 tick(100);check(document.querySelector('.notyf-announcer').textContent==='连接失败','100ms live region receives latest creation message');
 tick(1000);check(n.notifications.indexOf(one)===-1&&n.notifications.indexOf(two)!==-1&&live(container).length===1,'duration timeout removes first; duration zero remains');
 let dismissed=0;two.on('dismiss',({target})=>{check(target===two,'dismiss event preserves notification identity');dismissed++;});
 const second=live(container)[0];second.querySelector('button').dispatchEvent(new MouseEvent('click',{bubbles:true}));
 check(dismissed===1&&n.notifications.indexOf(two)===-1,'real close button removes object and fires exactly one dismiss event');
 for(const node of container.querySelectorAll('.notyf__toast--disappear'))node.dispatchEvent(new Event('animationend',{bubbles:true}));
 check(container.children.length===0,'animationend cleans exiting DOM nodes');
 const three=n.open({type:'success',message:'same',duration:0,group:'upload'});
 const four=n.open({type:'success',message:'same',duration:0,group:'upload'});
 results.push(`GAP group identity equal=${three===four}; active DOM count=${live(container).length}`);
 n.dismissAll();for(const node of [...container.children])node.dispatchEvent(new Event('animationend'));
 check(n.notifications.indexOf(three)===-1&&n.notifications.indexOf(four)===-1,'dismissAll removes both legacy notifications');
 document.querySelector('#result').textContent=`BASELINE_PASS\n${results.join('\n')}`;
} catch(error) {document.querySelector('#result').textContent=`BASELINE_FAIL\n${error.stack}`;}
