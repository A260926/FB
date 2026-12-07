import {createWorkspace} from './workspace.js';
const inputs=await(await fetch('/fixtures/documents.json')).json(),ws=window.workspace=createWorkspace(inputs);
const root=document.getElementById('documents'),status=document.getElementById('status');
function render(){root.replaceChildren();for(const [id,d]of ws.documents){
 const panel=document.createElement('section'),label=document.createElement('pre');label.textContent=JSON.stringify(d.model,null,2);panel.append(label);
 for(const [name,action]of [['Edit',()=>d.edit(id+'-1',d.card(id+'-1').title+'!',30,40)],['Undo',()=>ws.undo(id)],['Redo',()=>ws.redo(id)]]){
  const b=document.createElement('button');b.textContent=name;b.onclick=()=>{try{status.textContent=String(action());}catch(e){status.textContent=e.message;}render();};panel.append(b);
 }root.append(panel);
}}
ws.subscribe(render);document.getElementById('linked').onclick=()=>{try{ws.transaction('linked A+B',()=>{
 ws.document('A').edit('A-1','linked A',50,60);ws.document('B').edit('B-1','linked B',70,80);
});status.textContent='linked';}catch(e){status.textContent=e.message;}render();};render();
