import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import ICAL from '../lib/ical/module.js';
function readMeeting() {
  return new ICAL.Component(ICAL.parse(fs.readFileSync(new URL('./fixtures/meeting.ics', import.meta.url), 'utf8')));
}
function all(iterator, limit = 50) {
  const dates=[];
  for(let i=0;i<limit;i++) {
    const time=iterator.next();
    if(!time) return dates;
    dates.push(time.toString());
  }
  throw new Error('fixture exceeded finite recurrence limit');
}
test('existing raw COUNT differs from merged visible set with explicit dates and exclusions',()=>{
  const cal=readMeeting(), comp=cal.getAllSubcomponents('vevent')[0];
  const event=new ICAL.Event(comp);
  const raw=all(comp.getFirstPropertyValue('rrule').iterator(event.startDate));
  assert.deepEqual(raw,['2027-01-04T09:00:00Z','2027-01-06T09:00:00Z','2027-01-18T09:00:00Z','2027-01-20T09:00:00Z','2027-02-01T09:00:00Z','2027-02-03T09:00:00Z']);
  const visible=all(event.iterator());
  assert.deepEqual(visible,['2027-01-04T09:00:00Z','2027-01-12T09:00:00Z','2027-01-18T09:00:00Z','2027-01-20T09:00:00Z','2027-02-01T09:00:00Z','2027-02-03T09:00:00Z']);
  assert.equal(cal.getAllSubcomponents('vevent').length,2);
  console.log('normal: raw COUNT consumes excluded instance; RDATE union deduplicates');
});
test('existing moved exception retains original recurrence identity through calendar serialization',()=>{
  const cal=readMeeting(), event=new ICAL.Event(cal.getAllSubcomponents('vevent')[0]);
  const rid=ICAL.Time.fromString('2027-01-18T09:00:00Z');
  const detail=event.getOccurrenceDetails(rid);
  assert.equal(detail.recurrenceId.toString(),'2027-01-18T09:00:00Z');
  assert.equal(detail.startDate.toString(),'2027-01-02T15:00:00Z');
  assert.equal(detail.endDate.toString(),'2027-01-02T16:00:00Z');
  assert.equal(detail.item.summary,'Moved meeting');
  assert.equal(detail.item.component.parent,cal);
  const reparsed=new ICAL.Component(ICAL.parse(cal.toString()));
  const reloaded=new ICAL.Event(reparsed.getAllSubcomponents('vevent')[0],{strictExceptions:true});
  assert.deepEqual(all(reloaded.iterator()),all(event.iterator()));
  assert.equal(reloaded.getOccurrenceDetails(rid).startDate.toString(),detail.startDate.toString());
  console.log('normal: recurrence-id and moved start remain distinct after ICS roundtrip');
});
test('existing DATE monthly recurrence skips absent month days and keeps value type',()=>{
  const cal=new ICAL.Component(ICAL.parse('BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VEVENT\r\nUID:month-end\r\nDTSTART;VALUE=DATE:20270131\r\nDURATION:P1D\r\nRRULE:FREQ=MONTHLY;COUNT=3\r\nSUMMARY:Review\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n'));
  const ev=new ICAL.Event(cal.getFirstSubcomponent('vevent'));
  assert.equal(ev.startDate.isDate,true);
  assert.deepEqual(all(ev.iterator()),['2027-01-31','2027-03-31','2027-05-31']);
  assert.equal(ev.duration.toString(),'P1D');
  console.log('normal: monthly DATE phase skips missing 31st without consuming COUNT');
  console.log('scope: splitAt API type at baseline:',typeof ev.splitAt);
});
