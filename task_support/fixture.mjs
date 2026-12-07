import fs from 'node:fs';
import {Schema} from 'prosemirror-model';
export const schema = new Schema({nodes:{
  doc:{content:'block+'},
  paragraph:{group:'block',content:'text*',attrs:{id:{default:null}}},
  blockquote:{group:'block',content:'block+',attrs:{id:{default:null}}},
  text:{group:'inline'}
}});
export function fixture(){return schema.nodeFromJSON(JSON.parse(fs.readFileSync(new URL('../fixtures/nested.json',import.meta.url))))}
export function position(doc,id){let found;doc.descendants((node,pos)=>{if(node.attrs.id===id)found=pos});if(found===undefined)throw new Error('missing node '+id);return found}
export function paragraph(text,id=null){return schema.nodes.paragraph.create({id},text?schema.text(text):null)}
