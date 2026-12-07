import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import ICAL from '../lib/ical/module.js';

const fixtureUrl = new URL('./fixtures/meeting.ics', import.meta.url);
const MEETING_ICS = fs.readFileSync(fixtureUrl, 'utf8');
const CUT = '2027-01-18T09:00:00Z';
const NEW_UID = 'meeting-back-half';

function readMeetingCalendar() {
  return new ICAL.Component(ICAL.parse(MEETING_ICS));
}

function parseCalendar(ics) {
  return new ICAL.Component(ICAL.parse(ics));
}

function masterComponent(cal, uid) {
  return cal.getAllSubcomponents('vevent').find((comp) => {
    return !comp.hasProperty('recurrence-id') &&
      (uid === undefined || comp.getFirstPropertyValue('uid') === uid);
  });
}

function exceptionComponents(cal, uid) {
  return cal.getAllSubcomponents('vevent').filter((comp) => {
    return comp.hasProperty('recurrence-id') &&
      (uid === undefined || comp.getFirstPropertyValue('uid') === uid);
  });
}

/** Enumerate a finite Event expansion (RecurExpansion backed) as strings. */
function visibleDates(eventOrComponent, limit = 100) {
  const event = eventOrComponent instanceof ICAL.Event
    ? eventOrComponent
    : new ICAL.Event(eventOrComponent);
  const dates = [];
  const iterator = event.iterator();
  for (let i = 0; i < limit; i++) {
    const time = iterator.next();
    if (!time) {
      return dates;
    }
    dates.push(time.toString());
  }
  throw new Error('visibleDates exceeded its finite limit');
}

/** Take at most n instances from a (possibly infinite) Event expansion. */
function takeDates(eventOrComponent, n) {
  const event = eventOrComponent instanceof ICAL.Event
    ? eventOrComponent
    : new ICAL.Event(eventOrComponent);
  const dates = [];
  const iterator = event.iterator();
  for (let i = 0; i < n; i++) {
    const time = iterator.next();
    if (!time) {
      break;
    }
    dates.push(time.toString());
  }
  return dates;
}

/** Enumerate the raw RRULE (no EXDATE/RDATE) of a finite master. */
function rawRuleDates(component) {
  const rule = component.getFirstPropertyValue('rrule');
  const iterator = rule.iterator(component.getFirstPropertyValue('dtstart'));
  const dates = [];
  let time;
  while ((time = iterator.next())) {
    dates.push(time.toString());
    if (dates.length > 1000) {
      throw new Error('rawRuleDates walked too far');
    }
  }
  return dates;
}

/** Enumerate a RecurExpansion built directly from a component. */
function expansionDates(component) {
  const expansion = new ICAL.RecurExpansion({
    component,
    dtstart: component.getFirstPropertyValue('dtstart')
  });
  const dates = [];
  let time;
  while ((time = expansion.next())) {
    dates.push(time.toString());
    if (dates.length > 1000) {
      throw new Error('expansionDates walked too far');
    }
  }
  return dates;
}

function dateListValues(component, name) {
  return component.getAllProperties(name).flatMap((prop) => {
    return prop.getValues().map((value) => value.toString());
  }).sort();
}

