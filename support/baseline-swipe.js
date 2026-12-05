import SwipeCommandsMixin from '../src/base/SwipeCommandsMixin.js';
import TouchSwipeMixin from '../src/base/TouchSwipeMixin.js';
import ListBox from '../src/base/ListBox.js';
import {setState,state,swipeStart,swipeLeft,swipeLeftTransitionEnd,ids,defaultState} from '../src/base/internal.js';
class BaselineSwipe extends SwipeCommandsMixin(TouchSwipeMixin(ListBox)) {
 get [defaultState]() {return Object.assign({}, super[defaultState], {swipeLeftFollowsThrough:true,swipeLeftRemovesItem:true});}
 [swipeLeftTransitionEnd]() {this.completed=(this.completed||0)+1;}
}
customElements.define('baseline-swipe',BaselineSwipe);
const frame=()=>new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)));
describe('upstream synchronous swipe production path',()=>{
 it('projects rows, reveals command geometry and calls completion hook',async()=>{
  const list=new BaselineSwipe();list.style.cssText='position:relative;width:300px;height:200px';
  list.innerHTML='<div style="display:block;height:40px">A</div><div style="display:block;height:40px">B</div>';
  document.querySelector('#container').append(list);await frame();
  assert.equal(list.items.length,2);
  const row=list.items[0],rect=row.getBoundingClientRect();
  list[swipeStart](rect.left+120,rect.top+20);list[setState]({swipeFraction:-0.6});await frame();
  assert.equal(list[state].swipeItem,row);assert.equal(row.style.transform,'translateX(-60%)');
  assert.closeTo(parseFloat(list[ids].rightCommandContainer.style.width),rect.width*0.6,1);
  list[swipeLeft]();list[setState]({swipeFraction:null});await frame();
  assert.isTrue(list[state].swipeLeftCommitted);
  list[ids].rightCommandContainer.dispatchEvent(new TransitionEvent('transitionend',{propertyName:'width'}));await frame();
  assert.equal(list.completed,1);assert.isNull(list[state].swipeItem);list.remove();
 });
});
