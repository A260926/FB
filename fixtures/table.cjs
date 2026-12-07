require('../tools/register.cjs');
const {createTable, getCoreRowModel, functionalUpdate} = require('../packages/table-core/src/index.ts');
exports.makeTable = function () {
  const columns = [{id:'metrics', columns:[
    {accessorKey:'a', size:100, minSize:80, maxSize:110},
    {accessorKey:'b', size:100, minSize:60, maxSize:300},
    {accessorKey:'c', size:100, minSize:50, maxSize:300},
    {accessorKey:'locked', size:80, minSize:80, maxSize:80, enableResizing:false},
    {accessorKey:'ghost', size:60, minSize:30, maxSize:200}
  ]}];
  const table = createTable({data:[{a:1,b:2,c:3,locked:4,ghost:5}], columns,
    state:{}, renderFallbackValue:null, getCoreRowModel:getCoreRowModel(),
    onStateChange: updater => table.setOptions(old => ({...old, state:functionalUpdate(updater, old.state)}))});
  table.setOptions(old => ({...old, state:{...table.initialState,
    columnPinning:{left:['a'],right:['c']}, columnVisibility:{ghost:false},
    columnOrder:['locked','b','c','a','ghost']}}));
  return table;
};