test('splitAt allocates the raw COUNT 2/4 and keeps the biweekly BYDAY phase', () => {
  const cal = readMeetingCalendar();
  const masterComp = masterComponent(cal, 'meeting-old');
  const event = new ICAL.Event(masterComp);
  const cutTime = ICAL.Time.fromString(CUT);
  const cutSnapshot = cutTime.toString();
  const zoneSnapshot = cutTime.zone.tzid;

  const second = event.splitAt(cutTime, NEW_UID);

  // The caller's Time object is not modified.
  assert.equal(cutTime.toString(), cutSnapshot);
  assert.equal(cutTime.zone.tzid, zoneSnapshot);

  // The original Event still represents the first master; the returned
  // Event is the new second master in the same VCALENDAR.
  assert.ok(second instanceof ICAL.Event);
  assert.notEqual(second, event);
  assert.equal(event.component, masterComp);
  assert.equal(second.component.parent, cal);
  assert.equal(event.uid, 'meeting-old');
  assert.equal(second.uid, NEW_UID);
  assert.equal(cal.getAllSubcomponents('vevent').length, 3);

  // COUNT is split by raw RRULE generation order, not by visible count.
  const oldRule = event.component.getFirstPropertyValue('rrule');
  const newRule = second.component.getFirstPropertyValue('rrule');
  assert.equal(oldRule.freq, 'WEEKLY');
  assert.equal(oldRule.interval, 2);
  assert.deepEqual(oldRule.parts.BYDAY, ['MO', 'WE']);
  assert.equal(oldRule.count, 2);
  assert.equal(newRule.freq, 'WEEKLY');
  assert.equal(newRule.interval, 2);
  assert.deepEqual(newRule.parts.BYDAY, ['MO', 'WE']);
  assert.equal(newRule.count, 4);

  // New master DTSTART is the cut; the original DTSTART is untouched and the
  // one-hour duration is preserved on the new master.
  assert.equal(event.startDate.toString(), '2027-01-04T09:00:00Z');
  assert.equal(second.startDate.toString(), CUT);
  assert.equal(second.startDate.isDate, false);
  assert.equal(second.duration.toString(), 'PT1H');

  // The raw prefix and suffix concatenate to the original raw rule sequence,
  // including the COUNT slot consumed by the excluded 2027-01-06 instance.
  const originalRaw = rawRuleDates(masterComponent(readMeetingCalendar(), 'meeting-old'));
  assert.deepEqual(originalRaw, [
    '2027-01-04T09:00:00Z',
    '2027-01-06T09:00:00Z',
    '2027-01-18T09:00:00Z',
    '2027-01-20T09:00:00Z',
    '2027-02-01T09:00:00Z',
    '2027-02-03T09:00:00Z'
  ]);
  assert.deepEqual(
    rawRuleDates(event.component).concat(rawRuleDates(second.component)),
    originalRaw
  );

  // EXDATE/RDATE values are partitioned by their original time.
  assert.deepEqual(dateListValues(event.component, 'exdate'), ['2027-01-06T09:00:00Z']);
  assert.deepEqual(dateListValues(event.component, 'rdate'), ['2027-01-12T09:00:00Z']);
  assert.deepEqual(dateListValues(second.component, 'exdate'), []);
  assert.deepEqual(dateListValues(second.component, 'rdate'), ['2027-01-20T09:00:00Z']);

  // Visible expansions of the two halves.
  assert.deepEqual(visibleDates(event), [
    '2027-01-04T09:00:00Z',
    '2027-01-12T09:00:00Z'
  ]);
  assert.deepEqual(visibleDates(second), [
    CUT,
    '2027-01-20T09:00:00Z',
    '2027-02-01T09:00:00Z',
    '2027-02-03T09:00:00Z'
  ]);

  // Together the halves reproduce the pre-split visible set exactly.
  const originalEvent = new ICAL.Event(
    readMeetingCalendar().getAllSubcomponents('vevent')[0]
  );
  assert.deepEqual(
    visibleDates(event).concat(visibleDates(second)),
    visibleDates(originalEvent)
  );

  // Direct RecurExpansion use agrees with the Event iterators.
  assert.deepEqual(expansionDates(masterComponent(cal, 'meeting-old')), visibleDates(event));
  assert.deepEqual(expansionDates(second.component), visibleDates(second));
});

