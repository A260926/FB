/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/.
 * Portions Copyright (C) Philipp Kewisch */

import { binsearchInsert, clone } from "./helpers.js";
import Component from "./component.js";
import Property from "./property.js";
import Timezone from "./timezone.js";
// needed for typescript type resolution
// eslint-disable-next-line no-unused-vars
import Time from "./time.js";
// eslint-disable-next-line no-unused-vars
import Duration from "./duration.js";
import RecurExpansion from "./recur_expansion.js";

/**
 * This lets typescript resolve our custom types in the
 * generated d.ts files (jsdoc typedefs are converted to typescript types).
 * Ignore prevents the typedefs from being documented more than once.
 * @ignore
 * @typedef {import("./types.js").frequencyValues} frequencyValues
 * Imports the 'frequencyValues' type from the "types.js" module
 * @typedef {import("./types.js").occurrenceDetails} occurrenceDetails
 * Imports the 'occurrenceDetails' type from the "types.js" module
 */

/**
 * ICAL.js is organized into multiple layers. The bottom layer is a raw jCal
 * object, followed by the component/property layer. The highest level is the
 * event representation, which this class is part of. See the
 * {@tutorial layers} guide for more details.
 *
 * @memberof ICAL
 */
class Event {
  /**
   * Creates a new ICAL.Event instance.
   *
   * @param {Component=} component              The ICAL.Component to base this event on
   * @param {Object} [options]                  Options for this event
   * @param {Boolean=} options.strictExceptions  When true, will verify exceptions are related by
   *                                              their UUID
   * @param {Array<Component|Event>=} options.exceptions
   *          Exceptions to this event, either as components or events. If not
   *            specified exceptions will automatically be set in relation of
   *            component's parent
   */
  constructor(component, options) {
    if (!(component instanceof Component)) {
      options = component;
      component = null;
    }

    if (component) {
      this.component = component;
    } else {
      this.component = new Component('vevent');
    }

    this._rangeExceptionCache = Object.create(null);
    this.exceptions = Object.create(null);
    this.rangeExceptions = [];

    if (options && options.strictExceptions) {
      this.strictExceptions = options.strictExceptions;
    }

    if (options && options.exceptions) {
      options.exceptions.forEach(this.relateException, this);
    } else if (this.component.parent && !this.isRecurrenceException()) {
      this.component.parent.getAllSubcomponents('vevent').forEach(function(event) {
        if (event.hasProperty('recurrence-id') &&
            event.getFirstPropertyValue('uid') === this.uid) {
          // Automatic association only picks up exceptions that share this
          // event's UID. Explicitly relating an exception with a different
          // UID still honors strictExceptions in relateException.
          this.relateException(event);
        }
      }, this);
    }
  }


  static THISANDFUTURE = 'THISANDFUTURE';

  /**
   * List of related event exceptions.
   *
   * @type {Event[]}
   */
  exceptions = null;

  /**
   * When true, will verify exceptions are related by their UUID.
   *
   * @type {Boolean}
   */
  strictExceptions = false;

  /**
   * Relates a given event exception to this object.  If the given component
   * does not share the UID of this event it cannot be related and will throw
   * an exception.
   *
   * If this component is an exception it cannot have other exceptions
   * related to it.
   *
   * @param {Component|Event} obj       Component or event
   */
  relateException(obj) {
    if (this.isRecurrenceException()) {
      throw new Error('cannot relate exception to exceptions');
    }

    if (obj instanceof Component) {
      obj = new Event(obj);
    }

    if (this.strictExceptions && obj.uid !== this.uid) {
      throw new Error('attempted to relate unrelated exception');
    }

    let id = obj.recurrenceId.toString();

    // we don't sort or manage exceptions directly
    // here the recurrence expander handles that.
    this.exceptions[id] = obj;

    // index RANGE=THISANDFUTURE exceptions so we can
    // look them up later in getOccurrenceDetails.
    if (obj.modifiesFuture()) {
      let item = [
        obj.recurrenceId.toUnixTime(), id
      ];

      // we keep them sorted so we can find the nearest
      // value later on...
      let idx = binsearchInsert(
        this.rangeExceptions,
        item,
        compareRangeException
      );

      this.rangeExceptions.splice(idx, 0, item);
    }
  }

