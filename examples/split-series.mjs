/*
 * Example: split a recurring meeting series at the original recurrence-id
 * of one moved occurrence, then edit only the second half's title (and
 * duration) and print both halves' instances.
 *
 * Run from the repository root:
 *   node examples/split-series.mjs
 */

import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import ICAL from '../lib/ical/module.js';

const here = path.dirname(fileURLToPath(import.meta.url));
const fixturePath = path.join(here, '..', 'support', 'fixtures', 'meeting.ics');
const ics = fs.readFileSync(fixturePath, 'utf8');

const calendar = new ICAL.Component(ICAL.parse(ics));
const originalMaster = calendar.getAllSubcomponents('vevent')[0];
const firstHalf = new ICAL.Event(originalMaster);

// The cut is the ORIGINAL recurrence-id of the 2027-01-18 meeting, even
// though that single occurrence was rescheduled to 2027-01-02.
const cut = ICAL.Time.fromString('2027-01-18T09:00:00Z');
const secondHalf = firstHalf.splitAt(cut, 'meeting-planning-back-half');

// From here on the two masters are independent UIDs in the same calendar,
// so edits to the second half no longer touch the first half.
secondHalf.summary = 'Planning (second half)';
secondHalf.duration = ICAL.Duration.fromString('PT90M');

function printSeries(label, event, limit = 20) {
  console.log(`\n${label}`);
  console.log(`  UID: ${event.uid}`);
  const iterator = event.iterator();
  let count = 0;
  for (;;) {
    const occurrence = iterator.next();
    if (!occurrence || count >= limit) {
      break;
    }
    count += 1;
    const details = event.getOccurrenceDetails(occurrence);
    const exception = details.item !== event;
    const tag = exception
      ? `exception ${details.item.recurrenceId.toString()} (moved)`
      : `series master ${event.duration.toString()}`;
    console.log(
      `  ${details.startDate.toString()} -> ${details.endDate.toString()}  ` +
      `${details.item.summary}  [${tag}]`
    );
  }
  if (count === 0) {
    console.log('  (no instances)');
  }
}

console.log('Splitting meeting.ics at the original recurrence-id 2027-01-18T09:00:00Z');
console.log('New second-half UID: meeting-planning-back-half');
console.log('Updated second-half summary to "Planning (second half)" and duration to PT90M');

printSeries('First half (original UID, excludes the cut):', firstHalf);
printSeries('Second half (new UID, includes the cut):', secondHalf);

console.log('\nRemaining VEVENT UIDs in the calendar:');
for (const comp of calendar.getAllSubcomponents('vevent')) {
  const rid = comp.hasProperty('recurrence-id')
    ? ` recurrence-id=${comp.getFirstPropertyValue('recurrence-id').toString()}`
    : ' master';
  console.log(`  - ${comp.getFirstPropertyValue('uid')}${rid}`);
}
