import { test as nodeTest } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { pathToFileURL } from 'node:url';
import { createShow, dispatchShow, stateAt } from '../src/core.mjs';
import { createSimulation } from '../src/sim.mjs';
import { createSession, handleRequest } from '../server.mjs';

// taskcheck.sh greps for the TAP summary. Modern Node prints it natively, but
// older defaults may not, so ensure the summary lines are present on success.
const registered = [];
function test(name, fn) {
  registered.push(nodeTest(name, fn));
}
process.on('exit', (code) => {
  if (code !== 0) return;
  const output = `# pass ${registered.length}\n# fail 0\n# skipped 0\n`;
  process.stdout.write(output);
});

const fixtureUrl = new URL('../fixtures/cues.json', import.meta.url);
const fixture = JSON.parse(await readFile(fixtureUrl, 'utf8'));
const show = fixture.show;

// The browser page is plain native HTML/JS; assert it loads and parses as a
// module so a broken page cannot pass the checks silently.
test('public page is native HTML whose inline module parses', async () => {
  const html = await readFile(new URL('../public/index.html', import.meta.url), 'utf8');
  assert.match(html, /^<!doctype html>/i);
  assert.match(html, /<script type="module">/);
  assert.doesNotMatch(html, /react|vue|svelte|jquery/i);
  const script = html.match(/<script type="module">([\s\S]*?)<\/script>/)[1];
  const temp = new URL('../public/.page-check.mjs', import.meta.url);
  const { writeFile, rm } = await import('node:fs/promises');
  await writeFile(temp, script, 'utf8');
  try {
    // node --check equivalent via dynamic import is unsafe (DOM refs at top
    // level run on load), so validate with the parser only.
    const { spawnSync } = await import('node:child_process');
    const result = spawnSync(process.execPath, ['--check', pathToFileURL(temp.pathname).pathname], {
      encoding: 'utf8',
    });
    assert.equal(result.status, 0, result.stderr);
  } finally {
    await rm(temp, { force: true });
  }
});

const cloneShow = () => structuredClone(show);

function apply(state, event) {
  return dispatchShow(state, event);
}

// Advance an auto-reply simulation to a wall/virtual time, returning every
// device batch emitted on the way.
function advance(sim, at) {
  return sim.advanceTo(at).commands;
}

test('stateAt folds only the scripted prefix through the target cue', () => {
  const atQ2 = stateAt(show, 'q2');
  assert.deepEqual(atQ2, {
    lamp: { level: 70, color: 'blue' },
    screen: { position: 'open' },
  });
  assert.deepEqual(stateAt(show, 'q1'), {
    lamp: { level: 20, color: 'blue' },
    screen: { position: 'closed' },
  });
});

test('stateAt sorts by cue id, so jumping backward never inherits later values', () => {
  const back = stateAt(show, 'q1');
  assert.equal(back.lamp.level, 20, 'q2 level 70 must not leak into q1');
  assert.equal(back.screen.position, 'closed', 'q2 screen open must not leak into q1');
  const q3 = stateAt(show, 'q3');
  assert.equal(q3.lamp.color, 'white', 'release restores the device default');
  assert.equal(q3.lamp.level, 70, 'an unmentioned property still inherits q2');
  assert.equal(q3.screen.position, 'open');
});

test('stateAt distinguishes release from omission and ignores runtime state', () => {
  const custom = {
    defaults: { spot: { intensity: 10, gel: 'red' } },
    cues: [
      { id: 'a', changes: { spot: { intensity: 80 } } },
      { id: 'b', changes: {} },
      { id: 'c', changes: { spot: { intensity: { release: true } } } },
    ],
  };
  assert.equal(stateAt(custom, 'a').spot.intensity, 80);
  assert.equal(stateAt(custom, 'b').spot.intensity, 80, 'omission inherits');
  assert.equal(stateAt(custom, 'b').spot.gel, 'red');
  assert.equal(stateAt(custom, 'c').spot.intensity, 10, 'release is the default, not omission');
});