  /**
   * Checks if this record is an exception and has the RANGE=THISANDFUTURE
   * value.
   *
   * @return {Boolean}        True, when exception is within range
   */
  modifiesFuture() {
    if (!this.component.hasProperty('recurrence-id')) {
      return false;
    }

    let range = this.component.getFirstProperty('recurrence-id').getParameter('range');
    return range === Event.THISANDFUTURE;
  }

  /**
   * Finds the range exception nearest to the given date.
   *
   * @param {Time} time   usually an occurrence time of an event
   * @return {?Event}     the related event/exception or null
   */
  findRangeException(time) {
    if (!this.rangeExceptions.length) {
      return null;
    }

    let utc = time.toUnixTime();
    let idx = binsearchInsert(
      this.rangeExceptions,
      [utc],
      compareRangeException
    );

    idx -= 1;

    // occurs before
    if (idx < 0) {
      return null;
    }

    let rangeItem = this.rangeExceptions[idx];

    /* c8 ignore next 4 */
    if (utc < rangeItem[0]) {
      // sanity check only
      return null;
    }

    return rangeItem[1];
  }

  /**
   * Returns the occurrence details based on its start time.  If the
   * occurrence has an exception will return the details for that exception.
   *
   * NOTE: this method is intend to be used in conjunction
   *       with the {@link ICAL.Event#iterator iterator} method.
   *
   * @param {Time} occurrence               time occurrence
   * @return {occurrenceDetails}            Information about the occurrence
   */
  getOccurrenceDetails(occurrence) {
    let id = occurrence.toString();
    let utcId = occurrence.convertToZone(Timezone.utcTimezone).toString();
    let item;
    let result = {
      //XXX: Clone?
      recurrenceId: occurrence
    };

    if (id in this.exceptions) {
      item = result.item = this.exceptions[id];
      result.startDate = item.startDate;
      result.endDate = item.endDate;
      result.item = item;
    } else if (utcId in this.exceptions) {
      item = this.exceptions[utcId];
      result.startDate = item.startDate;
      result.endDate = item.endDate;
      result.item = item;
    } else {
      // range exceptions (RANGE=THISANDFUTURE) have a
      // lower priority then direct exceptions but
      // must be accounted for first. Their item is
      // always the first exception with the range prop.
      let rangeExceptionId = this.findRangeException(
        occurrence
      );
      let end;

      if (rangeExceptionId) {
        let exception = this.exceptions[rangeExceptionId];

        // range exception must modify standard time
        // by the difference (if any) in start/end times.
        result.item = exception;

        let startDiff = this._rangeExceptionCache[rangeExceptionId];

        if (!startDiff) {
          let original = exception.recurrenceId.clone();
          let newStart = exception.startDate.clone();

          // zones must be same otherwise subtract may be incorrect.
          original.zone = newStart.zone;
          startDiff = newStart.subtractDate(original);

          this._rangeExceptionCache[rangeExceptionId] = startDiff;
        }

        let start = occurrence.clone();
        start.zone = exception.startDate.zone;
        start.addDuration(startDiff);

        end = start.clone();
        end.addDuration(exception.duration);

        result.startDate = start;
        result.endDate = end;
      } else {
        // no range exception standard expansion
        end = occurrence.clone();
        end.addDuration(this.duration);

        result.endDate = end;
        result.startDate = occurrence;
        result.item = this;
      }
    }

    return result;
  }

  /**
   * Builds a recur expansion instance for a specific point in time (defaults
   * to startDate).
   *
   * @param {Time=} startTime     Starting point for expansion
   * @return {RecurExpansion}    Expansion object
   */
  iterator(startTime) {
    return new RecurExpansion({
      component: this.component,
      dtstart: startTime || this.startDate
    });
  }

