export function assert(v,msg){if(!v)throw new Error(msg);}
export const key=async(name,ctrl=false)=>{tree.element.dispatchEvent(new KeyboardEvent('keydown',{key:name,ctrlKey:ctrl,bubbles:true,cancelable:true}));await settle();};