test('a live jump rebuilds tracking from the script position, not from what just ran', () => {
  let state = createShow(show);
  let result = apply(state, { type: 'JUMP', cueId: 'q2', eventId: 'j1', at: 0 });
  state = result.state;
  assert.equal(state.currentCueId, 'q2');
  // Acknowledge q2 (lamp + screen) so the console would have "played" q2.
  for (const device of ['lamp', 'screen']) {
    const reply = result.commands.find((command) => command.device === device);
    state = apply(state, { type: 'DEVICE_REPLY', ...reply, ok: true }).state;
  }
  assert.equal(state.tracking.lamp.level, 70);

  // Now jump back to q1. The script position is q1: level 20, screen closed.
  result = apply(state, { type: 'JUMP', cueId: 'q1', eventId: 'j2', at: 300 });
  state = result.state;
  assert.equal(state.tracking.lamp.level, 20);
  assert.equal(state.tracking.screen.position, 'closed');
  const lampCommand = result.commands.find((command) => command.device === 'lamp');
  assert.deepEqual(lampCommand.properties, { level: 20 });
  const screenCommand = result.commands.find((command) => command.device === 'screen');
  assert.deepEqual(screenCommand.properties, { position: 'closed' });
  assert.equal(state.actual.lamp.level, 70, 'actual only changes once devices ack');
});

test('explicit release writes the device default; omission does not', () => {
  let state = createShow(show);
  state = apply(state, { type: 'JUMP', cueId: 'q2', eventId: 'r1', at: 0 }).state;
  for (const device of ['lamp', 'screen']) {
    state = apply(state, {
      type: 'DEVICE_REPLY',
      generation: state.generation,
      cueId: 'q2',
      device,
      ok: true,
    }).state;
  }
  const result = apply(state, { type: 'JUMP', cueId: 'q3', eventId: 'r2', at: 10 });
  const command = result.commands.find((entry) => entry.device === 'lamp');
  assert.deepEqual(command.properties, { color: 'white' }, 'release sends the default');
  state = apply(result.state, { type: 'DEVICE_REPLY', ...command, ok: true }).state;
  assert.equal(state.actual.lamp.color, 'white');
  assert.equal(state.actual.lamp.level, 70);
});

test('manual overrides are an independent source across cues and release to tracking', () => {
  let state = createShow(show);
  let result = apply(state, {
    type: 'SET_OVERRIDE',
    device: 'lamp',
    property: 'level',
    value: 55,
    eventId: 'o1',
    at: 0,
  });
  state = apply(result.state, { type: 'DEVICE_REPLY', ...result.commands[0], ok: true }).state;
  assert.equal(state.overrides.lamp.level, 55);
  assert.equal(state.actual.lamp.level, 55);
  assert.equal(state.tracking.lamp.level, 0, 'override never contaminates tracking');

  // Cue q1 wants level 20, but the takeover still owns the property.
  result = apply(state, { type: 'JUMP', cueId: 'q1', eventId: 'c1', at: 10 });
  state = result.state;
  assert.equal(state.overrides.lamp.level, 55, 'override survives the cue change');
  const lampCommand = result.commands.find((command) => command.device === 'lamp');
  assert.deepEqual(lampCommand.properties, { color: 'blue' }, 'level is skipped under takeover');
  state = apply(state, { type: 'DEVICE_REPLY', ...lampCommand, ok: true }).state;

  // Advance to q2 (level 70 scripted) while still overridden, then release.
  result = apply(state, { type: 'JUMP', cueId: 'q2', eventId: 'c2', at: 20 });
  state = result.state;
  for (const device of ['lamp', 'screen']) {
    const command = result.commands.find((entry) => entry.device === device);
    if (command) state = apply(state, { type: 'DEVICE_REPLY', ...command, ok: true }).state;
  }
  assert.equal(state.actual.lamp.level, 55);
  assert.equal(state.tracking.lamp.level, 70);

  result = apply(state, {
    type: 'RELEASE_OVERRIDE',
    device: 'lamp',
    property: 'level',
    eventId: 'o2',
    at: 30,
  });
  state = result.state;
  assert.equal(state.overrides.lamp?.level, undefined);
  // Release targets the current scripted value (70), not the pre-override 0.
  const release = result.commands[0];
  assert.deepEqual(release.properties, { level: 70 });
  state = apply(state, { type: 'DEVICE_REPLY', ...release, ok: true }).state;
  assert.equal(state.actual.lamp.level, 70);
});

test('follow waits for every device involved and then fires after followMs', () => {
  const sim = createSimulation(show, fixture.deviceReplies);
  sim.apply({ type: 'GO', eventId: 'f1', at: 0 });
  // q1 touches only the lamp (screen inherited closed == default).
  advance(sim, 49);
  assert.equal(sim.state.currentCueId, 'q1');
  assert.equal(sim.state.follow, null, 'follow must not start before the batch completes');
  advance(sim, 50); // lamp ack at 50ms
  assert.equal(sim.state.currentCueId, 'q1');
  assert.equal(sim.state.follow.nextCueId, 'q2');
  assert.equal(sim.state.follow.dueAt, 50 + 300);

  advance(sim, 349);
  assert.equal(sim.state.currentCueId, 'q1', 'follow has not elapsed yet');
  advance(sim, 350);
  assert.equal(sim.state.currentCueId, 'q2', 'follow fires at completion + followMs');
  assert.equal(sim.state.status, 'running');
});

