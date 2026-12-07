// Structural block moving for the note editor.
//
// A flow container is the editor root, a BLOCKQUOTE or a UL/OL; its direct
// element children are the movable units (LI inside lists). moveBlocks finds
// the deepest flow container enclosing the current browser selection, takes
// the run of consecutive units covered by the selection and swaps that run
// with the unit just before or after it. Units are relocated with
// insertBefore, never recreated, so node identity, event listeners and
// inline structure all survive the move.
const FLOW_TAGS=new Set(['BLOCKQUOTE','UL','OL']);
const LIST_TAGS=new Set(['UL','OL']);
const BLOCK_TAGS=new Set(['DIV','P','PRE','BLOCKQUOTE','UL','OL']);
// Marks a backward selection inside the bookmark inputs Squire embeds in each
// undo-stack snapshot, so undo/redo can restore the selection direction too.
const BACKWARD_MARK='data-block-move-backward';

const isFlowContainer=(root,node)=>node===root||(node.nodeType===1&&FLOW_TAGS.has(node.tagName));

const comparePoints=(document,aNode,aOffset,bNode,bOffset)=>{
  const a=document.createRange();a.setStart(aNode,aOffset);a.collapse(true);
  const b=document.createRange();b.setStart(bNode,bOffset);b.collapse(true);
  return a.compareBoundaryPoints(a.START_TO_START,b);
};

// The current browser selection when it belongs to this editor, as anchor/
// focus plus the same points in document order; null when it lies outside.
export function directedSelection(view,root){
  const selection=view.getSelection();
  if(!selection||!selection.rangeCount)return null;
  const {anchorNode,anchorOffset,focusNode,focusOffset}=selection;
  const inside=node=>!!node&&(node===root||root.contains(node));
  if(!inside(anchorNode)||!inside(focusNode))return null;
  const collapsed=anchorNode===focusNode&&anchorOffset===focusOffset;
  const backward=!collapsed&&comparePoints(root.ownerDocument,anchorNode,anchorOffset,focusNode,focusOffset)>0;
  return {anchorNode,anchorOffset,focusNode,focusOffset,collapsed,backward,
    startNode:backward?focusNode:anchorNode,startOffset:backward?focusOffset:anchorOffset,
    endNode:backward?anchorNode:focusNode,endOffset:backward?anchorOffset:focusOffset};
}

// Flow containers from the root down to the deepest one holding node.
const flowChain=(root,node)=>{
  const ancestors=[];let current=node;
  while(current&&current!==root){ancestors.unshift(current);current=current.parentNode;}
  if(current!==root)return null;
  return [root,...ancestors.filter(ancestor=>isFlowContainer(root,ancestor))];
};

// Index of the unit holding a point; a point between units belongs to the
// following unit, or to the last one at the very end of the container.
const unitIndexAtPoint=(container,units,node,offset)=>{
  if(node===container)return Math.min(offset,units.length-1);
  let unit=node;
  while(unit&&unit.parentNode!==container)unit=unit.parentNode;
  const index=unit?units.indexOf(unit):-1;
  return index<0?null:index;
};

// Index of the last covered unit. The range end is half-open: an end point
// sitting exactly at the start of a unit does not cover that unit.
const endUnitIndex=(container,units,node,offset)=>{
  let current=node,currentOffset=offset;
  while(current!==container&&currentOffset===0){
    const parent=current.parentNode;
    if(!parent)break;
    currentOffset=Array.from(parent.childNodes).indexOf(current);
    current=parent;
  }
  if(current===container)return currentOffset-1;
  let unit=current;
  while(unit&&unit.parentNode!==container)unit=unit.parentNode;
  const index=unit?units.indexOf(unit):-1;
  return index<0?null:index;
};

// The container, covered run and swap partner for one move, or null when the
// selection or structure cannot be moved as seed-note blocks.
const planMove=(root,selection,direction)=>{
  const startChain=flowChain(root,selection.startNode);
  const endChain=flowChain(root,selection.endNode);
  if(!startChain||!endChain)return null;
  let container=root;
  for(let i=0;i<startChain.length&&i<endChain.length&&startChain[i]===endChain[i];i+=1)container=startChain[i];
  const units=[];
  for(const child of Array.from(container.childNodes)){
    if(child.nodeType!==1)return null;
    units.push(child);
  }
  if(!units.length)return null;
  const isList=LIST_TAGS.has(container.tagName);
  for(const unit of units){
    if(isList?unit.tagName!=='LI':!BLOCK_TAGS.has(unit.tagName))return null;
  }
  let firstIndex,lastIndex;
  if(selection.collapsed){
    firstIndex=lastIndex=unitIndexAtPoint(container,units,selection.startNode,selection.startOffset);
  }else{
    firstIndex=unitIndexAtPoint(container,units,selection.startNode,selection.startOffset);
    lastIndex=endUnitIndex(container,units,selection.endNode,selection.endOffset);
  }
  if(firstIndex===null||lastIndex===null||firstIndex>lastIndex)return null;
  const swapIndex=direction==='up'?firstIndex-1:lastIndex+1;
  if(swapIndex<0||swapIndex>=units.length)return null;
  // Tables and non-editable islands are outside the movable format.
  for(let i=Math.min(firstIndex,swapIndex);i<=Math.max(lastIndex,swapIndex);i+=1){
    const unit=units[i];
    if(unit.tagName==='TABLE'||unit.getAttribute('contenteditable')==='false'||unit.querySelector('table,[contenteditable="false"]'))return null;
  }
  return {container,units,firstIndex,lastIndex,swapIndex};
};

