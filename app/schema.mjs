import {Schema} from './deps.mjs';
export const schema = new Schema({
  nodes: {
    doc: {content:'block+'},
    paragraph: {content:'inline*', group:'block', attrs:{role:{default:'body'}},
      parseDOM:[{tag:'p',getAttrs:el=>({role:el.dataset.role || 'body'})}],
      toDOM:node=>['p',{'data-role':node.attrs.role},0]},
    blockquote: {content:'block+',group:'block',parseDOM:[{tag:'blockquote'}],toDOM:()=>['blockquote',0]},
    tag: {inline:true,group:'inline',atom:true,attrs:{id:{},label:{}},
      parseDOM:[{tag:'span[data-tag]',getAttrs:el=>({id:el.dataset.tag,label:el.textContent})}],
      toDOM:node=>['span',{'data-tag':node.attrs.id,contenteditable:'false',class:'tag'},node.attrs.label]},
    text: {group:'inline'}
  },
  marks:{strong:{parseDOM:[{tag:'strong'}],toDOM:()=>['strong',0]}}
});
