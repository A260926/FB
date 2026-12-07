const {computePosition,offset,shift}=globalThis.FloatingUIDOM;
export function createInspector(anchor,panel){
  let opened=false;
  async function position(){
    if(!opened)return;
    const result=await computePosition(anchor,panel,{placement:'bottom-start',strategy:'fixed',middleware:[offset(8),shift({padding:8})]});
    if(!opened)return;
    panel.style.left=`${result.x}px`;panel.style.top=`${result.y}px`;
    panel.dataset.placement=result.placement;
    return result;
  }
  return {anchor,panel,get opened(){return opened;},async open(){opened=true;panel.hidden=false;return position();},position,
    close(){opened=false;panel.hidden=true;},destroy(){opened=false;panel.remove();}};
}
