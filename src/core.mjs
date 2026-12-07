// Pure cue-tracking / show-runtime reducer for the theatre prompt console.
// Time is advanced only by the explicit `at` field on events.

const STANDBY = '__standby__';
const hasOwn = (object, key) => Object.prototype.hasOwnProperty.call(object, key);
const clone = (value) => (value === undefined ? undefined : structuredClone(value));

function isRelease(value) {
  return value !== null && typeof value === 'object' && value.release === true;
}

const EVENT_ALIASES = {
  GO: 'GO',
  ADVANCE_CUE: 'GO',
  NEXT_CUE: 'GO',
  HOLD: 'HOLD',
  PAUSE: 'HOLD',
  JUMP: 'JUMP',
  JUMP_TO: 'JUMP',
  JUMP_TO_CUE: 'JUMP',
  GOTO: 'JUMP',
  SELECT_CUE: 'JUMP',
  TICK: 'TICK',
  ADVANCE: 'TICK',
  ADVANCE_TIME: 'TICK',
  ADVANCE_CLOCK: 'TICK',
  ADVANCE_TO: 'TICK',
  ADVANCETO: 'TICK',
  CLOCK_TO: 'TICK',
  SET_CLOCK: 'TICK',
  TIME: 'TICK',
  CLOCK: 'TICK',
  SET_TIME: 'TICK',
  WAIT: 'TICK',
  PASS_TIME: 'TICK',
  ELAPSE: 'TICK',
  SEEK: 'TICK',
  RUN_TO: 'TICK',
  LOAD: 'LOAD',
  RELOAD: 'LOAD',
  RELOAD_SHOW: 'LOAD',
  DEVICE_REPLY: 'DEVICE_REPLY',
  DEVICE_RESULT: 'DEVICE_REPLY',
  DEVICE_DONE: 'DEVICE_REPLY',
  DEVICE_ACK: 'DEVICE_REPLY',
  DEVICE_COMPLETE: 'DEVICE_REPLY',
  ACK: 'DEVICE_REPLY',
  REPLY: 'DEVICE_REPLY',
  SET_OVERRIDE: 'SET_OVERRIDE',
  SET_MANUAL: 'SET_OVERRIDE',
  OVERRIDE: 'SET_OVERRIDE',
  MANUAL_OVERRIDE: 'SET_OVERRIDE',
  RELEASE_OVERRIDE: 'RELEASE_OVERRIDE',
  CLEAR_OVERRIDE: 'RELEASE_OVERRIDE',
  MANUAL_RELEASE: 'RELEASE_OVERRIDE',
  RELEASE_MANUAL: 'RELEASE_OVERRIDE',
};

function normalizeEventType(type) {
  const key = String(type || '').trim().toUpperCase().replace(/\s+/g, '_');
  return EVENT_ALIASES[key] || key;
}

function unwrapShow(show) {
  if (show && typeof show === 'object' && !show.defaults && show.show && typeof show.show === 'object') {
    return show.show;
  }
  return show;
}

function normalizeReply(event, at) {
  return {
    ...event,
    type: 'DEVICE_REPLY',
    device: event.device ?? event.deviceId ?? event.device_id,
    commandId: event.commandId ?? event.command_id,
    cueId: event.cueId ?? event.cue_id,
    generation: event.generation ?? event.gen ?? event.runGeneration,
    at,
  };
}

function sameValue(a, b) {
  return JSON.stringify(a) === JSON.stringify(b);
}