  /**
   * Splits this recurring master into two independent series at the given
   * original recurrence-id.
   *
   * The original Event (and its component) keeps representing the first
   * half: every raw RRULE instance strictly before {@link recurrenceId},
   * together with the RDATE/EXDATE values and single exceptions whose
   * RECURRENCE-ID is before the cut. A new master with {@link newUid} is
   * added to the same VCALENDAR and returned as a new Event; it starts at
   * the cut (which is included in the second half) and owns the cut and
   * all later RDATE/EXDATE values and exceptions (their UID is rewritten
   * to {@link newUid}, while their RECURRENCE-ID and actual start/end stay
   * untouched).
   *
   * The cut must be an instance generated by the single supported RRULE
   * and not excluded by EXDATE; it must not be the first RRULE instance and
   * at least one visible instance must remain before it. Only a single
   * DAILY/WEEKLY/MONTHLY rule with positive INTERVAL and BYDAY/
   * BYMONTHDAY/WKST plus COUNT/UNTIL/no end is supported, in UTC
   * DATE-TIME or VALUE=DATE. Other rule parts, multiple RRULEs, PERIOD
   * RDATEs, floating/TZID times and RANGE=THISANDFUTURE exceptions are
   * rejected.
   *
   * All validation happens before any mutation, so a rejected split leaves
   * the calendar and this Event untouched and the split can be retried.
   * The passed recurrenceId Time is only read and never modified.
   *
   * @param {Time|String} recurrenceId  The original RECURRENCE-ID of the
   *                                    cut instance (not a rescheduled
   *                                    exception start)
   * @param {String} newUid             Non-empty UID for the new master;
   *                                    must not match any existing event UID
   * @return {Event}                    The new Event representing the
   *                                    second half
   */
  splitAt(recurrenceId, newUid) {
    // ---- validation and planning, no mutation yet --------------------

    if (typeof newUid !== 'string' || newUid.length === 0) {
      throw new Error('Event#splitAt: newUid must be a non-empty string');
    }

    const calendar = this.component.parent;
    if (!(calendar instanceof Component) || calendar.name !== 'vcalendar') {
      throw new Error('Event#splitAt: event must belong to a VCALENDAR');
    }

    if (this.isRecurrenceException()) {
      throw new Error('Event#splitAt: cannot split a recurrence exception');
    }

    const oldUid = this.uid;
    if (!oldUid) {
      throw new Error('Event#splitAt: master event has no UID');
    }

    // The new UID must not collide with any event already in the calendar,
    // including the original master and its exceptions.
    for (let eventComp of calendar.getAllSubcomponents('vevent')) {
      if (eventComp.getFirstPropertyValue('uid') === newUid) {
        throw new Error(
          'Event#splitAt: newUid "' + newUid + '" conflicts with an existing event UID'
        );
      }
    }

    let cutInput;
    if (recurrenceId instanceof Time) {
      // Used read-only; the canonical cut time comes from the rule walk.
      cutInput = recurrenceId;
    } else if (typeof recurrenceId === 'string') {
      cutInput = Time.fromString(recurrenceId);
    } else {
      throw new Error('Event#splitAt: recurrenceId must be an ICAL.Time');
    }

    const masterComp = this.component;
    const dtstartProp = masterComp.getFirstProperty('dtstart');
    const dtstart = dtstartProp && dtstartProp.getFirstValue();
    if (!(dtstart instanceof Time)) {
      throw new Error('Event#splitAt: DTSTART is missing or not a time value');
    }

    const seriesIsDate = dtstart.isDate === true;
    if (cutInput.isDate !== seriesIsDate) {
      throw new Error('Event#splitAt: recurrenceId date type does not match the series DTSTART');
    }
    assertSplitTimeShape(dtstartProp, dtstart, seriesIsDate, 'DTSTART');

    // Exactly one RRULE, using only the supported vocabulary.
    const rruleProps = masterComp.getAllProperties('rrule');
    if (rruleProps.length !== 1) {
      throw new Error('Event#splitAt: exactly one RRULE is required');
    }
    const rule = rruleProps[0].getFirstValue();
    if (!rule || !['DAILY', 'WEEKLY', 'MONTHLY'].includes(rule.freq)) {
      throw new Error('Event#splitAt: only DAILY, WEEKLY and MONTHLY RRULEs are supported');
    }
    if (!Number.isInteger(rule.interval) || rule.interval < 1) {
      throw new Error('Event#splitAt: RRULE INTERVAL must be a positive integer');
    }
    for (let partName of Object.keys(rule.parts || {})) {
      if (partName !== 'BYDAY' && partName !== 'BYMONTHDAY') {
        throw new Error('Event#splitAt: unsupported RRULE part "' + partName + '"');
      }
    }
    if (rule.count != null && (!Number.isInteger(rule.count) || rule.count < 1)) {
      throw new Error('Event#splitAt: RRULE COUNT must be a positive integer');
    }

    // Validate and partition every RDATE/EXDATE value. Each value is split
    // by its own original time relative to the cut; multi-value properties
    // and multiple properties are both handled.
    const dateGroups = [];
    for (let propName of ['rdate', 'exdate']) {
      for (let dateProp of masterComp.getAllProperties(propName)) {
        const before = [];
        const after = [];
        for (let value of dateProp.getValues()) {
          if (!(value instanceof Time)) {
            throw new Error(
              'Event#splitAt: ' + propName.toUpperCase() +
              ' PERIOD values are not supported'
            );
          }
          assertSplitTimeShape(dateProp, value, seriesIsDate, propName.toUpperCase());
          if (splitCompareOccurrence(value, cutInput) < 0) {
            before.push(value);
          } else {
            after.push(value);
          }
        }
        dateGroups.push({ name: propName, prop: dateProp, before, after });
      }
    }

    // Inspect this series' single exceptions. RANGE=THISANDFUTURE cannot be
    // split and TZID/floating recurrence ids are outside the supported scope.
    const exceptionPlans = [];
    for (let eventComp of calendar.getAllSubcomponents('vevent')) {
      if (!eventComp.hasProperty('recurrence-id')) {
        continue;
      }
      if (eventComp.getFirstPropertyValue('uid') !== oldUid) {
        continue;
      }

      const ridProp = eventComp.getFirstProperty('recurrence-id');
      if (ridProp.getFirstParameter('range') === Event.THISANDFUTURE) {
        throw new Error('Event#splitAt: RANGE=THISANDFUTURE exceptions are not supported');
      }

      const rid = ridProp.getFirstValue();
      if (!(rid instanceof Time)) {
        throw new Error('Event#splitAt: RECURRENCE-ID is missing or not a time value');
      }
      assertSplitTimeShape(ridProp, rid, seriesIsDate, 'RECURRENCE-ID');

      exceptionPlans.push({
        comp: eventComp,
        moveToNewUid: splitCompareOccurrence(rid, cutInput) >= 0
      });
    }

    // Walk the RAW rule (no EXDATE/RDATE) only up to the cut. The ordinal
    // counted here is what COUNT allocation is based on; excluded instances
    // still consume a raw COUNT slot.
    const rawIterator = rule.iterator(dtstart);
    let rawIndex = 0;
    let cutRaw = null;
    let rawOccurrence;
    while ((rawOccurrence = rawIterator.next())) {
      rawIndex++;
      let comparison = splitCompareOccurrence(rawOccurrence, cutInput);
      if (comparison === 0) {
        cutRaw = rawOccurrence.clone();
        break;
      }
      if (comparison > 0) {
        break;
      }
    }

    if (!cutRaw) {
      throw new Error('Event#splitAt: recurrenceId is not an RRULE-generated instance');
    }

    const cutIndex = rawIndex; // 1-based ordinal of the cut in the raw rule
    if (cutIndex < 2) {
      throw new Error('Event#splitAt: the cut cannot be the first RRULE instance');
    }

    for (let group of dateGroups) {
      if (group.name !== 'exdate') {
        continue;
      }
      for (let excluded of group.before.concat(group.after)) {
        if (splitCompareOccurrence(excluded, cutRaw) === 0) {
          throw new Error('Event#splitAt: the cut instance is excluded by EXDATE');
        }
      }
    }

    // The first half must still have at least one visible occurrence, i.e.
    // an RRULE/RDATE instance that survives EXDATE before the cut.
    const expansion = new RecurExpansion({
      component: masterComp,
      dtstart
    });
    let visibleBeforeCut = 0;
    let expanded;
    while ((expanded = expansion.next())) {
      if (splitCompareOccurrence(expanded, cutRaw) >= 0) {
        break;
      }
      visibleBeforeCut++;
    }
    if (visibleBeforeCut < 1) {
      throw new Error('Event#splitAt: at least one visible instance must remain before the cut');
    }

    // Allocate the original raw COUNT across the two halves: the prefix
    // consumes cutIndex-1 raw generations, the suffix the remainder.
    const firstCount = cutIndex - 1;
    const secondCount = rule.count != null ? rule.count - cutIndex + 1 : null;
    if (secondCount != null && secondCount < 1) {
      throw new Error('Event#splitAt: the cut lies beyond the RRULE COUNT');
    }

    // The new master must express the same duration from the cut.
    const keptDuration = this.duration;
    const originalUsesDtend = masterComp.hasProperty('dtend');

    // ---- mutation phase (all checks above passed) --------------------

    // Snapshot the pristine master jCal for the new second-half master.
    const newMasterJCal = clone(masterComp.jCal, true);
    const newMasterComp = new Component(newMasterJCal);
    calendar.addSubcomponent(newMasterComp);

    // New identity and cut start. cutRaw is a fresh canonical Time produced
    // by the rule walk, so neither the caller's Time nor the iterator's
    // reused Time object is written into the component.
    newMasterComp.updatePropertyWithValue('uid', newUid);
    const newDtstartProp = newMasterComp.getFirstProperty('dtstart');
    newDtstartProp.setValue(cutRaw.clone());

    if (originalUsesDtend) {
      const newEnd = cutRaw.clone();
      newEnd.addDuration(keptDuration);
      const newDtendProp = newMasterComp.getFirstProperty('dtend');
      if (newDtendProp) {
        newDtendProp.setValue(newEnd);
      } else {
        newMasterComp.addPropertyWithValue('dtend', newEnd);
      }
      // DTEND and DURATION are mutually exclusive; the cloned master kept
      // both only if the source data did so. Express the end as DTEND.
      if (newMasterComp.hasProperty('duration')) {
        newMasterComp.removeAllProperties('duration');
      }
    }
    // When the source master uses DURATION it is cloned unchanged and thus
    // keeps the same duration relative to the new DTSTART.

    // Rewrite the two RRULEs. The prefix is capped by its raw COUNT; the
    // suffix keeps the original end condition (remaining COUNT, UNTIL or
    // none) and starts at the cut, which preserves the INTERVAL/phase grid
    // because the cut is itself a generated instance.
    const firstRule = rule.clone();
    firstRule.count = firstCount;
    firstRule.until = null;
    rruleProps[0].setValue(firstRule);

    const secondRule = rule.clone();
    if (secondCount != null) {
      secondRule.count = secondCount;
    } else {
      secondRule.count = null;
      // For UNTIL rules the cloned until stays in effect; infinite rules
      // have neither count nor until.
    }
    newMasterComp.getFirstProperty('rrule').setValue(secondRule);

    // Distribute the date lists: the original master keeps the before-cut
    // values, the cloned master receives the at/after-cut values. The
    // cloned properties mirror the original property order.
    for (let group of dateGroups) {
      splitSetDateValues(group.prop, group.before);
    }

    let rdateIndex = 0;
    let exdateIndex = 0;
    const newRdateProps = newMasterComp.getAllProperties('rdate');
    const newExdateProps = newMasterComp.getAllProperties('exdate');
    for (let group of dateGroups) {
      if (group.name === 'rdate') {
        splitSetDateValues(newRdateProps[rdateIndex++], group.after);
      } else {
        splitSetDateValues(newExdateProps[exdateIndex++], group.after);
      }
    }

    // Cut-and-later single exceptions become members of the new UID series.
    // Their RECURRENCE-ID and actual DTSTART/DTEND are never touched.
    for (let plan of exceptionPlans) {
      if (plan.moveToNewUid) {
        plan.comp.updatePropertyWithValue('uid', newUid);
      }
    }

    // This Event now represents only the first half: rebuild its exception
    // lookup so no second-half (or foreign) exception is reachable through
    // the existing object immediately after the split.
    this.exceptions = Object.create(null);
    this.rangeExceptions = [];
    this._rangeExceptionCache = Object.create(null);
    for (let plan of exceptionPlans) {
      if (!plan.moveToNewUid) {
        this.relateException(plan.comp);
      }
    }

    // Constructing the returned Event auto-associates only the exceptions
    // that now carry newUid (the constructor scopes association by UID).
    return new Event(newMasterComp);
  }

