const assert=require('node:assert/strict');
(async()=>{
  const {createTable}=await import('./table.mjs');
  const {settle,scroll}=await import('./dom.mjs');
  const {byTitle,leafOrder}=await import('../fixtures/columns.mjs');
  for(const mode of ['basic','virtual']) {
    const {table}=await createTable({renderVertical:mode});
    assert.deepEqual(leafOrder(table),['id','a','b','c','d','e','z']);
    assert.equal(byTitle(table,'Inner').getParentColumn(),byTitle(table,'Left'));
    const row=table.getRow(1); let cell=row.getCell('c');
    assert.equal(cell.getValue(),'c0');
    assert.equal(table.getColumn('b').isVisible(),false);
    table.getColumn('b').show();assert.equal(table.getColumn('b').isVisible(),true);
    assert.equal(byTitle(table,'Inner').getWidth(),230);
    table.getColumn('b').hide();
    table.moveColumn('e','d',false);await settle();
    assert.deepEqual(leafOrder(table),['id','a','b','c','e','d','z']);
    assert.deepEqual(row.getCells().map(c=>c.getField()),leafOrder(table));
    assert.notEqual(row.getCell('c'),cell); cell=row.getCell('c');
    assert.equal(byTitle(table,'Right').getSubColumns()[0].getField(),'e');
    cell.edit();const input=cell.getElement().querySelector('input');assert(input);input.value='normal-edit';
    input.dispatchEvent(new Event('change'));assert.equal(cell.getValue(),'normal-edit');
    assert.equal(row.getData().c,'normal-edit');
    table.setSort('id','desc');await settle();
    assert.equal(table.getRows('active')[0].getIndex(),32);
    if(mode==='virtual'){await scroll(table,550);await scroll(table,0);}
    assert.deepEqual(table.getRow(32).getCells().map(c=>c.getField()),leafOrder(table));
    const group=byTitle(table,'Inner')._getSelf(), leaf=table.getColumn('c')._getSelf();
    assert.equal(group.modules.moveColumn.mousemove,undefined);
    assert.equal(typeof leaf.modules.moveColumn.mousemove,'function');
    assert.equal(typeof table.relocateColumn,'undefined');
    console.log('BASELINE '+mode+' nested headers, hidden width, sibling move, real editor, sorted redraw passed');
    console.log('GAP '+mode+' group drag unbound; legacy move rebuilds Cell; cross-parent tree relocation API absent');
    table.destroy();
  }
})().catch(error=>{console.error(error);process.exitCode=1;});