test('the moved exception at the cut changes UID but keeps RECURRENCE-ID and moved times', () => {
  const cal = readMeetingCalendar();
  const event = new ICAL.Event(masterComponent(cal, 'meeting-old'));
  const second = event.splitAt(ICAL.Time.fromString(CUT), NEW_UID);
  const cutTime = ICAL.Time.fromString(CUT);

  // Immediate exception maps are scoped to their own half.
  assert.deepEqual(Object.keys(event.exceptions), []);
  assert.deepEqual(Object.keys(second.exceptions), [CUT]);

  // The cut exception now belongs to the new UID, while its recurrence
  // identity and actual rescheduled start/end are unchanged.
  const movedComps = exceptionComponents(cal);
  assert.equal(movedComps.length, 1);
  const movedComp = movedComps[0];
  assert.equal(movedComp.getFirstPropertyValue('uid'), NEW_UID);
  assert.equal(movedComp.getFirstPropertyValue('recurrence-id').toString(), CUT);
  assert.equal(movedComp.getFirstPropertyValue('dtstart').toString(), '2027-01-02T15:00:00Z');
  assert.equal(movedComp.getFirstPropertyValue('dtend').toString(), '2027-01-02T16:00:00Z');

  const details = second.getOccurrenceDetails(cutTime);
  assert.equal(details.item.uid, NEW_UID);
  assert.equal(details.recurrenceId.toString(), CUT);
  assert.equal(details.startDate.toString(), '2027-01-02T15:00:00Z');
  assert.equal(details.endDate.toString(), '2027-01-02T16:00:00Z');
  assert.equal(details.item.summary, 'Moved meeting');
  assert.equal(details.item.component.parent, cal);

  // The original Event no longer sees the other series' exception at the cut:
  // it expands its own master and returns the old master as the item.
  const oldDetails = event.getOccurrenceDetails(ICAL.Time.fromString(CUT));
  assert.equal(oldDetails.item === event, true);
  assert.equal(oldDetails.item.uid, 'meeting-old');
  assert.equal(oldDetails.item.summary, 'Planning');
  assert.equal(oldDetails.startDate.toString(), CUT);
  assert.equal(oldDetails.endDate.toString(), '2027-01-18T10:00:00Z');

  // The Jan 12 RDATE in the first half still resolves to the old master.
  const rdateDetails = event.getOccurrenceDetails(ICAL.Time.fromString('2027-01-12T09:00:00Z'));
  assert.equal(rdateDetails.item === event, true);
  assert.equal(rdateDetails.startDate.toString(), '2027-01-12T09:00:00Z');
  assert.equal(rdateDetails.endDate.toString(), '2027-01-12T10:00:00Z');
});

test('ICS roundtrip auto-associates only same-UID exceptions for plain new Event(master)', () => {
  const cal = readMeetingCalendar();
  const event = new ICAL.Event(masterComponent(cal, 'meeting-old'));
  const second = event.splitAt(ICAL.Time.fromString(CUT), NEW_UID);
  second.summary = 'Planning — second half';

  const serialized = cal.toString();
  const reparsed = parseCalendar(serialized);
  const oldMaster = masterComponent(reparsed, 'meeting-old');
  const newMaster = masterComponent(reparsed, NEW_UID);
  assert.ok(oldMaster && newMaster);

  const reloadedOld = new ICAL.Event(oldMaster);
  const reloadedNew = new ICAL.Event(newMaster);

  // Plain construction (no strictExceptions) still scopes automatic
  // association to the matching UID after a serialize/parse cycle.
  assert.deepEqual(Object.keys(reloadedOld.exceptions), []);
  assert.deepEqual(Object.keys(reloadedNew.exceptions), [CUT]);

  const details = reloadedNew.getOccurrenceDetails(ICAL.Time.fromString(CUT));
  assert.equal(details.item.uid, NEW_UID);
  assert.equal(details.item.summary, 'Moved meeting');
  assert.equal(details.startDate.toString(), '2027-01-02T15:00:00Z');
  assert.equal(details.endDate.toString(), '2027-01-02T16:00:00Z');
  assert.equal(reloadedNew.summary, 'Planning — second half');
  assert.equal(reloadedOld.summary, 'Planning');

  // Both reloaded halves expand to the same instances as the live halves and
  // the pre-split visible series.
  assert.deepEqual(visibleDates(reloadedOld), visibleDates(event));
  assert.deepEqual(visibleDates(reloadedNew), visibleDates(second));
  const original = new ICAL.Event(readMeetingCalendar().getAllSubcomponents('vevent')[0]);
  assert.deepEqual(
    visibleDates(reloadedOld).concat(visibleDates(reloadedNew)),
    visibleDates(original)
  );

  // The serialized text carries the new UID on both the new master and the
  // moved exception, and keeps the original recurrence-id value.
  assert.match(serialized, /UID:meeting-back-half\r?\nRECURRENCE-ID:20270118T090000Z/);
  assert.match(serialized, /RECURRENCE-ID:20270118T090000Z\r?\nDTSTART:20270102T150000Z/);
});

