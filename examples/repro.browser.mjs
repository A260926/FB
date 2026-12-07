export default async function(){
 await tree.findKey('tail').setActive();tree.findKey('leaf-2').setFocus();tree.setFocus();tree.element.scrollTop=0;await new Promise(r=>setTimeout(r,150));await settle();
 const before=snapshot();tree.element.scrollTop=2200;await new Promise(r=>setTimeout(r,150));await settle();
 const offscreen=snapshot();await tree.findKey('branch').setExpanded(false,{immediate:true});await settle();
 return {before,offscreen,collapsed:snapshot()};
}
