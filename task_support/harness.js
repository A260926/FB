window.Checks=(()=>{let checks=0;return {check(value,label){if(!value)throw Error(label);checks++;},equal(a,b,label){if(JSON.stringify(a)!==JSON.stringify(b))throw Error(label+': '+JSON.stringify(a)+' !== '+JSON.stringify(b));checks++;},count(){return checks;}}})();
window.finish=(ok,detail)=>{const p=document.createElement('pre');p.id='task-result';p.textContent=JSON.stringify({ok,detail,checks:Checks.count()});document.body.append(p);};
window.addEventListener('error',e=>finish(false,String(e.error||e.message)));
window.emit=(el,type,more={})=>{const e=new Event(type,{bubbles:true});Object.assign(e,more);el.dispatchEvent(e);};
window.day=d=>d?[d.getFullYear(),d.getMonth()+1,d.getDate()].join('-'):null;