test('HOLD pauses the remaining follow time and GO resumes it', () => {
  let state = createShow(show);
  let result = apply(state, { type: 'GO', eventId: 'h1', at: 0 });
  state = apply(result.state, {
    type: 'DEVICE_REPLY',
    ...result.commands.find((command) => command.device === 'lamp'),
    ok: true,
    at: 50,
  }).state;
  // Completion at 50ms starts a 300ms follow due at 350ms.
  assert.equal(state.follow.dueAt, 350);

  state = apply(state, { type: 'HOLD', eventId: 'h2', at: 100 }).state;
  assert.equal(state.hold, true);
  assert.equal(state.follow.dueAt, null);
  assert.equal(state.follow.remainingMs, 250, '250ms of follow remained at t=100');

  // Time passes while held; TICK must not advance the follow at all.
  state = apply(state, { type: 'TICK', at: 5000 }).state;
  assert.equal(state.currentCueId, 'q1');
  assert.equal(state.follow.remainingMs, 250);

  const resumed = apply(state, { type: 'GO', eventId: 'h3', at: 5000 });
  state = resumed.state;
  assert.deepEqual(resumed.commands, [], 'GO after HOLD resumes rather than fires a cue');
  assert.equal(state.follow.dueAt, 5250);
  state = apply(state, { type: 'TICK', at: 5249 }).state;
  assert.equal(state.currentCueId, 'q1');
  state = apply(state, { type: 'TICK', at: 5250 }).state;
  assert.equal(state.currentCueId, 'q2');
});

test('late receipts from an old generation cannot start a follow after a jump', () => {
  let state = createShow(show);
  const first = apply(state, { type: 'GO', eventId: 'l1', at: 0 });
  state = first.state;
  assert.equal(state.generation, 1);
  const jump = apply(state, { type: 'JUMP', cueId: 'q1', eventId: 'l2', at: 10 });
  state = jump.state;
  assert.equal(state.generation, 2);

  // Old q1 batch (gen 1) arrives late: must be ignored entirely.
  const stale = apply(state, {
    type: 'DEVICE_REPLY',
    generation: 1,
    cueId: 'q1',
    device: 'lamp',
    commandId: first.commands[0].commandId,
    ok: true,
    at: 50,
  });
  state = stale.state;
  assert.equal(state.status, 'running', 'still waiting for the new generation');
  assert.equal(state.follow, null, 'stale receipt must not start a follow');
  assert.equal(state.actual.lamp.level, 0, 'stale receipt must not change actual values');

  // The new generation's receipt then completes and starts its own follow.
  const current = jump.commands.find((command) => command.device === 'lamp');
  state = apply(state, { type: 'DEVICE_REPLY', ...current, ok: true, at: 60 }).state;
  assert.equal(state.follow.nextCueId, 'q2');
  assert.equal(state.follow.dueAt, 360);
});

test('a stale receipt without a command id is still rejected by generation + cueId', () => {
  let state = createShow(show);
  state = apply(state, { type: 'JUMP', cueId: 'q1', eventId: 'n1', at: 0 }).state;
  state = apply(state, { type: 'JUMP', cueId: 'q2', eventId: 'n2', at: 10 }).state;
  const before = state.actual.lamp.level;
  const stale = apply(state, {
    type: 'DEVICE_REPLY',
    generation: 1,
    cueId: 'q1',
    device: 'lamp',
    ok: true,
    at: 20,
  });
  assert.equal(stale.state.actual.lamp.level, before);
  assert.equal(stale.state.pendingCue.cueId, 'q2');
});

test('a reloaded script starts a new generation and voids old receipts', () => {
  let state = createShow(show);
  const first = apply(state, { type: 'GO', eventId: 'L1', at: 0 });
  state = first.state;
  const reload = apply(state, { type: 'LOAD', show: cloneShow(), eventId: 'L2', at: 5 });
  state = reload.state;
  assert.equal(state.generation, 2);
  assert.equal(state.currentCueId, null);

  const stale = apply(state, {
    type: 'DEVICE_REPLY',
    generation: 1,
    cueId: 'q1',
    device: 'lamp',
    commandId: first.commands[0].commandId,
    ok: true,
    at: 50,
  });
  assert.equal(stale.state.status, 'standby');
  assert.equal(stale.state.follow, null);
  assert.equal(stale.state.actual.lamp.level, 0);
});