  /**
   * Checks if the event is recurring
   *
   * @return {Boolean}        True, if event is recurring
   */
  isRecurring() {
    let comp = this.component;
    return comp.hasProperty('rrule') || comp.hasProperty('rdate');
  }

  /**
   * Checks if the event describes a recurrence exception. See
   * {@tutorial terminology} for details.
   *
   * @return {Boolean}    True, if the event describes a recurrence exception
   */
  isRecurrenceException() {
    return this.component.hasProperty('recurrence-id');
  }

  /**
   * Returns the types of recurrences this event may have.
   *
   * Returned as an object with the following possible keys:
   *
   *    - YEARLY
   *    - MONTHLY
   *    - WEEKLY
   *    - DAILY
   *    - MINUTELY
   *    - SECONDLY
   *
   * @return {Object.<frequencyValues, Boolean>}
   *          Object of recurrence flags
   */
  getRecurrenceTypes() {
    let rules = this.component.getAllProperties('rrule');
    let i = 0;
    let len = rules.length;
    let result = Object.create(null);

    for (; i < len; i++) {
      let value = rules[i].getFirstValue();
      result[value.freq] = true;
    }

    return result;
  }

  /**
   * The uid of this event
   * @type {String}
   */
  get uid() {
    return this._firstProp('uid');
  }

