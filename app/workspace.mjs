export async function createWorkspace(container, additionalModules = []) {
 const modeler = new window.BpmnJS({container,additionalModules});
 await modeler.createDiagram();
 const reg=modeler.get('elementRegistry'), modeling=modeler.get('modeling'), canvas=modeler.get('canvas');
 const start=reg.getAll().find(e=>e.type==='bpmn:StartEvent'), root=canvas.getRootElement();
 const a=modeling.createShape({type:'bpmn:Task'},{x:320,y:180},root);
 const b=modeling.createShape({type:'bpmn:Task'},{x:500,y:180},root);
 const end=modeling.createShape({type:'bpmn:EndEvent'},{x:680,y:180},root);
 modeling.updateProperties(a,{name:'Review'});modeling.updateProperties(b,{name:'Approve'});
 const inbound=modeling.connect(start,a), inner=modeling.connect(a,b), outbound=modeling.connect(b,end);
 canvas.zoom('fit-viewport');
 return {modeler,root,start,a,b,end,inbound,inner,outbound};
}