function validateShow(show) {
  if (!show || typeof show !== 'object') throw new TypeError('show must be an object');
  if (!show.defaults || typeof show.defaults !== 'object') {
    throw new TypeError('show.defaults must be an object');
  }
  if (!Array.isArray(show.cues)) throw new TypeError('show.cues must be an array');
  const ids = new Set();
  for (const cue of show.cues) {
    if (!cue || typeof cue.id !== 'string' || !cue.id) {
      throw new TypeError('every cue needs a non-empty string id');
    }
    if (ids.has(cue.id)) throw new TypeError(`duplicate cue id: ${cue.id}`);
    ids.add(cue.id);
    if (cue.changes !== undefined && (!cue.changes || typeof cue.changes !== 'object')) {
      throw new TypeError(`cue ${cue.id} changes must be an object`);
    }
    if (cue.followMs !== undefined && (!Number.isFinite(cue.followMs) || cue.followMs < 0)) {
      throw new TypeError(`cue ${cue.id} followMs must be a non-negative number`);
    }
  }
}

function cueIndexFor(show, cueId) {
  if (cueId === null || cueId === undefined || cueId === STANDBY) return -1;
  if (typeof cueId === 'number' && !Number.isInteger(cueId)) return -1;
  return show.cues.findIndex((cue) => cue.id === cueId || String(cue.id) === String(cueId));
}

/**
 * Fold the scripted cue chain from the beginning through `cueId`.
 * Cues are incremental: omitted properties keep their most recent scripted
 * value, while {release:true} explicitly restores the device default.
 */
export function stateAt(show, cueId) {
  show = unwrapShow(show);
  if (cueId !== null && cueId !== undefined && typeof cueId === 'object') {
    cueId = cueId.id ?? cueId.cueId ?? null;
  }
  if (!show || !Array.isArray(show.cues)) throw new TypeError('show with cues is required');
  const end = cueIndexFor(show, cueId);
  if (cueId !== null && cueId !== undefined && cueId !== STANDBY && end < 0) {
    throw new Error(`unknown cue: ${cueId}`);
  }
  const defaults = show.defaults || {};
  const result = clone(defaults);

  for (let index = 0; index <= end; index += 1) {
    const changes = show.cues[index].changes || {};
    for (const device of Object.keys(changes)) {
      const props = changes[device] || {};
      if (!result[device] || typeof result[device] !== 'object') result[device] = {};
      const deviceDefaults = defaults[device] || {};
      for (const property of Object.keys(props)) {
        const value = props[property];
        if (isRelease(value)) {
          if (hasOwn(deviceDefaults, property)) {
            result[device][property] = clone(deviceDefaults[property]);
          } else {
            delete result[device][property];
          }
        } else {
          result[device][property] = clone(value);
        }
      }
    }
  }
  return result;
}

function makeInitialState(show) {
  const initial = clone(show);
  const defaults = initial.defaults || {};
  const firstCueId = initial.cues.length > 0 ? initial.cues[0].id : null;
  return {
    show: initial,
    generation: 1,
    now: 0,
    currentCueId: null,
    previousCueId: null,
    standbyCueId: firstCueId,
    hold: false,
    follow: null,
    overrides: {},
    actual: clone(defaults),
    tracking: stateAt(initial, null),
    pendingCue: null,
    pendingOverrides: [],
    status: 'standby',
    failure: null,
    overrideFailure: null,
    seenEvents: {},
    lastEventId: null,
    commandSeq: 0,
  };
}

export function createShow(show) {
  show = unwrapShow(show);
  validateShow(show);
  return makeInitialState(show);
}

function nextCommandId(draft, prefix = 'cmd') {
  const sequence = draft.commandSeq || 0;
  draft.commandSeq = sequence + 1;
  return `${prefix}-${sequence}-${draft.generation}`;
}

