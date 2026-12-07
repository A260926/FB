import flatpickr from '../.build/src/index.js';
import rangePlugin from '../.build/src/plugins/rangePlugin.js';
export {flatpickr,rangePlugin};
export function createRange(options={}){
 const root=document.createElement('section');root.innerHTML='<label>Start <input class="start"></label><label>End <input class="end"></label><output></output>';document.body.append(root);
 const first=root.querySelector('.start'),second=root.querySelector('.end'),output=root.querySelector('output');
 const fp=flatpickr(first,{enableTime:true,time_24hr:true,dateFormat:'Y-m-d H:i',allowInput:true,disableMobile:true,inline:true,...options,plugins:[rangePlugin({input:second})]});
 function display(){output.textContent=JSON.stringify({values:[first.value,second.value],iso:fp.selectedDates.map(d=>d.toISOString()),duration:fp.selectedDates.length===2?fp.selectedDates[1]-fp.selectedDates[0]:null});}
 fp.config.onValueUpdate.push(display);fp.config.onChange.push(display);display();
 return {fp,first,second,root,output,display};
}