// Records one fresh undo checkpoint whose bookmark carries the selection
// direction (truncating any redo tail), then lifts the bookmark back out of
// the live document. Forcing a new checkpoint keeps a move exactly one undo
// unit and preserves the pre-move directed selection for undo.
const recordCheckpoint=(editor,range,backward)=>{
  editor._isInUndoState=false;
  editor._recordUndoState(range,false);
  if(backward){
    const marker=editor.getRoot().querySelector('#'+editor.startSelectionId);
    if(marker){
      marker.setAttribute(BACKWARD_MARK,'');
      editor._undoStack[editor._undoIndex]=editor._getRawHTML();
    }
  }
  editor._getRangeAndRemoveBookmark(range);
};

const rangeFrom=(document,selection)=>{
  const range=document.createRange();
  range.setStart(selection.startNode,selection.startOffset);
  range.setEnd(selection.endNode,selection.endOffset);
  return range;
};

// Puts the live selection back on the captured anchor/focus nodes, UTF-16
// offsets and direction; moved units kept their nodes, so the points are
// still valid.
const restoreDirectedSelection=(editor,view,range,directed)=>{
  editor._lastSelection=range;
  view.getSelection().setBaseAndExtent(directed.anchorNode,directed.anchorOffset,directed.focusNode,directed.focusOffset);
};

// Moves the units covered by the current browser selection one position up
// or down within their flow container. Returns whether anything moved; on
// false the document, history, preview and selection are all untouched.
export function moveBlocks(editor,view,direction){
  if(direction!=='up'&&direction!=='down')throw new TypeError('moveBlocks direction must be "up" or "down"');
  const root=editor.getRoot();
  const selection=directedSelection(view,root);
  if(!selection)return false;
  const plan=planMove(root,selection,direction);
  if(!plan)return false;
  const range=rangeFrom(root.ownerDocument,selection);
  recordCheckpoint(editor,range,selection.backward);
  const {container,units,firstIndex,lastIndex,swapIndex}=plan;
  if(direction==='up')container.insertBefore(units[swapIndex],units[lastIndex].nextSibling);
  else container.insertBefore(units[swapIndex],units[firstIndex]);
  restoreDirectedSelection(editor,view,range,selection);
  return true;
}

// Gives the live state a directed checkpoint before Squire's undo() runs, so
// the state being left can be redone back to with its selection direction.
export function recordPendingCheckpoint(editor,view){
  if(editor._isInUndoState)return;
  const root=editor.getRoot();
  const directed=directedSelection(view,root);
  if(directed){
    const range=rangeFrom(root.ownerDocument,directed);
    recordCheckpoint(editor,range,directed.backward);
    restoreDirectedSelection(editor,view,range,directed);
  }else{
    recordCheckpoint(editor,editor.getSelection(),false);
  }
}

const LEAF_TAGS=new Set(['BR','IMG','INPUT','HR','TEXTAREA','SELECT','OBJECT','IFRAME','CANVAS','VIDEO','AUDIO']);
const canDescendInto=node=>node.nodeType===3||(node.nodeType===1&&!LEAF_TAGS.has(node.tagName));

// Moves range boundaries to equivalent positions as deep in the tree as
// possible, so a restored selection lands back on text nodes.
const moveBoundariesDown=range=>{
  let {startContainer,startOffset,endContainer,endOffset}=range;
  while(startContainer.nodeType!==3){
    let child=startContainer.childNodes[startOffset];
    if(!child||!canDescendInto(child)){
      child=startOffset?startContainer.childNodes[startOffset-1]:null;
      if(child&&child.nodeType===3){startContainer=child;startOffset=child.length;}
      break;
    }
    startContainer=child;startOffset=0;
  }
  if(endOffset){
    while(endContainer.nodeType!==3){
      const child=endContainer.childNodes[endOffset-1];
      if(!child||!canDescendInto(child))break;
      endContainer=child;
      endOffset=child.nodeType===3?child.length:child.childNodes.length;
    }
  }else{
    while(endContainer.nodeType!==3){
      const child=endContainer.firstChild;
      if(!child||!canDescendInto(child))break;
      endContainer=child;
    }
  }
  range.setStart(startContainer,startOffset);
  range.setEnd(endContainer,endOffset);
};

// Re-applies the selection direction embedded in the checkpoint that
// Squire's undo()/redo() just restored, at text-level boundaries.
export function applyCheckpointDirection(editor,view){
  const html=editor._undoStack[editor._undoIndex];
  const root=editor.getRoot();
  const directed=directedSelection(view,root);
  if(!directed)return;
  const backward=typeof html==='string'&&html.indexOf(BACKWARD_MARK)!==-1;
  const range=rangeFrom(root.ownerDocument,directed);
  moveBoundariesDown(range);
  editor._lastSelection=range.cloneRange();
  if(backward)view.getSelection().setBaseAndExtent(range.endContainer,range.endOffset,range.startContainer,range.startOffset);
  else view.getSelection().setBaseAndExtent(range.startContainer,range.startOffset,range.endContainer,range.endOffset);
}

// The move direction for an Alt+Shift+Arrow keydown, or null.
export function moveKeyDirection(event){
  if(!event.altKey||!event.shiftKey||event.ctrlKey||event.metaKey)return null;
  if(event.key==='ArrowUp')return 'up';
  if(event.key==='ArrowDown')return 'down';
  return null;
}