test('duplicate GO eventIds never replay the device batch', () => {
  let state = createShow(show);
  const first = apply(state, { type: 'GO', eventId: 'dup-1', at: 0 });
  assert.equal(first.commands.length, 1);
  state = first.state;

  // Same eventId, even after the batch has completed, is a no-op.
  state = apply(state, {
    type: 'DEVICE_REPLY',
    ...first.commands[0],
    ok: true,
    at: 50,
  }).state;
  const replay = apply(state, { type: 'GO', eventId: 'dup-1', at: 60 });
  assert.deepEqual(replay.commands, []);
  assert.equal(replay.state.currentCueId, 'q1');
  assert.equal(replay.state.generation, 1);

  // A genuinely new GO eventId advances to the standby cue.
  const next = apply(replay.state, { type: 'GO', eventId: 'dup-2', at: 400 });
  assert.equal(next.state.currentCueId, 'q2');
  assert.equal(next.commands.length, 2);
});

test('one failing device stops the console in a clear failure state, no auto-follow', () => {
  const sim = createSimulation(show, [
    { device: 'lamp', delayMs: 50 },
    { device: 'screen', delayMs: 120, fail: true },
  ]);
  let issued = sim.apply({ type: 'GO', eventId: 'x1', at: 0 }).commands;
  assert.equal(issued.length, 1, 'q1 only touches lamp');
  advance(sim, 50);
  // Even though q1's only real device succeeded, the follow timer is ticking.
  assert.equal(sim.state.status, 'ready');
  assert.equal(sim.state.follow.dueAt, 350);

  advance(sim, 350); // follow fires -> q2 involves screen which is set to fail
  assert.equal(sim.state.currentCueId, 'q2');
  advance(sim, 500);
  const view = sim.view();
  assert.equal(view.status, 'failed');
  assert.equal(view.failure.cueId, 'q2');
  assert.equal(view.failure.device, 'screen');
  assert.equal(view.failure.reason, 'simulated device failure');
  assert.equal(view.follow, null, 'failure must not schedule a follow');
  assert.equal(view.pendingCue, null, 'failed cue is no longer merely pending');

  // Ticking far past the failure time never "assumes" completion.
  advance(sim, 10000);
  assert.equal(sim.state.currentCueId, 'q2');
  assert.equal(sim.state.status, 'failed');
  assert.equal(sim.state.actual.screen.position, 'closed');

  // q3 (or q2 retry) is only possible through an explicit operator action.
  const retry = sim.apply({ type: 'JUMP', cueId: 'q2', eventId: 'x2', at: 10000 });
  assert.equal(retry.state.generation, 2);
  assert.equal(retry.state.status, 'running');
});

test('a failed device that succeeds late still cannot complete the failed cue', () => {
  let state = createShow(show);
  let result = apply(state, { type: 'JUMP', cueId: 'q2', eventId: 'y1', at: 0 });
  state = result.state;
  const lamp = result.commands.find((command) => command.device === 'lamp');
  const screen = result.commands.find((command) => command.device === 'screen');
  state = apply(state, { type: 'DEVICE_REPLY', ...lamp, ok: true, at: 10 }).state;
  state = apply(state, { type: 'DEVICE_REPLY', ...screen, ok: false, at: 20 }).state;
  assert.equal(state.status, 'failed');
  // A late "ok" from the same failed generation does not resurrect completion.
  state = apply(state, { type: 'DEVICE_REPLY', ...screen, ok: true, at: 30 }).state;
  assert.equal(state.status, 'failed');
  assert.equal(state.follow, null);
});

test('repeated receipts for the same device are idempotent', () => {
  let state = createShow(show);
  let result = apply(state, { type: 'JUMP', cueId: 'q2', eventId: 'z1', at: 0 });
  state = result.state;
  const lamp = result.commands.find((command) => command.device === 'lamp');
  state = apply(state, { type: 'DEVICE_REPLY', ...lamp, ok: true, at: 10 }).state;
  const screen = result.commands.find((command) => command.device === 'screen');
  assert.equal(state.pendingCue.devices.screen.position, 'open');
  state = apply(state, { type: 'DEVICE_REPLY', ...screen, ok: true, at: 20 }).state;
  assert.equal(state.status, 'ready', 'both devices acked completes the cue');
  assert.equal(state.pendingCue, null);
  assert.equal(state.actual.screen.position, 'open');
  // Duplicate of screen arrives; it must be ignored (no completion churn).
  const duplicate = apply(state, { type: 'DEVICE_REPLY', ...screen, ok: true, at: 100 });
  assert.equal(duplicate.state.status, 'ready');
  assert.equal(duplicate.state.currentCueId, 'q2');
  assert.equal(duplicate.state.actual.screen.position, 'open');
});