test('explicit relateException keeps strictExceptions semantics', () => {
  const cal = readMeetingCalendar();
  const masterComp = masterComponent(cal, 'meeting-old');
  const event = new ICAL.Event(masterComp);
  event.splitAt(ICAL.Time.fromString(CUT), NEW_UID);

  const movedExceptionComp = exceptionComponents(cal, NEW_UID)[0];

  const strictOld = new ICAL.Event(masterComp, { strictExceptions: true });
  assert.throws(
    () => strictOld.relateException(movedExceptionComp),
    /attempted to relate unrelated exception/
  );
  assert.deepEqual(Object.keys(strictOld.exceptions), []);

  const lenientOld = new ICAL.Event(masterComp);
  assert.doesNotThrow(() => lenientOld.relateException(movedExceptionComp));
  assert.ok(lenientOld.exceptions[CUT] instanceof ICAL.Event);
  assert.equal(lenientOld.exceptions[CUT].uid, NEW_UID);

  // A strict Event built from the new master auto-relates its own exception.
  const newMasterComp = masterComponent(cal, NEW_UID);
  const strictNew = new ICAL.Event(newMasterComp, { strictExceptions: true });
  assert.deepEqual(Object.keys(strictNew.exceptions), [CUT]);
});

test('unrelated calendar series stays complete through split and roundtrip', () => {
  const unrelatedVevent = [
    'BEGIN:VEVENT',
    'UID:other-series',
    'DTSTART:20270301T100000Z',
    'RRULE:FREQ=DAILY;COUNT=2',
    'SUMMARY:Unrelated',
    'END:VEVENT',
    ''
  ].join('\r\n');
  const cal = parseCalendar(MEETING_ICS.replace('END:VCALENDAR', unrelatedVevent + 'END:VCALENDAR'));
  assert.equal(cal.getAllSubcomponents('vevent').length, 3);

  const meeting = new ICAL.Event(masterComponent(cal, 'meeting-old'));
  meeting.splitAt(ICAL.Time.fromString(CUT), NEW_UID);

  const otherComp = masterComponent(cal, 'other-series');
  assert.ok(otherComp);
  const other = new ICAL.Event(otherComp);
  assert.deepEqual(visibleDates(other), [
    '2027-03-01T10:00:00Z',
    '2027-03-02T10:00:00Z'
  ]);
  assert.equal(other.summary, 'Unrelated');

  const reparsed = parseCalendar(cal.toString());
  const reloadedOther = new ICAL.Event(masterComponent(reparsed, 'other-series'));
  assert.deepEqual(visibleDates(reloadedOther), [
    '2027-03-01T10:00:00Z',
    '2027-03-02T10:00:00Z'
  ]);
  assert.equal(
    reparsed.getAllSubcomponents('vevent').filter((c) => c.getFirstPropertyValue('uid') === 'other-series').length,
    1
  );
});