  set uid(value) {
    this._setProp('uid', value);
  }

  /**
   * The start date
   * @type {Time}
   */
  get startDate() {
    return this._firstProp('dtstart');
  }

  set startDate(value) {
    this._setTime('dtstart', value);
  }

  /**
   * The end date. This can be the result directly from the property, or the
   * end date calculated from start date and duration. Setting the property
   * will remove any duration properties.
   * @type {Time}
   */
  get endDate() {
    let endDate = this._firstProp('dtend');
    if (!endDate) {
        let duration = this._firstProp('duration');
        endDate = this.startDate.clone();
        if (duration) {
            endDate.addDuration(duration);
        } else if (endDate.isDate) {
            endDate.day += 1;
        }
    }
    return endDate;
  }

  set endDate(value) {
    if (this.component.hasProperty('duration')) {
      this.component.removeProperty('duration');
    }
    this._setTime('dtend', value);
  }

  /**
   * The duration. This can be the result directly from the property, or the
   * duration calculated from start date and end date. Setting the property
   * will remove any `dtend` properties.
   * @type {Duration}
   */
  get duration() {
    let duration = this._firstProp('duration');
    if (!duration) {
      return this.endDate.subtractDateTz(this.startDate);
    }
    return duration;
  }

  set duration(value) {
    if (this.component.hasProperty('dtend')) {
      this.component.removeProperty('dtend');
    }

    this._setProp('duration', value);
  }