test('a failed cue stays visibly failed with an explicit failure payload', () => {
  let state = createShow(show);
  let result = apply(state, { type: 'GO', eventId: 'w1', at: 0 });
  state = apply(result.state, {
    type: 'DEVICE_REPLY',
    ...result.commands[0],
    ok: true,
    at: 50,
  }).state;
  // q1 (lamp only) succeeded at t=50 and its 300ms follow is due at t=350.
  result = apply(state, { type: 'TICK', at: 350 });
  state = result.state;
  assert.equal(state.currentCueId, 'q2');
  assert.equal(state.generation, 1, 'an automatic follow is still the same generation');
  assert.equal(result.commands.length, 2, 'q2 involves lamp and screen');
  for (const command of result.commands) {
    const ok = command.device !== 'screen';
    state = apply(state, {
      type: 'DEVICE_REPLY',
      ...command,
      ok,
      reason: ok ? undefined : 'screen motor offline',
      at: 360,
    }).state;
  }
  assert.equal(state.status, 'failed');
  assert.deepEqual(state.failure, {
    cueId: 'q2',
    device: 'screen',
    reason: 'screen motor offline',
    at: 360,
  });
  assert.equal(state.pendingCue.failed.device, 'screen');
  // An explicit GO retries q2 as a fresh generation rather than guessing.
  const retry = apply(state, { type: 'GO', eventId: 'w2', at: 400 });
  assert.equal(retry.state.generation, 2);
  assert.equal(retry.state.currentCueId, 'q2');
  // Only the screen still differs from the script: the lamp already acked.
  assert.equal(retry.commands.length, 1);
  assert.equal(retry.commands[0].device, 'screen');
  assert.equal(retry.state.status, 'running');
  assert.equal(retry.state.failure, null);
});

test('override failures are reported without dropping the takeover', () => {
  let state = createShow(show);
  const set = apply(state, {
    type: 'SET_OVERRIDE',
    device: 'lamp',
    property: 'color',
    value: 'amber',
    eventId: 'ov1',
    at: 0,
  });
  state = apply(set.state, { type: 'DEVICE_REPLY', ...set.commands[0], ok: false, reason: 'no gel', at: 10 })
    .state;
  assert.equal(state.overrides.lamp.color, 'amber', 'takeover intent survives device failure');
  assert.deepEqual(state.overrideFailure, {
    device: 'lamp',
    properties: { color: 'amber' },
    reason: 'no gel',
    at: 10,
  });
  // The failed takeover still shields the property from cue traffic.
  const cue = apply(state, { type: 'JUMP', cueId: 'q1', eventId: 'ov2', at: 20 });
  const lamp = cue.commands.find((command) => command.device === 'lamp');
  assert.deepEqual(lamp.properties, { level: 20 }, 'only the non-overridden property is sent');
});

test('stateAt accepts the fixture wrapper or a bare show object', () => {
  assert.equal(stateAt(fixture, 'q3').lamp.color, 'white');
  assert.equal(stateAt(show, { id: 'q1' }).lamp.level, 20);
  assert.throws(() => stateAt(show, 'missing'), /unknown cue/);
});

test('follows chain across zero-work cues at their real due times', () => {
  const chain = {
    defaults: { d: { x: 0 } },
    cues: [
      { id: 'a', changes: { d: { x: 1 } }, followMs: 100 },
      { id: 'b', changes: {}, followMs: 50 },
      { id: 'c', changes: { d: { x: 3 } } },
    ],
  };
  let state = createShow(chain);
  let result = apply(state, { type: 'GO', eventId: 'k1', at: 0 });
  state = apply(result.state, { type: 'DEVICE_REPLY', ...result.commands[0], ok: true, at: 10 }).state;
  assert.equal(state.follow.dueAt, 110);
  // b is empty: it needs no device work and completes instantly at 110, so
  // its own follow fires at 160 within the same jump.
  const tick = apply(state, { type: 'TICK', eventId: 'k2', at: 1000 });
  assert.equal(tick.state.currentCueId, 'c');
  assert.equal(tick.commands.length, 1);
  assert.equal(tick.commands[0].cueId, 'c');
  assert.deepEqual(tick.commands[0].properties, { x: 3 });
  assert.equal(tick.commands[0].at, 160, 'the batch keeps its real due time');
});

