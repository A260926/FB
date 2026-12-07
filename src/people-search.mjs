export async function lookupPeople(query,suggest,results){
 const people=await suggest(query,{});results.replaceChildren();
 for(const person of people){const row=results.ownerDocument.createElement('li');row.dataset.id=person.id;row.textContent=person.label;results.append(row);}
 return people;
}
