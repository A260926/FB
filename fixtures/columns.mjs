export function columns(){return [
  {title:'Key',field:'id',width:70,frozen:true,headerSort:false},
  {title:'Left',columns:[
    {title:'A',field:'a',width:100},
    {title:'Inner',columns:[{title:'B',field:'b',width:110,visible:false},{title:'C',field:'c',width:120,editor:'input'}]},
  ]},
  {title:'Right',columns:[{title:'D',field:'d',width:130},{title:'E',field:'e',width:140}]},
  {title:'Tail',field:'z',width:100},
];}
export function rows(){return Array.from({length:32},(_,i)=>({id:i+1,a:'a'+i,b:'b'+i,c:'c'+i,d:'d'+i,e:'e'+i,z:'z'+i}));}
export function byTitle(table,title){
  function find(cols){for(const c of cols){if(c.getDefinition().title===title)return c;const found=find(c.getSubColumns());if(found)return found;}return null;}
  return find(table.getColumns(true));
}
export function leafOrder(table){return table.getColumns().map(c=>c.getField());}
