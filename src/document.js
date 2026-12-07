import EventBus from '../lib/core/EventBus.js';
import CommandStack from '../lib/command/CommandStack.js';
import CommandInterceptor from '../lib/command/CommandInterceptor.js';
export function createDocument(input,publish=()=>{}) {
 const model={id:input.id,cards:input.cards.map(c=>({...c}))},eventBus=new EventBus(),stack=new CommandStack(eventBus),trace=[];
 function card(id){const c=model.cards.find(c=>c.id===id);if(!c)throw Error('MissingCard');return c;}
 stack.register('card.title',{
  execute(ctx){const c=card(ctx.id);ctx.previous=c.title;c.title=ctx.title;trace.push('title:'+model.id);return c;},
  revert(ctx){const c=card(ctx.id);c.title=ctx.previous;trace.push('untitle:'+model.id);return c;}
 });
 stack.register('card.move',{
  execute(ctx){const c=card(ctx.id);ctx.before={x:c.x,y:c.y};c.x=ctx.x;c.y=ctx.y;trace.push('move:'+model.id);return c;},
  revert(ctx){const c=card(ctx.id);Object.assign(c,ctx.before);trace.push('unmove:'+model.id);return c;}
 });
 stack.register('card.revision',{
  execute(ctx){const c=card(ctx.id);ctx.old=c.revision;c.revision++;trace.push('revision:'+model.id);return c;},
  revert(ctx){const c=card(ctx.id);c.revision=ctx.old;trace.push('unrevision:'+model.id);return c;}
 });
 stack.register('card.edit',{
  preExecute(ctx){stack.execute('card.title',ctx);},execute(ctx){trace.push('edit:'+model.id);return card(ctx.id);},
  postExecute(ctx){stack.execute('card.move',ctx);},revert(ctx){trace.push('unedit:'+model.id);return card(ctx.id);}
 });
 const interceptor=new CommandInterceptor(eventBus);
 interceptor.postExecuted('card.edit',ctx=>stack.execute('card.revision',{id:ctx.id}),true);
 eventBus.on('elements.changed',({elements})=>publish(model.id,elements));
 return {model,stack,eventBus,trace,card,
  rename(id,title){if(typeof title!=='string'||!title.trim())throw Error('InvalidTitle');stack.execute('card.title',{id,title});},
  edit(id,title,x,y){if(!Number.isFinite(x)||!Number.isFinite(y))throw Error('InvalidPosition');stack.execute('card.edit',{id,title,x,y});}
 };
}