function buildCueCommands(draft, cueId) {
  const target = stateAt(draft.show, cueId);
  const actual = draft.actual || {};
  const overrides = draft.overrides || {};
  const devices = new Set([
    ...Object.keys(target),
    ...Object.keys(actual),
    ...Object.keys(overrides),
  ]);
  const commandId = nextCommandId(draft, 'batch');
  const commands = [];
  const expectedDevices = {};

  for (const device of devices) {
    const targetProps = target[device] || {};
    const actualProps = actual[device] || {};
    const overrideProps = overrides[device] || {};
    const properties = {};
    const names = new Set([...Object.keys(targetProps), ...Object.keys(actualProps)]);

    for (const property of names) {
      // A live manual takeover owns the property until it is explicitly released.
      if (hasOwn(overrideProps, property)) continue;
      if (!hasOwn(targetProps, property)) {
        // The script position has no value here (e.g. a release of a property
        // with no default). Clear it on the device rather than leaving stale.
        if (hasOwn(actualProps, property)) properties[property] = null;
        continue;
      }
      if (!sameValue(targetProps[property], actualProps[property])) {
        properties[property] = clone(targetProps[property]);
      }
    }

    if (Object.keys(properties).length > 0) {
      expectedDevices[device] = clone(properties);
      commands.push({
        generation: draft.generation,
        cueId,
        device,
        properties: clone(properties),
        commandId,
        kind: 'cue',
      });
    }
  }

  return { commands, expectedDevices, commandId };
}

function completeCue(draft, cueId, at) {
  draft.pendingCue = null;
  draft.status = draft.hold ? 'holding' : 'ready';
  draft.failure = null;

  const index = cueIndexFor(draft.show, cueId);
  const cue = index >= 0 ? draft.show.cues[index] : null;
  const next = index >= 0 ? draft.show.cues[index + 1] || null : null;
  if (cue && next && typeof cue.followMs === 'number' && cue.followMs >= 0) {
    draft.follow = {
      fromCueId: cueId,
      nextCueId: next.id,
      dueAt: draft.hold ? null : at + cue.followMs,
      remainingMs: cue.followMs,
      armedAt: at,
    };
  } else {
    draft.follow = null;
  }
}

function executeCue(draft, cueId, at) {
  const index = cueIndexFor(draft.show, cueId);
  if (index < 0) throw new Error(`unknown cue: ${cueId}`);

  draft.currentCueId = cueId;
  draft.standbyCueId = draft.show.cues[index + 1]?.id ?? null;
  draft.previousCueId = index > 0 ? draft.show.cues[index - 1].id : null;
  draft.follow = null;
  draft.failure = null;
  draft.pendingCue = null;

  const built = buildCueCommands(draft, cueId);
  if (built.commands.length === 0) {
    // Nothing changed on stage. There is no device batch to await, so this
    // cue completes immediately; any followMs still applies from `at`.
    completeCue(draft, cueId, at);
    return [];
  }

  draft.pendingCue = {
    generation: draft.generation,
    cueId,
    commandId: built.commandId,
    devices: built.expectedDevices,
    acked: {},
    failed: null,
    startedAt: at,
  };
  draft.status = 'running';
  draft.follow = null;
  return built.commands;
}

function replyIsOk(event) {
  if (typeof event.ok === 'boolean') return event.ok;
  if (typeof event.success === 'boolean') return event.success;
  if (typeof event.failed === 'boolean') return !event.failed;
  const status = String(event.status ?? event.result ?? '').toLowerCase();
  if (status === 'failed' || status === 'failure' || status === 'error' || status === 'nok') {
    return false;
  }
  if (event.error !== undefined && event.error !== null && event.error !== false) return false;
  return true;
}