  /**
   * The location of the event.
   * @type {String}
   */
  get location() {
    return this._firstProp('location');
  }

  set location(value) {
    this._setProp('location', value);
  }

  /**
   * The attendees in the event
   * @type {Property[]}
   */
  get attendees() {
    //XXX: This is way lame we should have a better
    //     data structure for this later.
    return this.component.getAllProperties('attendee');
  }

  /**
   * The event summary
   * @type {String}
   */
  get summary() {
    return this._firstProp('summary');
  }

  set summary(value) {
    this._setProp('summary', value);
  }

  /**
   * The event description.
   * @type {String}
   */
  get description() {
    return this._firstProp('description');
  }

  set description(value) {
    this._setProp('description', value);
  }

  /**
   * The event color from [rfc7986](https://datatracker.ietf.org/doc/html/rfc7986)
   * @type {String}
   */
  get color() {
    return this._firstProp('color');
  }

  set color(value) {
    this._setProp('color', value);
  }

  /**
   * The organizer value as an uri. In most cases this is a mailto: uri, but
   * it can also be something else, like urn:uuid:...
   * @type {String}
   */
  get organizer() {
    return this._firstProp('organizer');
  }

  set organizer(value) {
    this._setProp('organizer', value);
  }

  /**
   * The sequence value for this event. Used for scheduling
   * see {@tutorial terminology}.
   * @type {Number}
   */
  get sequence() {
    return this._firstProp('sequence');
  }