test('DATE VALUE=DATE monthly month-end rule splits with type and phase preserved', () => {
  const ics = [
    'BEGIN:VCALENDAR',
    'VERSION:2.0',
    'BEGIN:VEVENT',
    'UID:month-end',
    'DTSTART;VALUE=DATE:20270131',
    'DURATION:P1D',
    'RRULE:FREQ=MONTHLY;BYMONTHDAY=31;COUNT=3',
    'SUMMARY:Review',
    'END:VEVENT',
    'END:VCALENDAR'
  ].join('\r\n');
  const cal = parseCalendar(ics);
  const event = new ICAL.Event(masterComponent(cal, 'month-end'));
  const cut = ICAL.Time.fromString('2027-03-31');
  assert.equal(cut.isDate, true);

  const second = event.splitAt(cut, 'month-end-next');

  assert.equal(event.startDate.toString(), '2027-01-31');
  assert.equal(event.startDate.isDate, true);
  assert.equal(second.startDate.toString(), '2027-03-31');
  assert.equal(second.startDate.isDate, true);
  assert.equal(second.duration.toString(), 'P1D');
  assert.equal(event.component.getFirstPropertyValue('rrule').count, 1);
  assert.equal(second.component.getFirstPropertyValue('rrule').count, 2);

  assert.deepEqual(visibleDates(event), ['2027-01-31']);
  assert.deepEqual(visibleDates(second), ['2027-03-31', '2027-05-31']);

  const serialized = cal.toString();
  assert.match(serialized, /DTSTART;VALUE=DATE:20270131/);
  assert.match(serialized, /DTSTART;VALUE=DATE:20270331/);
  assert.ok(!/T\d{6}Z?/.test(serialized.replace(/RRULE[^\r\n]*/g, '')));

  const reparsed = parseCalendar(serialized);
  const e1 = new ICAL.Event(masterComponent(reparsed, 'month-end'));
  const e2 = new ICAL.Event(masterComponent(reparsed, 'month-end-next'));
  assert.equal(e1.startDate.isDate, true);
  assert.equal(e2.startDate.isDate, true);
  assert.deepEqual(visibleDates(e1), ['2027-01-31']);
  assert.deepEqual(visibleDates(e2), ['2027-03-31', '2027-05-31']);
});

test('UNTIL rule splits into COUNT prefix and UNTIL suffix preserving the end bound', () => {
  const ics = [
    'BEGIN:VCALENDAR',
    'VERSION:2.0',
    'BEGIN:VEVENT',
    'UID:until-series',
    'DTSTART:20270104T090000Z',
    'RRULE:FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,WE;UNTIL=20270203T090000Z',
    'SUMMARY:Until',
    'END:VEVENT',
    'END:VCALENDAR'
  ].join('\r\n');
  const cal = parseCalendar(ics);
  const event = new ICAL.Event(masterComponent(cal, 'until-series'));
  const second = event.splitAt(ICAL.Time.fromString(CUT), 'until-next');

  assert.equal(event.component.getFirstPropertyValue('rrule').count, 2);
  assert.equal(event.component.getFirstPropertyValue('rrule').until, null);
  const newRule = second.component.getFirstPropertyValue('rrule');
  assert.equal(newRule.count, null);
  assert.equal(newRule.until.toString(), '2027-02-03T09:00:00Z');

  assert.deepEqual(visibleDates(event), [
    '2027-01-04T09:00:00Z',
    '2027-01-06T09:00:00Z'
  ]);
  assert.deepEqual(visibleDates(second), [
    CUT,
    '2027-01-20T09:00:00Z',
    '2027-02-01T09:00:00Z',
    '2027-02-03T09:00:00Z'
  ]);

  const reparsed = parseCalendar(cal.toString());
  const e2 = new ICAL.Event(masterComponent(reparsed, 'until-next'));
  assert.deepEqual(visibleDates(e2), [
    CUT,
    '2027-01-20T09:00:00Z',
    '2027-02-01T09:00:00Z',
    '2027-02-03T09:00:00Z'
  ]);
});

