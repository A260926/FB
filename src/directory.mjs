const people=[{id:'li',label:'李明'},{id:'lin',label:'林岚'},{id:'wang',label:'王青'}];
export async function suggestPeople(query,{signal}={}) {
 if(signal?.aborted)throw new DOMException('Aborted','AbortError');
 return people.filter(p=>p.id.startsWith(query)||p.label.includes(query)).map(p=>({...p}));
}
