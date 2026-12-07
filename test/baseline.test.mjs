import test from 'node:test';
import assert from 'node:assert/strict';
import {openCalendar} from '../support/dom.mjs';
test('hidden weekdays and unchanged all-day event range', async()=>{
 const ctx=openCalendar({defaultView:'month',defaultDate:'2026-12-04',weekends:false,events:[]});
 try{
  const view=ctx.cal.instantiateView('month');
  assert.equal(view.isHiddenDay(0),true);assert.equal(view.isHiddenDay(6),true);assert.equal(view.isHiddenDay(1),false);
  assert.equal(view.skipHiddenDays(ctx.cal.moment('2026-12-05')).format('YYYY-MM-DD'),'2026-12-07');
  const source=new ctx.FC.EventSource(ctx.cal);
  const def=ctx.FC.SingleEventDef.parse({id:'A',start:'2026-12-04',end:'2026-12-08',allDay:true},source);
  assert.equal(def.dateProfile.start.format('YYYY-MM-DD'),'2026-12-04');
  assert.equal(def.dateProfile.end.format('YYYY-MM-DD'),'2026-12-08');
  assert.equal(def.dateProfile.end.diff(def.dateProfile.start,'days'),4);
  console.log('BASELINE weekend-hidden=true skip=2026-12-07 stored-range=2026-12-04/2026-12-08');
 }finally{await ctx.close();}
});
test('existing date mutation and exact undo through EventManager', async()=>{
 const ctx=openCalendar({defaultDate:'2026-12-04',weekends:false,events:[{id:'A',start:'2026-12-04',end:'2026-12-08',allDay:true}]});
 try{
  const manager=ctx.cal.eventManager;
  await manager.requestEvents(ctx.cal.moment('2026-12-01'),ctx.cal.moment('2027-01-01'),false);
  const [def]=manager.getEventDefsById('A');
  assert.ok(def);
  const initial=def.dateProfile;
  const dateMutation=new ctx.FC.EventDefDateMutation();dateMutation.setDateDelta(ctx.window.moment.duration(1,'days'));
  const mutation=new ctx.FC.EventDefMutation();mutation.setDateMutation(dateMutation);
  const undo=manager.mutateEventsWithId('A',mutation);
  assert.equal(def.dateProfile.start.format('YYYY-MM-DD'),'2026-12-05');assert.equal(def.dateProfile.end.format('YYYY-MM-DD'),'2026-12-09');
  undo();assert.equal(def.dateProfile,initial);
  console.log('BASELINE calendar-day-move=2026-12-05/2026-12-09 undo=original-profile');
 }finally{await ctx.close();}
});
