// Virtual-time simulation harness shared by the HTTP server and the tests.
//
// Device commands never touch hardware: each command becomes a queued "job"
// for a simulated device that answers after its configured delay (or fails
// on demand). All time is explicit, so a caller can jump seconds forward
// without waiting on real timers.

import { createShow, dispatchShow } from './core.mjs';

function normalizeConfigs(deviceReplies) {
  const configs = new Map();
  for (const entry of deviceReplies || []) {
    if (!entry || typeof entry.device !== 'string') continue;
    configs.set(entry.device, {
      delayMs: Number.isFinite(entry.delayMs) ? Math.max(0, entry.delayMs) : 0,
      fail: entry.fail === true,
    });
  }
  return configs;
}

// A simulated device never touches hardware. It answers every command after
// its configured delay with a genuine replay of the command payload, tagged
// with the command's generation and cueId so stale receipts are detectable.
function replyFor(command, config, dueAt) {
  const ok = !config.fail;
  return {
    type: 'DEVICE_REPLY',
    generation: command.generation,
    cueId: command.cueId,
    device: command.device,
    commandId: command.commandId,
    properties: structuredClone(command.properties),
    ok,
    reason: ok ? undefined : config.reason || 'simulated device failure',
    at: dueAt,
  };
}

export function createSimulation(show, deviceReplies = [], options = {}) {
  const autoReply = options.autoReply !== false;
  let configs = normalizeConfigs(deviceReplies);
  let state = createShow(show);
  let jobs = [];
  let seq = 0;
  let events = [];

  function configFor(device) {
    return (
      configs.get(device) || {
        delayMs: 0,
        fail: false,
        reason: 'simulated device failure',
      }
    );
  }

  function scheduleReply(command, issuedAt) {
    if (!autoReply) return;
    const config = configFor(command.device);
    seq += 1;
    const dueAt = (issuedAt ?? 0) + config.delayMs;
    jobs.push({
      id: `job-${seq}`,
      dueAt,
      device: command.device,
      kind: command.kind || 'cue',
      event: replyFor(command, config, dueAt),
    });
  }

  function dispatch(event) {
    events.push(structuredClone(event));
    return dispatchShow(state, event);
  }

  function nextInterestingTime(limit) {
    let next = null;
    for (const job of jobs) {
      if (job.dueAt <= limit && (next === null || job.dueAt < next)) next = job.dueAt;
    }
    const follow = state.follow;
    if (!state.hold && follow && follow.dueAt !== null && follow.dueAt <= limit) {
      if (next === null || follow.dueAt < next) next = follow.dueAt;
    }
    return next;
  }

  // Process one instant: the follow timer first, then every device receipt
  // that has become due (including zero-delay replies scheduled by the tick).
  function processInstant(time, limit) {
    const issued = [];

    let tick = null;
    const follow = state.follow;
    if (!state.hold && follow && follow.dueAt !== null && follow.dueAt <= time) {
      tick = dispatch({ type: 'TICK', at: time });
      state = tick.state;
      issued.push(...tick.commands);
      for (const command of tick.commands) scheduleReply(command, time);
    }

    let guard = 0;
    while (guard < 1000) {
      guard += 1;
      const due = jobs
        .filter((job) => job.dueAt <= time && job.dueAt <= limit)
        .sort((a, b) => a.dueAt - b.dueAt || a.id.localeCompare(b.id));
      if (due.length === 0) break;
      const job = due[0];
      jobs = jobs.filter((entry) => entry.id !== job.id);
      const result = dispatch(job.event);
      state = result.state;
      issued.push(...result.commands);
      for (const command of result.commands) scheduleReply(command, job.dueAt);
    }

    return issued;
  }

  /**
   * Advance virtual time to `target`, delivering simulated device receipts
   * and firing due follow timers on the way.
   */
  function advanceTo(target) {
    const limit = Math.max(Number.isFinite(target) ? target : state.now || 0, state.now || 0);
    const issued = [];
    let guard = 0;
    while (guard < 1000) {
      guard += 1;
      const next = nextInterestingTime(limit);
      if (next === null) break;
      issued.push(...processInstant(next, limit));
      if (next >= limit) break;
    }
    return { state, commands: issued, transcript: [] };
  }

  /**
   * Advance to the event's `at`, then apply it. With autoReply off the caller
   * is responsible for sending explicit DEVICE_REPLY events.
   */
  function apply(event) {
    if (!event || typeof event.type !== 'string') throw new TypeError('event.type is required');
    const at = Number.isFinite(event.at) ? event.at : state.now || 0;
    if (at < (state.now || 0)) throw new Error('time cannot go backwards');

    const commands = [];
    const transcript = [];
    const before = state;

    const prior = advanceTo(at);
    commands.push(...prior.commands);

    const supplied = { ...event, at };
    const result = dispatch(supplied);
    state = result.state;
    for (const command of result.commands) scheduleReply(command, at);
    commands.push(...result.commands);
    transcript.push({ phase: 'event', event: structuredClone(supplied) });

    return {
      state,
      commands,
      eventCommands: result.commands,
      previousState: before,
      transcript,
      view: viewOf(state),
      events,
    };
  }

  function reset(nextShow = show, nextReplies = deviceReplies) {
    state = createShow(nextShow);
    jobs = [];
    seq = 0;
    events = [];
    for (const entry of nextReplies || []) {
      if (!entry || typeof entry.device !== 'string') continue;
      configs.set(entry.device, {
        delayMs: Number.isFinite(entry.delayMs) ? Math.max(0, entry.delayMs) : 0,
        fail: entry.fail === true,
      });
    }
    return state;
  }

  // Reload the script in place: this bumps the run generation while keeping
  // already-scheduled (old-generation) replies around, so they demonstrably
  // arrive late and are rejected.
  function loadShow(nextShow, nextReplies = null) {
    if (nextReplies) configs = normalizeConfigs(nextReplies);
    const result = dispatch({
      type: 'LOAD',
      show: nextShow,
      eventId: `reload-${++seq}`,
      at: state.now || 0,
    });
    state = result.state;
    for (const command of result.commands) scheduleReply(command, state.now || 0);
    return state;
  }

  return {
    apply,
    advanceTo,
    reset,
    loadShow,
    get state() {
      return state;
    },
    get pendingJobs() {
      return structuredClone(jobs);
    },
    get events() {
      return structuredClone(events);
    },
    view() {
      return viewOf(state);
    },
    setDeviceFailure(device, fail, reason) {
      const config = configFor(device);
      config.fail = fail === true;
      if (reason) config.reason = reason;
      configs.set(device, config);
    },
    setDeviceDelay(device, delayMs) {
      const config = configFor(device);
      config.delayMs = Number.isFinite(delayMs) ? Math.max(0, delayMs) : 0;
      configs.set(device, config);
    },
    configFor,
  };
}