test('infinite rule splits without enumerating the future and keeps the interval phase', () => {
  const ics = [
    'BEGIN:VCALENDAR',
    'VERSION:2.0',
    'BEGIN:VEVENT',
    'UID:infinite-series',
    'DTSTART:20270104T090000Z',
    'RRULE:FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,WE',
    'SUMMARY:Infinite',
    'END:VEVENT',
    'END:VCALENDAR'
  ].join('\r\n');
  const cal = parseCalendar(ics);
  const event = new ICAL.Event(masterComponent(cal, 'infinite-series'));

  const started = Date.now();
  const second = event.splitAt(ICAL.Time.fromString(CUT), 'infinite-next');
  assert.ok(Date.now() - started < 2000, 'split must not enumerate unbounded instances');

  assert.equal(event.component.getFirstPropertyValue('rrule').count, 2);
  assert.equal(second.component.getFirstPropertyValue('rrule').count, null);
  assert.equal(second.component.getFirstPropertyValue('rrule').until, null);

  assert.deepEqual(visibleDates(event, 10), [
    '2027-01-04T09:00:00Z',
    '2027-01-06T09:00:00Z'
  ]);
  // The suffix continues the original two-week Mon/Wed grid from the cut.
  assert.deepEqual(takeDates(second, 5), [
    CUT,
    '2027-01-20T09:00:00Z',
    '2027-02-01T09:00:00Z',
    '2027-02-03T09:00:00Z',
    '2027-02-15T09:00:00Z'
  ]);
});

test('multi-value EXDATE/RDATE properties and multiple RDATE properties split per value', () => {
  const ics = [
    'BEGIN:VCALENDAR',
    'VERSION:2.0',
    'BEGIN:VEVENT',
    'UID:multi',
    'DTSTART:20270101T090000Z',
    'RRULE:FREQ=DAILY;COUNT=10',
    'EXDATE:20270105T090000Z,20270108T090000Z,20270120T090000Z',
    'RDATE:20270106T090000Z',
    'RDATE:20270125T090000Z',
    'SUMMARY:Multi dates',
    'END:VEVENT',
    'END:VCALENDAR'
  ].join('\r\n');
  const cal = parseCalendar(ics);
  const event = new ICAL.Event(masterComponent(cal, 'multi'));
  const second = event.splitAt(ICAL.Time.fromString('2027-01-07T09:00:00Z'), 'multi-next');

  assert.deepEqual(dateListValues(event.component, 'exdate'), ['2027-01-05T09:00:00Z']);
  assert.deepEqual(dateListValues(second.component, 'exdate'), [
    '2027-01-08T09:00:00Z',
    '2027-01-20T09:00:00Z'
  ]);
  assert.deepEqual(dateListValues(event.component, 'rdate'), ['2027-01-06T09:00:00Z']);
  assert.deepEqual(dateListValues(second.component, 'rdate'), ['2027-01-25T09:00:00Z']);
  // The original two RDATE properties became one each on the two masters.
  assert.equal(event.component.getAllProperties('rdate').length, 1);
  assert.equal(second.component.getAllProperties('rdate').length, 1);

  assert.deepEqual(visibleDates(event), [
    '2027-01-01T09:00:00Z',
    '2027-01-02T09:00:00Z',
    '2027-01-03T09:00:00Z',
    '2027-01-04T09:00:00Z',
    '2027-01-06T09:00:00Z'
  ]);
  assert.deepEqual(visibleDates(second), [
    '2027-01-07T09:00:00Z',
    '2027-01-09T09:00:00Z',
    '2027-01-10T09:00:00Z',
    '2027-01-25T09:00:00Z'
  ]);

  const reparsed = parseCalendar(cal.toString());
  const e1 = new ICAL.Event(masterComponent(reparsed, 'multi'));
  const e2 = new ICAL.Event(masterComponent(reparsed, 'multi-next'));
  assert.deepEqual(visibleDates(e1), visibleDates(event));
  assert.deepEqual(visibleDates(e2), visibleDates(second));
});

