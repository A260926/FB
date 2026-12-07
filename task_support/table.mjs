import {element,settle} from './dom.mjs';
import {columns,rows} from '../fixtures/columns.mjs';
import Tabulator from '../src/js/core/TabulatorFull.js';
export async function createTable(options={}) {
  const table=new Tabulator(element(900,220),{
    autoResize:false,height:220,renderVertical:'virtual',renderHorizontal:'basic',layout:'fitData',
    data:rows(),movableColumns:true,columns:columns(),...options,
  });
  await new Promise(resolve=>table.on('tableBuilt',resolve));await settle();
  return {table};
}
export {Tabulator};