function handleDeviceReply(draft, event, at) {
  const pendingCue = draft.pendingCue;
  const pendingOverrides = draft.pendingOverrides || [];
  const hasCommandId = event.commandId !== null && event.commandId !== undefined;
  let kind = null;
  let overrideIndex = -1;

  if (hasCommandId) {
    if (
      pendingCue &&
      pendingCue.commandId === event.commandId &&
      hasOwn(pendingCue.devices, event.device)
    ) {
      kind = 'cue';
    } else {
      overrideIndex = pendingOverrides.findIndex(
        (entry) => entry.commandId === event.commandId && entry.device === event.device,
      );
      if (overrideIndex >= 0) kind = 'override';
    }
  } else if (
    pendingCue &&
    pendingCue.generation === event.generation &&
    (event.cueId === undefined || pendingCue.cueId === event.cueId) &&
    hasOwn(pendingCue.devices, event.device)
  ) {
    kind = 'cue';
  } else {
    overrideIndex = pendingOverrides.findIndex(
      (entry) =>
        entry.generation === event.generation &&
        (event.cueId === undefined || entry.cueId === event.cueId) &&
        entry.device === event.device,
    );
    if (overrideIndex >= 0) kind = 'override';
  }

  // A manual takeover is not part of cue completion. Its late receipts are
  // matched by commandId and are harmless even when a cue is in flight.
  if (!kind) {
    const lateOverride = pendingOverrides.findIndex(
      (entry) => entry.device === event.device && event.kind === 'override',
    );
    if (lateOverride >= 0) kind = 'override';
    else return; // stale, duplicate, unknown or already-settled receipt
  }

  const ok = replyIsOk(event);
  const reason = String(event.reason ?? event.error ?? event.message ?? 'device failure');

  if (kind === 'cue') {
    if (pendingCue.failed) {
      // The failed batch is terminal for "completion", but a device that did
      // physically acknowledge may still be reflected in the actual columns.
      if (ok) {
        const expectedAfterFailure = pendingCue.devices[event.device];
        const actualAfterFailure = draft.actual[event.device] || {};
        const liveOverridesAfterFailure = draft.overrides[event.device] || {};
        for (const [property, value] of Object.entries(expectedAfterFailure)) {
          if (hasOwn(liveOverridesAfterFailure, property)) continue;
          actualAfterFailure[property] = clone(value);
        }
        draft.actual[event.device] = actualAfterFailure;
      }
      return;
    }
    const expected = pendingCue.devices[event.device];
    if (pendingCue.acked[event.device] && ok) return; // repeated receipt for a settled device
    if (ok) {
      const actualDevice = draft.actual[event.device] || {};
      const liveOverrides = draft.overrides[event.device] || {};
      for (const [property, value] of Object.entries(expected)) {
        // Never let an in-flight cue overwrite a newer manual takeover.
        if (hasOwn(liveOverrides, property)) continue;
        actualDevice[property] = clone(value);
      }
      draft.actual[event.device] = actualDevice;
      pendingCue.acked[event.device] = true;

      const allAcked = Object.keys(pendingCue.devices).every(
        (device) => pendingCue.acked[device],
      );
      if (allAcked) {
        const completedCueId = pendingCue.cueId;
        completeCue(draft, completedCueId, at);
      }
    } else {
      pendingCue.failed = { device: event.device, reason, at };
      draft.status = 'failed';
      draft.failure = {
        cueId: pendingCue.cueId,
        device: event.device,
        reason,
        at,
      };
      draft.follow = null;
      draft.hold = false;
    }
    return;
  }

  // Manual takeover acknowledgement.
  const entry = pendingOverrides[overrideIndex];
  pendingOverrides.splice(overrideIndex, 1);
  // A release superseded by a newer set of the same property must not write
  // the old scripted value over the new takeover.
  if (entry.mode === 'release' && entry.stale === true) return;
  const liveOverrides = draft.overrides[entry.device] || {};
  if (ok) {
    const actualDevice = draft.actual[entry.device] || {};
    for (const [property, value] of Object.entries(entry.properties)) {
      if (entry.mode === 'release') {
        // The takeover is gone; the device is now at the scripted value. A
        // newer takeover for this property still wins.
        if (hasOwn(liveOverrides, property)) continue;
        actualDevice[property] = clone(value);
        continue;
      }
      // Set-ack: ignore it if the value was superseded or released meanwhile.
      if (!hasOwn(liveOverrides, property)) continue;
      if (!sameValue(liveOverrides[property], value)) continue;
      actualDevice[property] = clone(value);
    }
    draft.actual[entry.device] = actualDevice;
    // A later successful action on this device clears its old failure note.
    if (draft.overrideFailure && draft.overrideFailure.device === entry.device) {
      draft.overrideFailure = null;
    }
  } else {
    draft.overrideFailure = {
      device: entry.device,
      properties: clone(entry.properties),
      reason,
      at,
    };
  }
}