/**
 * Projection consumed by the browser page: three distinct value columns plus
 * the operator-facing status fields. Tracking is reconstructed from the
 * script position only; overrides are never merged into it.
 */
export function viewOf(state) {
  const show = state.show;
  const current = state.currentCueId ?? null;
  const tracking = state.tracking || {};
  const actual = state.actual || {};
  const overrides = state.overrides || {};
  const devices = new Set([
    ...Object.keys(show.defaults || {}),
    ...Object.keys(tracking),
    ...Object.keys(actual),
    ...Object.keys(overrides),
  ]);

  const deviceRows = [];
  for (const device of devices) {
    const properties = new Set([
      ...Object.keys((show.defaults || {})[device] || {}),
      ...Object.keys(tracking[device] || {}),
      ...Object.keys(actual[device] || {}),
      ...Object.keys(overrides[device] || {}),
    ]);
    const rows = [];
    for (const property of properties) {
      rows.push({
        property,
        actual: has(actual[device], property) ? structuredClone(actual[device][property]) : null,
        tracking: has(tracking[device], property) ? structuredClone(tracking[device][property]) : null,
        override: has(overrides[device], property) ? structuredClone(overrides[device][property]) : null,
      });
    }
    deviceRows.push({ device, rows });
  }

  const cueIndex = show.cues.findIndex((cue) => cue.id === current);
  return {
    generation: state.generation,
    now: state.now,
    status: state.status,
    hold: state.hold,
    currentCueId: current,
    previousCueId: cueIndex >= 0 ? (show.cues[cueIndex - 1]?.id ?? null) : null,
    standbyCueId: state.standbyCueId,
    follow: state.follow,
    failure: state.failure,
    overrideFailure: state.overrideFailure,
    lastEventId: state.lastEventId ?? null,
    pendingCue:
      state.pendingCue && state.pendingCue.failed === null
        ? {
            cueId: state.pendingCue.cueId,
            commandId: state.pendingCue.commandId,
            devices: Object.keys(state.pendingCue.devices),
            acked: Object.keys(state.pendingCue.acked || {}),
          }
        : null,
    cues: show.cues.map((cue) => cue.id),
    devices: deviceRows,
    defaults: structuredClone(show.defaults),
  };
}

function has(object, key) {
  return (
    object !== null &&
    typeof object === 'object' &&
    Object.prototype.hasOwnProperty.call(object, key)
  );
}