test('invalid cuts and UID conflicts throw before mutation and the split can be retried', () => {
  const cal = readMeetingCalendar();
  const masterComp = masterComponent(cal, 'meeting-old');
  const event = new ICAL.Event(masterComp);
  const snapshot = cal.toString();

  const failingCalls = [
    ['empty uid', () => event.splitAt(ICAL.Time.fromString(CUT), '')],
    ['non-string uid', () => event.splitAt(ICAL.Time.fromString(CUT), null)],
    ['conflicting uid', () => event.splitAt(ICAL.Time.fromString(CUT), 'meeting-old')],
    ['cut not an rrule instance', () => event.splitAt(ICAL.Time.fromString('2027-01-10T09:00:00Z'), 'retry-uid')],
    ['cut is the first rrule item', () => event.splitAt(ICAL.Time.fromString('2027-01-04T09:00:00Z'), 'retry-uid')],
    ['cut is only an RDATE', () => event.splitAt(ICAL.Time.fromString('2027-01-12T09:00:00Z'), 'retry-uid')],
    ['cut type mismatch', () => event.splitAt(ICAL.Time.fromString('2027-01-18'), 'retry-uid')]
  ];

  for (const [label, call] of failingCalls) {
    assert.throws(call, Error, label + ' should throw');
    assert.equal(cal.toString(), snapshot, label + ' must not mutate the calendar');
    assert.equal(cal.getAllSubcomponents('vevent').length, 2, label + ' must not add a master');
    assert.equal(
      masterComp.getFirstPropertyValue('rrule').count,
      6,
      label + ' must not change the original COUNT'
    );
  }

  // Event query results still describe the untouched series and exception.
  const beforeRetryDetails = event.getOccurrenceDetails(ICAL.Time.fromString(CUT));
  assert.equal(beforeRetryDetails.item.uid, 'meeting-old');
  assert.equal(beforeRetryDetails.item.summary, 'Moved meeting');
  assert.equal(beforeRetryDetails.startDate.toString(), '2027-01-02T15:00:00Z');
  assert.deepEqual(visibleDates(event), [
    '2027-01-04T09:00:00Z',
    '2027-01-12T09:00:00Z',
    CUT,
    '2027-01-20T09:00:00Z',
    '2027-02-01T09:00:00Z',
    '2027-02-03T09:00:00Z'
  ]);

  // The same Event/calendar can now be split successfully.
  const second = event.splitAt(ICAL.Time.fromString(CUT), 'retry-success');
  assert.ok(second instanceof ICAL.Event);
  assert.equal(second.uid, 'retry-success');
  assert.equal(cal.getAllSubcomponents('vevent').length, 3);
  assert.deepEqual(Object.keys(event.exceptions), []);
  assert.deepEqual(Object.keys(second.exceptions), [CUT]);
});