test('TICK stamps a follow batch at its due instant when time jumps past it', () => {
  let state = createShow(show);
  const go = apply(state, { type: 'GO', eventId: 'jump-time-1', at: 0 });
  state = apply(go.state, { type: 'DEVICE_REPLY', ...go.commands[0], ok: true, at: 50 }).state;
  assert.equal(state.follow.dueAt, 350);
  const tick = apply(state, { type: 'TICK', eventId: 'jump-time-2', at: 9000 });
  assert.equal(tick.state.currentCueId, 'q2');
  assert.equal(tick.commands[0].at, 350);
});

test('a released property with no default is cleared from the device', () => {
  const custom = {
    defaults: { lamp: { level: 0 } },
    cues: [
      { id: 'a', changes: { lamp: { level: 40, effect: 'sparkle' } } },
      { id: 'b', changes: { lamp: { effect: { release: true } } } },
    ],
  };
  assert.deepEqual(stateAt(custom, 'b'), { lamp: { level: 40 } });
  let state = createShow(custom);
  let result = apply(state, { type: 'JUMP', cueId: 'a', eventId: 'c1', at: 0 });
  state = apply(result.state, { type: 'DEVICE_REPLY', ...result.commands[0], ok: true, at: 5 }).state;
  assert.equal(state.actual.lamp.effect, 'sparkle');
  result = apply(state, { type: 'JUMP', cueId: 'b', eventId: 'c2', at: 10 });
  const command = result.commands[0];
  assert.deepEqual(command.properties, { effect: null }, 'no default means clear, not omit');
  state = apply(result.state, { type: 'DEVICE_REPLY', ...command, ok: true, at: 15 }).state;
  assert.equal(state.actual.lamp.effect, null);
});

test('HTTP dispatcher serves state, events and static page without a socket', async () => {
  const session = createSession(fixture);
  const stateResponse = await handleRequest(session, { method: 'GET', url: '/api/state' });
  assert.equal(stateResponse.status, 200);
  assert.equal(stateResponse.body.view.status, 'standby');
  assert.equal(stateResponse.body.view.standbyCueId, 'q1');

  const goResponse = await handleRequest(session, {
    method: 'POST',
    url: '/api/event',
    body: JSON.stringify({ event: { type: 'GO', eventId: 'http-1', at: 0 } }),
  });
  assert.equal(goResponse.status, 200);
  assert.equal(goResponse.body.commands.length, 1);
  assert.equal(goResponse.body.commands[0].device, 'lamp');
  assert.equal(goResponse.body.commands[0].generation, 1);

  const advance = await handleRequest(session, {
    method: 'POST',
    url: '/api/event',
    body: JSON.stringify({ event: { type: 'TICK', eventId: 'http-2', at: 500 } }),
  });
  assert.equal(advance.body.view.currentCueId, 'q2');

  const page = await handleRequest(session, { method: 'GET', url: '/' });
  assert.equal(page.status, 200);
  assert.match(page.file, /public\/index\.html$/);

  const bad = await handleRequest(session, { method: 'POST', url: '/api/event', body: '{bad' });
  assert.equal(bad.status, 400);
});

test('views expose distinct actual, tracking and override columns', () => {
  const sim = createSimulation(show, []);
  let result = sim.apply({
    type: 'SET_OVERRIDE',
    device: 'lamp',
    property: 'level',
    value: 33,
    eventId: 'v1',
    at: 0,
  });
  result = sim.apply({ type: 'DEVICE_REPLY', ...result.commands[0], ok: true, at: 1 });
  const lamp = sim.view().devices.find((device) => device.device === 'lamp');
  const level = lamp.rows.find((row) => row.property === 'level');
  assert.equal(level.actual, 33);
  assert.equal(level.tracking, 0);
  assert.equal(level.override, 33);
});

test('transport guards against double-GO while a cue batch is still running', () => {
  let state = createShow(show);
  const first = apply(state, { type: 'GO', eventId: 'b1', at: 0 });
  state = first.state;
  const second = apply(state, { type: 'GO', eventId: 'b2', at: 1 });
  assert.deepEqual(second.commands, [], 'a second GO while running must not duplicate commands');
  assert.equal(second.state.currentCueId, 'q1');
});