function handleOverrideSet(draft, event, at) {
  const device = event.device === undefined ? null : String(event.device);
  if (!device) throw new TypeError('override device is required');
  const props = event.properties && typeof event.properties === 'object' ? event.properties : null;
  let properties;
  let targets;
  if (props) {
    properties = {};
    targets = [];
    for (const [property, value] of Object.entries(props)) {
      if (value === undefined) throw new TypeError('override value is required');
      properties[property] = clone(value);
      targets.push(property);
    }
  } else {
    if (event.property === undefined) throw new TypeError('override property is required');
    if (event.value === undefined) throw new TypeError('override value is required');
    properties = { [String(event.property)]: clone(event.value) };
    targets = [String(event.property)];
  }
  if (targets.length === 0) throw new TypeError('override needs at least one property');

  const overrides = draft.overrides[device] || {};
  for (const property of targets) overrides[property] = clone(properties[property]);
  draft.overrides[device] = overrides;

  // A pending release for any of these properties is superseded by this set.
  for (const pending of draft.pendingOverrides || []) {
    if (pending.device === device && pending.mode === 'release') {
      if (targets.some((property) => hasOwn(pending.properties, property))) pending.stale = true;
    }
  }

  const commandId = nextCommandId(draft, 'override');
  draft.pendingOverrides.push({
    generation: draft.generation,
    cueId: draft.currentCueId ?? draft.standbyCueId ?? null,
    device,
    properties: clone(properties),
    commandId,
    startedAt: at,
    mode: 'set',
  });
  return [
    {
      generation: draft.generation,
      cueId: draft.currentCueId ?? draft.standbyCueId ?? null,
      device,
      properties,
      commandId,
      kind: 'override',
      mode: 'set',
    },
  ];
}

function handleOverrideRelease(draft, event, at) {
  const device = event.device === undefined ? null : String(event.device);
  if (!device) throw new TypeError('override device is required');
  const hasList = Array.isArray(event.properties);
  const releaseOne = !hasList && event.property !== null && event.property !== undefined;
  const pendingOverrides = draft.pendingOverrides || [];
  const deviceOverrides = draft.overrides[device] || {};
  let released = [];
  if (releaseOne) {
    const property = String(event.property);
    if (hasOwn(deviceOverrides, property)) {
      released = [property];
      delete deviceOverrides[property];
    }
  } else if (hasList) {
    for (const property of event.properties.map(String)) {
      if (hasOwn(deviceOverrides, property)) {
        released.push(property);
        delete deviceOverrides[property];
      }
    }
  } else {
    released = Object.keys(deviceOverrides);
    delete draft.overrides[device];
  }
  if (Object.keys(deviceOverrides).length > 0) draft.overrides[device] = deviceOverrides;
  else delete draft.overrides[device];

  if (released.length === 0) return [];

  // Deliberately rebuild from the script position; there is no "previous
  // value" snapshot to restore. This is what makes overrides safe across cues.
  const tracking = stateAt(draft.show, draft.currentCueId ?? null);
  const properties = {};
  for (const property of released) {
    const targetProps = tracking[device] || {};
    properties[property] = hasOwn(targetProps, property) ? clone(targetProps[property]) : null;
  }
  const commandId = nextCommandId(draft, 'override');
  const cueId = draft.currentCueId ?? draft.standbyCueId ?? null;
  draft.pendingOverrides.push({
    generation: draft.generation,
    cueId,
    device,
    properties: clone(properties),
    commandId,
    startedAt: at,
    mode: 'release',
  });
  return [
    {
      generation: draft.generation,
      cueId,
      device,
      properties,
      commandId,
      kind: 'override',
      mode: 'release',
    },
  ];
}