test('out-of-scope rule and time shapes throw before any mutation', () => {
  const cases = [
    ['multiple RRULEs', [
      'BEGIN:VCALENDAR', 'VERSION:2.0', 'BEGIN:VEVENT', 'UID:scope-1',
      'DTSTART:20270101T090000Z',
      'RRULE:FREQ=DAILY;COUNT=5',
      'RRULE:FREQ=WEEKLY;COUNT=5',
      'SUMMARY:x', 'END:VEVENT', 'END:VCALENDAR'
    ].join('\r\n'), '2027-01-03T09:00:00Z'],
    ['YEARLY frequency', [
      'BEGIN:VCALENDAR', 'VERSION:2.0', 'BEGIN:VEVENT', 'UID:scope-2',
      'DTSTART:20270101T090000Z', 'RRULE:FREQ=YEARLY;COUNT=3',
      'SUMMARY:x', 'END:VEVENT', 'END:VCALENDAR'
    ].join('\r\n'), '2028-01-01T09:00:00Z'],
    ['BYHOUR rule part', [
      'BEGIN:VCALENDAR', 'VERSION:2.0', 'BEGIN:VEVENT', 'UID:scope-3',
      'DTSTART:20270101T090000Z', 'RRULE:FREQ=DAILY;BYHOUR=9;COUNT=5',
      'SUMMARY:x', 'END:VEVENT', 'END:VCALENDAR'
    ].join('\r\n'), '2027-01-03T09:00:00Z'],
    ['TZID DTSTART', [
      'BEGIN:VCALENDAR', 'VERSION:2.0', 'BEGIN:VEVENT', 'UID:scope-4',
      'DTSTART;TZID=America/New_York:20270101T090000',
      'RRULE:FREQ=DAILY;COUNT=5', 'SUMMARY:x', 'END:VEVENT', 'END:VCALENDAR'
    ].join('\r\n'), '2027-01-03T09:00:00Z'],
    ['floating DTSTART', [
      'BEGIN:VCALENDAR', 'VERSION:2.0', 'BEGIN:VEVENT', 'UID:scope-5',
      'DTSTART:20270101T090000', 'RRULE:FREQ=DAILY;COUNT=5',
      'SUMMARY:x', 'END:VEVENT', 'END:VCALENDAR'
    ].join('\r\n'), '2027-01-03T09:00:00'],
    ['PERIOD RDATE', [
      'BEGIN:VCALENDAR', 'VERSION:2.0', 'BEGIN:VEVENT', 'UID:scope-6',
      'DTSTART:20270101T090000Z', 'RRULE:FREQ=DAILY;COUNT=5',
      'RDATE:20270106T090000Z/20270106T100000Z',
      'SUMMARY:x', 'END:VEVENT', 'END:VCALENDAR'
    ].join('\r\n'), '2027-01-03T09:00:00Z'],
    ['RANGE THISANDFUTURE exception', [
      'BEGIN:VCALENDAR', 'VERSION:2.0', 'BEGIN:VEVENT', 'UID:scope-7',
      'DTSTART:20270101T090000Z', 'RRULE:FREQ=DAILY;COUNT=10',
      'SUMMARY:x', 'END:VEVENT',
      'BEGIN:VEVENT', 'UID:scope-7',
      'RECURRENCE-ID;RANGE=THISANDFUTURE:20270103T090000Z',
      'DTSTART:20270103T100000Z', 'SUMMARY:y', 'END:VEVENT',
      'END:VCALENDAR'
    ].join('\r\n'), '2027-01-05T09:00:00Z'],
    ['EXDATE excludes the cut', [
      'BEGIN:VCALENDAR', 'VERSION:2.0', 'BEGIN:VEVENT', 'UID:scope-8',
      'DTSTART:20270101T090000Z', 'RRULE:FREQ=DAILY;COUNT=10',
      'EXDATE:20270103T090000Z', 'SUMMARY:x', 'END:VEVENT', 'END:VCALENDAR'
    ].join('\r\n'), '2027-01-03T09:00:00Z'],
    ['no visible instance before cut', [
      'BEGIN:VCALENDAR', 'VERSION:2.0', 'BEGIN:VEVENT', 'UID:scope-9',
      'DTSTART:20270101T090000Z', 'RRULE:FREQ=DAILY;COUNT=3',
      'EXDATE:20270101T090000Z', 'EXDATE:20270102T090000Z',
      'SUMMARY:x', 'END:VEVENT', 'END:VCALENDAR'
    ].join('\r\n'), '2027-01-03T09:00:00Z']
  ];

  for (const [label, ics, cut] of cases) {
    const cal = parseCalendar(ics);
    const event = new ICAL.Event(masterComponent(cal));
    const snapshot = cal.toString();
    assert.throws(
      () => event.splitAt(ICAL.Time.fromString(cut), 'scope-new-uid'),
      Error,
      label + ' must be rejected'
    );
    assert.equal(cal.toString(), snapshot, label + ' must leave the calendar unchanged');
    assert.equal(
      cal.getAllSubcomponents('vevent').length,
      ics.includes('RECURRENCE-ID') ? 2 : 1,
      label + ' must not add components'
    );
  }

  // The EXDATE-excluded-cut calendar is still splittable at another cut.
  const exdatedCal = parseCalendar(cases[7][1]);
  const exdatedEvent = new ICAL.Event(masterComponent(exdatedCal));
  const recovered = exdatedEvent.splitAt(ICAL.Time.fromString('2027-01-04T09:00:00Z'), 'scope-8-ok');
  assert.equal(recovered.uid, 'scope-8-ok');
  assert.deepEqual(visibleDates(exdatedEvent), [
    '2027-01-01T09:00:00Z',
    '2027-01-02T09:00:00Z'
  ]);
});