  set sequence(value) {
    this._setProp('sequence', value);
  }

  /**
   * The recurrence id for this event. See {@tutorial terminology} for details.
   * @type {Time}
   */
  get recurrenceId() {
    return this._firstProp('recurrence-id');
  }

  set recurrenceId(value) {
    this._setTime('recurrence-id', value);
  }

  /**
   * Set/update a time property's value.
   * This will also update the TZID of the property.
   *
   * TODO: this method handles the case where we are switching
   * from a known timezone to an implied timezone (one without TZID).
   * This does _not_ handle the case of moving between a known
   *  (by TimezoneService) timezone to an unknown timezone...
   *
   * We will not add/remove/update the VTIMEZONE subcomponents
   *  leading to invalid ICAL data...
   * @private
   * @param {String} propName     The property name
   * @param {Time} time           The time to set
   */
  _setTime(propName, time) {
    let prop = this.component.getFirstProperty(propName);

    if (!prop) {
      prop = new Property(propName);
      this.component.addProperty(prop);
    }

    // utc and local don't get a tzid
    if (
      time.zone === Timezone.localTimezone ||
      time.zone === Timezone.utcTimezone
    ) {
      // remove the tzid
      prop.removeParameter('tzid');
    } else {
      prop.setParameter('tzid', time.zone.tzid);
    }

    prop.setValue(time);
  }

  _setProp(name, value) {
    this.component.updatePropertyWithValue(name, value);
  }

  _firstProp(name) {
    return this.component.getFirstPropertyValue(name);
  }

  /**
   * The string representation of this event.
   * @return {String}
   */
  toString() {
    return this.component.toString();
  }
}
export default Event;

function compareRangeException(a, b) {
  if (a[0] > b[0]) return 1;
  if (b[0] > a[0]) return -1;
  return 0;
}

/**
 * Compare two occurrence times the same way {@link RecurExpansion} does:
 * a DATE value is compared by calendar day against a DATE-TIME value.
 *
 * @param {Time} a
 * @param {Time} b
 * @return {Number} -1, 0 or 1
 * @private
 */
function splitCompareOccurrence(a, b) {
  if (!a.isDate && b.isDate) {
    return new Time({ year: a.year, month: a.month, day: a.day }).compare(b);
  }
  return a.compare(b);
}

/**
 * Verify a time property uses one of the supported split shapes: UTC
 * DATE-TIME (the raw value ends with Z) or VALUE=DATE. TZID parameters and
 * floating DATE-TIME values are rejected.
 *
 * @param {Property} prop
 * @param {Time} time
 * @param {Boolean} seriesIsDate
 * @param {String} label
 * @private
 */
function assertSplitTimeShape(prop, time, seriesIsDate, label) {
  if (prop && prop.getFirstParameter('tzid')) {
    throw new Error('Event#splitAt: ' + label + ' with a TZID parameter is not supported');
  }

  if (seriesIsDate) {
    if (!time.isDate) {
      throw new Error('Event#splitAt: ' + label + ' must be a VALUE=DATE in a DATE series');
    }
  } else if (time.isDate || time.zone !== Timezone.utcTimezone) {
    throw new Error('Event#splitAt: ' + label + ' must be a UTC DATE-TIME in a UTC series');
  }
}

/**
 * Replace a date-list property's values with the given partition subset,
 * removing the property entirely when the subset is empty.
 *
 * @param {Property} prop
 * @param {Time[]} values
 * @private
 */
function splitSetDateValues(prop, values) {
  if (!prop) {
    return;
  }
  if (values.length === 0) {
    let parent = prop.parent;
    if (parent) {
      parent.removeProperty(prop);
    }
    return;
  }
  prop.setValues(values);
}