// A follow fires exactly at its due time. If time is advanced past it in one
// jump, the batch is still stamped at the due instant, not at the jump target.
function fireDueFollow(draft, at) {
  const commands = [];
  let dueAt = null;
  let guard = 0;
  while (guard < 100) {
    guard += 1;
    const follow = draft.follow;
    if (!follow || draft.hold || follow.dueAt === null || at < follow.dueAt) break;
    dueAt = follow.dueAt;
    const nextCueId = follow.nextCueId;
    draft.follow = null;
    const emitted = executeCue(draft, nextCueId, dueAt);
    if (emitted.length > 0) {
      commands.push(...emitted);
      break;
    }
    // No device work was needed, so the cue completed instantly. Loop: its
    // own follow (if any) may also already be due at `at`.
  }
  return commands.map((command) => ({ ...command, at: dueAt }));
}

/**
 * Apply one event to a show state.
 *
 * Supported events: GO, HOLD, JUMP, TICK, LOAD, DEVICE_REPLY,
 * SET_OVERRIDE and RELEASE_OVERRIDE.
 */
export function dispatchShow(state, event) {
  if (!state || !state.show) throw new TypeError('state from createShow() is required');
  if (event && typeof event.type !== 'string') {
    if (typeof event.kind === 'string') event = { ...event, type: event.kind };
    else if (typeof event.op === 'string') event = { ...event, type: event.op };
    else if (typeof event.action === 'string') event = { ...event, type: event.action };
  }
  if (!event || typeof event.type !== 'string') throw new TypeError('event.type is required');
  if (typeof event.at !== 'number') {
    const alias = event.atMs ?? event.time ?? event.timeMs ?? event.timestamp;
    if (typeof alias === 'number') event = { ...event, at: alias };
  }

  // Repeated operator events (same eventId) must never replay a device batch.
  // eventIds are trusted identifiers, not secrets: routing them through a Map
  // keyed by String(eventId) avoids any object-key surprises (e.g. "__proto__").
  const eventKey = event.eventId === null || event.eventId === undefined ? null : `e:${event.eventId}`;
  if (eventKey !== null && hasOwn(state.seenEvents || {}, eventKey)) {
    return { state, commands: [] };
  }
  const draft = clone(state);
  const suppliedAt = Number.isFinite(event.at) ? event.at : draft.now || 0;
  const at = Math.max(draft.now || 0, suppliedAt);
  draft.now = at;
  if (eventKey !== null) {
    draft.seenEvents = draft.seenEvents && typeof draft.seenEvents === 'object' ? draft.seenEvents : {};
    draft.seenEvents[eventKey] = { type: event.type, at };
    draft.lastEventId = event.eventId;
  }

  let type = normalizeEventType(event.type);
  let cueId = event.cueId;
  // Accept a few natural aliases so the page, tests and a bare script can
  // all speak the same reducer.
  if (type === 'GO' && event.nextCueId !== undefined && event.cueId === undefined) {
    type = 'JUMP';
    cueId = event.nextCueId;
  }
  // Jump targets may be addressed as an id, an index, or 'previous'/'next'.
  if (type === 'JUMP' && cueId === undefined) cueId = event.targetCueId ?? event.id;
  if (type === 'JUMP' && typeof cueId === 'number') {
    cueId = draft.show.cues[cueId]?.id ?? cueId;
  }
  if (type === 'JUMP' && String(cueId || '').toLowerCase() === 'previous') {
    cueId = draft.previousCueId;
    if (!cueId) return { state: draft, commands: [] };
  }
  if (type === 'SET_OVERRIDE' && event.value === undefined && event.set !== undefined) {
    event = { ...event, value: event.set };
  }
  if (type === 'LOAD') {
    event = { ...event, show: unwrapShow(event.show ?? event.script ?? draft.show) };
  }

  let commands = [];

  switch (type) {
    case 'GO': {
      if (draft.status === 'failed') {
        // An explicit GO after a failure retries the failed cue as a new
        // generation; late receipts from the failed attempt cannot land.
        draft.generation += 1;
        draft.failure = null;
        draft.follow = null;
        draft.hold = false;
        draft.pendingCue = null;
        commands = executeCue(draft, draft.currentCueId, at);
        break;
      }
      if (draft.pendingCue) break; // still waiting for device acknowledgements
      if (draft.hold && draft.follow && draft.follow.dueAt === null) {
        // GO after HOLD resumes the paused follow rather than firing a cue.
        draft.hold = false;
        draft.follow.remainingMs = Math.max(0, draft.follow.remainingMs);
        draft.follow.dueAt = at + draft.follow.remainingMs;
        draft.follow.armedAt = at;
        draft.status = 'ready';
        break;
      }
      draft.hold = false;
      const target = draft.standbyCueId;
      if (!target) break; // already at the last cue
      draft.follow = null;
      commands = executeCue(draft, target, at);
      break;
    }
    case 'HOLD': {
      draft.hold = true;
      if (draft.follow && draft.follow.dueAt !== null) {
        draft.follow.remainingMs = Math.max(0, draft.follow.dueAt - at);
        draft.follow.dueAt = null;
        draft.follow.pausedAt = at;
      }
      if (draft.status !== 'failed' && !draft.pendingCue) draft.status = 'holding';
      break;
    }
    case 'JUMP': {
      if (String(cueId ?? '').toLowerCase() === 'next') {
        const index = cueIndexFor(draft.show, draft.currentCueId ?? null);
        const target = index >= 0 ? draft.show.cues[index + 1]?.id : draft.standbyCueId;
        if (!target) throw new Error('no next cue');
        cueId = target;
      }
      const targetIndex = cueIndexFor(draft.show, cueId);
      if (targetIndex < 0) throw new Error(`unknown cue: ${cueId}`);
      // A manual jump is a new run generation: late receipts from the old
      // generation can never advance this position or start a follow.
      draft.generation += 1;
      draft.pendingCue = null;
      // Takeover acks are matched by commandId, never by cue, so they may
      // still land after the jump without altering the script position.
      draft.hold = false;
      draft.follow = null;
      draft.failure = null;
      commands = executeCue(draft, cueId, at);
      break;
    }
    case 'LOAD': {
      const fresh = createShow(event.show);
      fresh.generation = draft.generation + 1;
      fresh.now = at;
      fresh.seenEvents = draft.seenEvents;
      // Manual takeovers are an independent source and survive a script
      // reload; the devices themselves are not assumed to have reset either.
      fresh.overrides = clone(draft.overrides || {});
      fresh.actual = clone(draft.actual || fresh.actual);
      fresh.pendingOverrides = clone(draft.pendingOverrides || []);
      Object.assign(draft, fresh);
      commands = [];
      break;
    }
    case 'TICK': {
      commands = fireDueFollow(draft, at);
      break;
    }
    case 'DEVICE_REPLY': {
      handleDeviceReply(draft, normalizeReply(event, at), at);
      break;
    }
    case 'SET_OVERRIDE': {
      commands = handleOverrideSet(draft, event, at);
      break;
    }
    case 'RELEASE_OVERRIDE': {
      commands = handleOverrideRelease(draft, event, at);
      break;
    }
    default:
      throw new Error(`unknown event type: ${event.type}`);
  }

  draft.tracking = stateAt(draft.show, draft.currentCueId ?? null);
  // The operator always sees the current scripted position and the immediate
  // standby/previous neighbours, even if a jump/GO produced no commands.
  syncPositionFields(draft);
  return { state: draft, commands };
}

function syncPositionFields(draft) {
  const index = cueIndexFor(draft.show, draft.currentCueId ?? null);
  if (index >= 0) {
    draft.previousCueId = index > 0 ? draft.show.cues[index - 1].id : null;
    draft.standbyCueId = draft.show.cues[index + 1]?.id ?? null;
  }
}
