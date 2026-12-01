'use strict';
/**
 * tests/target-switch.cjs
 *
 * Acceptance cases for the opt-in `preserveBufferOnLevelSwitch` mode of
 * `hls.nextLevel`. The file exports an array of
 * `{ group, name, run(check) }` objects consumed by task_support/run-target.cjs.
 *
 * The scenarios use the production M3U8Parser, Hls/StreamController,
 * FragmentTracker and BufferController (see tests/helpers/target-switch-kit.cjs).
 * Only the clock-free environment, network loader and the strict
 * SourceBuffer are doubles; the candidate algorithm
 * (`src/controller/preserve-buffer-switch.ts`) and the switch state
 * transitions are production code.
 */
require('../task_support/load-source.cjs');

const assert = require('node:assert/strict');
const kit = require('./helpers/target-switch-kit.cjs');

const {
  Events,
  PlaylistLevelType,
  evaluatePreserveBufferSwitch,
  createScenario,
  createLevel,
  emitLevelLoaded,
  waitForFragBuffered,
  sleep,
} = kit;

const U_LOW = 'https://example.invalid/low.m3u8';
const U_HIGH = 'https://example.invalid/high.m3u8';
const U_MID = 'https://example.invalid/mid.m3u8';

// Old (current) level: 4s segments, SN 10..13, timeline [0,16].
const LOW_4S = `#EXTM3U
#EXT-X-VERSION:3
#EXT-X-TARGETDURATION:4
#EXT-X-MEDIA-SEQUENCE:10
#EXT-X-INDEPENDENT-SEGMENTS
#EXTINF:4,
low-10.ts
#EXTINF:4,
low-11.ts
#EXTINF:4,
low-12.ts
#EXTINF:4,
low-13.ts
#EXT-X-ENDLIST
`;

// Target level from the task's worked example: a 4s segment starting at 4
// (T=3.1s, arrives at playhead 7.2 at 2x -> too late for b=4) and a 2s
// segment starting at 8 (T=2.1s, arrives at 5.2 -> feasible at b=8).
const HIGH_WORKED = `#EXTM3U
#EXT-X-VERSION:3
#EXT-X-TARGETDURATION:4
#EXT-X-MEDIA-SEQUENCE:100
#EXT-X-INDEPENDENT-SEGMENTS
#EXTINF:4,
high-100.ts
#EXTINF:4,
high-101.ts
#EXTINF:2,
high-102.ts
#EXTINF:2,
high-103.ts
#EXTINF:4,
high-104.ts
#EXT-X-ENDLIST
`;

// Higher-bitrate target whose early boundaries are unreachable and whose
// earliest feasible boundary is b=12 (2s segment, 4 Mbps).
const MID_HIGH_BITRATE = `#EXTM3U
#EXT-X-VERSION:3
#EXT-X-TARGETDURATION:4
#EXT-X-MEDIA-SEQUENCE:200
#EXT-X-INDEPENDENT-SEGMENTS
#EXTINF:4,
mid-200.ts
#EXTINF:4,
mid-201.ts
#EXTINF:4,
mid-202.ts
#EXTINF:2,
mid-203.ts
#EXTINF:2,
mid-204.ts
#EXT-X-ENDLIST
`;

// Target with a discontinuity right before the feasible b=8 candidate.
const HIGH_CC_BREAK = `#EXTM3U
#EXT-X-VERSION:3
#EXT-X-TARGETDURATION:4
#EXT-X-MEDIA-SEQUENCE:100
#EXT-X-INDEPENDENT-SEGMENTS
#EXTINF:4,
cc-100.ts
#EXTINF:4,
cc-101.ts
#EXT-X-DISCONTINUITY
#EXTINF:2,
cc-102.ts
#EXTINF:2,
cc-103.ts
#EXT-X-DISCONTINUITY
#EXTINF:2,
cc-104.ts
#EXT-X-ENDLIST
`;

// Live (no ENDLIST) aligned window.
const LIVE_TARGET = `#EXTM3U
#EXT-X-VERSION:3
#EXT-X-TARGETDURATION:4
#EXT-X-MEDIA-SEQUENCE:50
#EXT-X-INDEPENDENT-SEGMENTS
#EXTINF:4,
live-50.ts
#EXTINF:4,
live-51.ts
#EXTINF:2,
live-52.ts
#EXTINF:2,
live-53.ts
#EXTINF:4,
live-54.ts
`;

function makeLevels(options = {}) {
  const low = createLevel({ id: 0, url: U_LOW, m3u8: LOW_4S, bitrate: 1_000_000 });
  const high = createLevel({
    id: 1,
    url: U_HIGH,
    m3u8: options.highM3u8 || HIGH_WORKED,
    bitrate: options.highBitrate || 1_000_000,
  });
  const mid = createLevel({ id: 2, url: U_MID, m3u8: MID_HIGH_BITRATE, bitrate: 4_000_000 });
  return { low, high, mid };
}

function workedInput(overrides = {}) {
  const { low, high } = makeLevels();
  return {
    currentTime: 1,
    playbackRate: 2,
    paused: false,
    bandwidthEstimate: 2_000_000,
    ttfbEstimate: 100,
    abrBandWidthUpFactor: 1,
    targetLevel: high.level,
    targetDetails: high.details,
    oldFragment: low.details.fragments[0],
    bufferedRanges: [{ start: 0, end: 16 }],
    ...overrides,
  };
}

const cases = [];

function add(group, name, run) {
  cases.push({ group, name, run });
}

/* ------------------------------------------------------------------ */
/* candidates                                                          */
/* ------------------------------------------------------------------ */

add('candidates', 'parser retains EXT-X-INDEPENDENT-SEGMENTS', async (check) => {
  const withFlag = kit.parsePlaylist(
    '#EXTM3U\n#EXT-X-TARGETDURATION:4\n#EXTINF:4,\na.ts\n#EXT-X-INDEPENDENT-SEGMENTS\n#EXTINF:4,\nb.ts\n#EXT-X-ENDLIST\n',
    'https://x/ind.m3u8',
    0,
  );
  const withoutFlag = kit.parsePlaylist(
    '#EXTM3U\n#EXT-X-TARGETDURATION:4\n#EXTINF:4,\na.ts\n#EXTINF:4,\nb.ts\n#EXT-X-ENDLIST\n',
    'https://x/plain.m3u8',
    0,
  );
  check(withFlag.independentSegments === true, 'declared tag is preserved on LevelDetails');
  check(withoutFlag.independentSegments === false, 'missing tag defaults to false');
  check(withFlag.fragments.length === 2, 'both fragments parsed around the tag');
});

add('candidates', 'target without INDEPENDENT-SEGMENTS keeps the buffer and loads sequentially', async (check) => {
  const plainHigh = createLevel({
    id: 1,
    url: U_HIGH,
    // Same timeline/durations as HIGH_WORKED but no EXT-X-INDEPENDENT-SEGMENTS.
    m3u8: HIGH_WORKED.replace('#EXT-X-INDEPENDENT-SEGMENTS\n', ''),
    bitrate: 1_000_000,
  });
  check(plainHigh.details.independentSegments === false, 'fixture target really omits the tag');

  const s = createScenario({
    withSourceBuffer: false,
    currentTime: 1,
    paused: false,
    playbackRate: 2,
    bandwidth: 2_000_000,
    ttfb: 100,
    upFactor: 1,
  });
  try {
    const { low } = makeLevels();
    s.setLevels([low, plainHigh], 0);
    s.seedBufferedFragment(low.details.fragments[0]);
    s.sc.state = 'IDLE';

    const applied = s.sc.preserveBufferOnLevelSwitch(1);
    check(applied === false, 'preserve switch is declined without the independent-segments declaration');
    check(s.events.flushing.length === 0, 'no early buffer replacement / flush');

    // The regular tick path still schedules the target playlist sequentially.
    s.hls.nextLevel = 1;
    await s.flushMicrotasks(3);
    check(s.network.requests.some((r) => r.frag.level === 1), 'normal sequential target loading still runs');
    check(s.events.flushing.length === 0, 'the nextLevel entry still performs no preserve flush');
  } finally {
    await s.destroy();
  }
});

add('candidates', 'worked example selects b=8 from candidate own durations', async (check) => {
  const ev = evaluatePreserveBufferSwitch(workedInput());
  check(ev.reason === null, 'evaluation yields a decision');
  check(ev.decision.boundary === 8, 'earliest feasible boundary is 8 (not 4)');
  check(ev.decision.targetFragment.sn === 102, 'target fragment is high sn 102');
  check(Math.abs(ev.decision.delay - 2.1) < 1e-9, 'T for the 2s candidate is 2.1s');
  check(Math.abs(ev.decision.arrivalPlayhead - 5.2) < 1e-9, 'at 2x the playhead reaches 5.2s at arrival');

  const b4 = ev.candidates.find((c) => c.boundary === 4);
  check(b4 && b4.eligible === true, 'b=4 passes structural constraints');
  check(b4.feasible === false, 'b=4 fails the timing constraint');
  check(Math.abs(b4.delay - 3.1) < 1e-9, 'T for the 4s candidate is 3.1s');
  check(Math.abs(b4.arrivalPlayhead - 7.2) < 1e-9, 'b=4 arrival playhead is 7.2');
  check(b4.reason === 'arrives-after-boundary', 'b=4 rejection reason recorded');

  const b0 = ev.candidates.find((c) => c.boundary === 0);
  check(b0 && b0.eligible === false, 'b=0 is structurally ineligible');
  check(b0.reason === 'before-current-old-fragment-end', 'b=0 cannot precede the playing old fragment end');
});

add('candidates', 'aligns by timeline not by shared SN with different durations', async (check) => {
  const oldM3u8 = `#EXTM3U
#EXT-X-TARGETDURATION:3
#EXT-X-MEDIA-SEQUENCE:20
#EXT-X-INDEPENDENT-SEGMENTS
#EXTINF:3,
old-20.ts
#EXTINF:3,
old-21.ts
#EXTINF:3,
old-22.ts
#EXTINF:3,
old-23.ts
#EXT-X-ENDLIST
`;
  const targetM3u8 = `#EXTM3U
#EXT-X-TARGETDURATION:5
#EXT-X-MEDIA-SEQUENCE:200
#EXT-X-INDEPENDENT-SEGMENTS
#EXTINF:5,
new-200.ts
#EXTINF:2,
new-201.ts
#EXTINF:3,
new-202.ts
#EXTINF:4,
new-203.ts
#EXT-X-ENDLIST
`;
  const old = createLevel({ id: 0, url: U_LOW, m3u8: oldM3u8, bitrate: 1_000_000 });
  const target = createLevel({ id: 1, url: U_HIGH, m3u8: targetM3u8, bitrate: 2_000_000 });
  const oldPlaying = old.details.fragments[0]; // [0,3] cc0 sn20
  const ev = evaluatePreserveBufferSwitch({
    currentTime: 1,
    playbackRate: 1,
    paused: false,
    bandwidthEstimate: 4_000_000,
    ttfbEstimate: 0,
    abrBandWidthUpFactor: 1,
    targetLevel: target.level,
    targetDetails: target.details,
    oldFragment: oldPlaying,
    bufferedRanges: [{ start: 0, end: 14 }],
  });
  check(ev.decision !== null, 'a boundary is feasible');
  check(ev.decision.boundary === 5, 'time-aligned earliest boundary is b=5');
  check(ev.decision.targetFragment.sn === 201, 'matches target sn 201 at t=5 (NOT old sn 21 at [3,6])');
  check(ev.decision.targetFragment.start === 5, 'target fragment start is 5 on the shared timeline');
  // The old fragment covering t=5 is sn21 [3,6]; SN equality would pair
  // target sn201 with old sn21 only by index coincidence; the algorithm uses
  // time, and the chosen boundary is the target's own start.
  check(old.details.fragments[1].sn === 21 && old.details.fragments[1].start === 3, 'old timeline context is [3,6] sn21');
});

add('candidates', 'playback rate changes the earliest feasible boundary', async (check) => {
  const base = workedInput({ ttfbEstimate: 0 });
  const at1x = evaluatePreserveBufferSwitch({ ...base, playbackRate: 1 });
  const at2x = evaluatePreserveBufferSwitch({ ...base, playbackRate: 2 });
  check(at1x.decision.boundary === 4, 'at 1x the b=4 candidate is just reachable (arrival 4.0)');
  const b4at1 = at1x.candidates.find((c) => c.boundary === 4);
  check(b4at1.feasible === true && Math.abs(b4at1.arrivalPlayhead - 4) < 1e-9, '1x arrival at b=4 is exactly 4');
  check(at2x.decision.boundary === 8, 'at 2x b=4 is missed and b=8 is selected');
  const b4at2 = at2x.candidates.find((c) => c.boundary === 4);
  check(b4at2.feasible === false && b4at2.arrivalPlayhead > 4, '2x arrival at b=4 is 7');
});

add('candidates', 'paused playback advances the playhead by zero', async (check) => {
  const ev = evaluatePreserveBufferSwitch(workedInput({ paused: true, playbackRate: 2 }));
  check(ev.decision.boundary === 4, 'paused selects the earliest structural boundary b=4');
  check(ev.decision.arrivalPlayhead === 1, 'arrival playhead stays at currentTime=1');
  const b4 = ev.candidates.find((c) => c.boundary === 4);
  check(b4.feasible === true, 'timing check passes with zero advancement despite large T');
});

add('candidates', 'raw buffered ranges exclude candidates across holes and merged ranges are not used', async (check) => {
  const rawHole = [{ start: 0, end: 4 }, { start: 5, end: 16 }];
  const rawEv = evaluatePreserveBufferSwitch(workedInput({ bufferedRanges: rawHole }));
  check(rawEv.decision === null, 'a hole between playhead and b=8 blocks the switch');
  const b8 = rawEv.candidates.find((c) => c.boundary === 8);
  check(b8.eligible === false && b8.reason === 'outside-playhead-continuous-buffer-range', 'b=8 lies in another raw range');
  const b4 = rawEv.candidates.find((c) => c.boundary === 4);
  check(b4.eligible === true && b4.feasible === false, 'b=4 is at the raw range edge but too slow at 2x');

  // A small hole that BufferHelper would merge with maxBufferHole=0.1 must
  // still not be treated as continuity here.
  const smallHole = [{ start: 0, end: 4 }, { start: 4.05, end: 16 }];
  const smallRaw = evaluatePreserveBufferSwitch(workedInput({ bufferedRanges: smallHole }));
  check(smallRaw.decision === null, 'small 50ms hole is still a discontinuity for the raw-range rule');

  // Contrast: the hole-merged representation would find b=8 — proving the
  // implementation deliberately relies on raw TimeRanges instead.
  const mergedLike = [{ start: 0, end: 16 }];
  const mergedEv = evaluatePreserveBufferSwitch(workedInput({ bufferedRanges: mergedLike }));
  check(mergedEv.decision && mergedEv.decision.boundary === 8, 'merged range would allow b=8 (the rejected basis)');
});

add('candidates', 'continuity counter boundary rejects candidates crossing discontinuity', async (check) => {
  const { low } = makeLevels();
  const broken = createLevel({ id: 1, url: U_HIGH, m3u8: HIGH_CC_BREAK, bitrate: 1_000_000 });
  const ev = evaluatePreserveBufferSwitch({
    ...workedInput({ targetLevel: broken.level, targetDetails: broken.details }),
  });
  check(ev.decision === null, 'feasible-looking b=8 has cc=1 vs old cc=0 -> no switch');
  const b8 = ev.candidates.find((c) => c.boundary === 8);
  check(b8.fragment.cc === 1 && b8.eligible === false && b8.reason === 'cc-mismatch', 'b=8 rejected on cc');
  const b12 = ev.candidates.find((c) => c.boundary === 12);
  check(b12.fragment.cc === 2 && b12.reason === 'cc-mismatch', 'later discontinuity candidate (b=12, sn104) rejected too');

  // Same-cc variant: without the discontinuity the feasible b=8 (cc0) wins.
  const sameCc = evaluatePreserveBufferSwitch(workedInput());
  check(sameCc.decision.boundary === 8 && sameCc.decision.targetFragment.cc === 0, 'same cc at b=8 is accepted');
  check(low.details.fragments[0].cc === 0, 'old playing fragment cc is 0');
});

add('candidates', 'illegal estimates produce no decision and the controller never flushes', async (check) => {
  const badBandwidth = evaluatePreserveBufferSwitch(workedInput({ bandwidthEstimate: 0 }));
  check(badBandwidth.decision === null && badBandwidth.reason === 'invalid-bandwidth', 'zero bandwidth rejected');
  const nanBandwidth = evaluatePreserveBufferSwitch(workedInput({ bandwidthEstimate: Number.NaN }));
  check(nanBandwidth.reason === 'invalid-bandwidth', 'NaN bandwidth rejected');
  const badFactor = evaluatePreserveBufferSwitch(workedInput({ abrBandWidthUpFactor: 0 }));
  check(badFactor.reason === 'invalid-up-factor', 'zero up factor rejected');
  const badRate = evaluatePreserveBufferSwitch(workedInput({ playbackRate: -1 }));
  check(badRate.reason === 'invalid-playback-rate', 'negative playback rate rejected');

  const s = createScenario({ withSourceBuffer: false, preserve: true });
  try {
    const { low, high } = makeLevels();
    s.setLevels([low, high], 0);
    s.seedBufferedFragment(low.details.fragments[0]);
    Object.defineProperty(s.hls, 'bandwidthEstimate', { value: 0, configurable: true });
    const applied = s.sc.preserveBufferOnLevelSwitch(1);
    check(applied === false, 'controller refuses the switch with illegal bandwidth');
    check(s.events.flushing.length === 0, 'no BUFFER_FLUSHING is emitted for illegal estimates');

    Object.defineProperty(s.hls, 'bandwidthEstimate', { value: 2_000_000, configurable: true });
    const appliedOk = s.sc.preserveBufferOnLevelSwitch(1);
    check(appliedOk === true, 'valid estimates execute the switch');
    check(s.events.flushing.length === 1 && s.events.flushing[0].startOffset === 8, 'one flush from b=8');
  } finally {
    await s.destroy();
  }
});

add('candidates', 'controller entry wires decision to the real flush scope', async (check) => {
  const s = createScenario({
    withSourceBuffer: false,
    currentTime: 1,
    paused: false,
    playbackRate: 2,
    bandwidth: 2_000_000,
    ttfb: 100,
    upFactor: 1,
  });
  try {
    const { low, high } = makeLevels();
    s.setLevels([low, high], 0);
    s.seedBufferedFragment(low.details.fragments[0]);
    s.sc.state = 'IDLE';

    s.hls.nextLevel = 1;
    await s.flushMicrotasks(2);

    check(s.events.flushing.length === 1, 'nextLevel triggers exactly one preserve flush');
    const flush = s.events.flushing[0];
    check(flush.startOffset === 8, 'flush starts at selected b=8');
    check(flush.endOffset === Number.POSITIVE_INFINITY, 'flush clears the future suffix to infinity');
    check(flush.type === null, 'muxed main playlist flushes through the main buffer scope');
    const evaluation = s.sc.preserveSwitchLastEvaluation;
    check(evaluation && evaluation.decision && evaluation.decision.boundary === 8, 'controller retained the evaluation');
  } finally {
    await s.destroy();
  }
});

add('candidates', 'live playlist uses the same aligned-boundary selection', async (check) => {
  const oldLive = createLevel({
    id: 0,
    url: U_LOW,
    m3u8: LIVE_TARGET.replace(/live-5/g, 'old-live-').replace('50', '10'),
    bitrate: 1_000_000,
  });
  const targetLive = createLevel({ id: 1, url: U_HIGH, m3u8: LIVE_TARGET, bitrate: 1_000_000 });
  check(targetLive.details.live === true, 'playlist without ENDLIST is live');
  check(oldLive.details.live === true, 'old playlist is live');
  const ev = evaluatePreserveBufferSwitch({
    currentTime: 1,
    playbackRate: 2,
    paused: false,
    bandwidthEstimate: 2_000_000,
    ttfbEstimate: 100,
    abrBandWidthUpFactor: 1,
    targetLevel: targetLive.level,
    targetDetails: targetLive.details,
    oldFragment: oldLive.details.fragments[0],
    bufferedRanges: [{ start: 0, end: 16 }],
  });
  check(ev.decision !== null && ev.decision.boundary === 8, 'live selects b=8 exactly like VOD');
  check(ev.decision.targetFragment.sn === 52, 'live target fragment sn 52 at b=8');
});

/* ------------------------------------------------------------------ */
/* events                                                              */
/* ------------------------------------------------------------------ */

add('events', 'missing target details retries on LEVEL_LOADED with fresh values', async (check) => {
  const s = createScenario({
    withSourceBuffer: false,
    currentTime: 1,
    paused: false,
    playbackRate: 2,
    bandwidth: 2_000_000,
    ttfb: 100,
    upFactor: 1,
  });
  try {
    const { low, high } = makeLevels();
    s.setLevels([low, high], 0);
    s.seedBufferedFragment(low.details.fragments[0]);
    s.sc.state = 'IDLE';

    // Target details have not arrived yet.
    high.level.details = undefined;
    s.hls.nextLevel = 1;
    await s.flushMicrotasks(2);
    check(s.events.flushing.length === 0, 'no switch while target details are missing');
    check(s.sc.state === 'WAITING_LEVEL' || s.sc.state === 'IDLE', 'controller waits for the level');

    // Time passes / rate and bandwidth change; the playlist load completes.
    s.media.currentTime = 1.5;
    s.media.playbackRate = 1;
    Object.defineProperty(s.hls, 'bandwidthEstimate', { value: 4_000_000, configurable: true });
    high.level.details = high.details;
    emitLevelLoaded(s, 1, high.level, high.details);
    await s.flushMicrotasks(2);

    check(s.events.levelLoaded.length === 1, 'the LEVEL_LOADED event was delivered');
    check(s.events.flushing.length === 1, 'LEVEL_LOADED re-attempts the switch once');
    check(s.events.flushing[0].startOffset === 4, 'fresh playhead/rate/bandwidth select b=4 (T=2.1, arrival 3.6)');
    const decision = s.sc.preserveSwitchLastEvaluation.decision;
    check(decision.boundary === 4 && Math.abs(decision.delay - 2.1) < 1e-9, 'retry evaluation used latest estimates');
  } finally {
    await s.destroy();
  }
});

add('events', 'late event for a superseded target cannot execute its switch', async (check) => {
  const s = createScenario({
    withSourceBuffer: false,
    currentTime: 1,
    paused: false,
    playbackRate: 2,
    bandwidth: 2_000_000,
    ttfb: 100,
    upFactor: 1,
  });
  try {
    const { low, high, mid } = makeLevels();
    s.setLevels([low, high, mid], 0);
    s.seedBufferedFragment(low.details.fragments[0]);
    s.sc.state = 'IDLE';

    // Request level 1 while its details are still late.
    high.level.details = undefined;
    s.hls.nextLevel = 1;
    check(s.events.flushing.length === 0, 'pending level-1 request does not flush');

    // User changes target to level 2 (details ready, earliest feasible b=12).
    s.hls.nextLevel = 2;
    check(s.events.flushing.length === 1, 'newest target level 2 executes');
    check(s.events.flushing[0].startOffset === 12, 'level 2 boundary is b=12 (4 Mbps target)');
    check(s.sc.preserveSwitchRequest.targetLevelId === 2, 'active request token points at level 2');

    // The old level-1 playlist details arrive late.
    high.level.details = high.details;
    emitLevelLoaded(s, 1, high.level, high.details);
    await s.flushMicrotasks(2);

    check(s.events.flushing.length === 1, 'stale level-1 LEVEL_LOADED does not trigger another flush');
    check(s.events.flushing[0].startOffset === 12, 'the level-2 b=12 flush remains the only executed switch');
  } finally {
    await s.destroy();
  }
});

add('events', 'continuous target changes use the latest target and do not clean the same suffix twice', async (check) => {
  const s = createScenario({
    withSourceBuffer: false,
    currentTime: 1,
    paused: false,
    playbackRate: 2,
    bandwidth: 2_000_000,
    ttfb: 100,
    upFactor: 1,
  });
  try {
    const { low, high, mid } = makeLevels();
    s.setLevels([low, high, mid], 0);
    s.seedBufferedFragment(low.details.fragments[0]);
    s.sc.state = 'IDLE';

    s.hls.nextLevel = 1; // b=8
    s.hls.nextLevel = 2; // b=12
    s.hls.nextLevel = 1; // explicit new request back to level 1 -> b=8 again
    check(s.events.flushing.map((f) => f.startOffset).join(',') === '8,12,8', 'boundary sequence follows the latest target selection');

    // Re-evaluating the same armed boundary (e.g. another playlist event) must
    // not flush the identical suffix again.
    const again = s.sc.preserveBufferOnLevelSwitch(1);
    check(again === true, 'duplicate armed boundary is treated as handled');
    emitLevelLoaded(s, 1, high.level, high.details);
    await s.flushMicrotasks(2);
    check(s.events.flushing.length === 3, 'repeat evaluation / LEVEL_LOADED do not duplicate the suffix clean');
  } finally {
    await s.destroy();
  }
});

add('events', 'no feasible candidate keeps buffer and the useful in-flight request', async (check) => {
  const s = createScenario({
    withSourceBuffer: false,
    currentTime: 1,
    paused: false,
    playbackRate: 2,
    bandwidth: 1_000, // positive but tiny -> every candidate arrives far too late
    ttfb: 100,
    upFactor: 1,
  });
  try {
    const { low, high } = makeLevels();
    s.setLevels([low, high], 0);
    s.seedBufferedFragment(low.details.fragments[0]);

    const inFlight = low.details.fragments[2]; // old sn12 [8,12]
    let aborted = false;
    inFlight.loader = { abort() { aborted = true; } };
    s.sc.fragCurrent = inFlight;
    s.sc.state = 'FRAG_LOADING';

    const applied = s.sc.preserveBufferOnLevelSwitch(1);
    check(applied === false, 'no feasible boundary -> switch not executed');
    check(s.events.flushing.length === 0, 'buffer is not flushed');
    check(aborted === false, 'the useful in-flight old fragment is not cancelled');
    check(s.sc.fragCurrent === inFlight, 'fragCurrent is preserved for normal loading');
    check(s.sc.state === 'FRAG_LOADING', 'loading state is untouched');
  } finally {
    await s.destroy();
  }
});

/* ------------------------------------------------------------------ */
/* playout (real BufferController queue + strict SourceBuffer)         */
/* ------------------------------------------------------------------ */

add('playout', 'worked example drives real remove, target load and FRAG_BUFFERED while keeping the old prefix', async (check) => {
  const s = createScenario({
    withSourceBuffer: true,
    currentTime: 1,
    paused: false,
    playbackRate: 2,
    bandwidth: 2_000_000,
    ttfb: 100,
    upFactor: 1,
    initialRanges: [{ start: 0, end: 16 }],
  });
  try {
    const { low, high } = makeLevels();
    s.setLevels([low, high], 0);
    for (const frag of low.details.fragments) {
      s.seedBufferedFragment(frag);
    }
    s.sc.state = 'IDLE';

    s.hls.nextLevel = 1;

    check(s.events.flushing.length === 1, 'one BUFFER_FLUSHING for the switch');
    const flush = s.events.flushing[0];
    check(flush.startOffset === 8 && flush.endOffset === Infinity, 'flush scope is [8, Infinity)');
    const removeOp = s.strictSb.operations.filter((o) => o.op === 'remove')[0];
    check(!!removeOp && removeOp.start === 8, 'real BufferController queue called SourceBuffer.remove at b=8');
    check(s.strictSb.updating === true, 'strict SourceBuffer is busy with the remove');

    // Manually complete the remove (browser updateend), which drives the real
    // BUFFER_FLUSHED -> tracker eviction -> tick -> target scheduling chain.
    s.completeRemove();
    await s.flushMicrotasks(3);

    check(s.buffered.contains(2) && s.buffered.contains(6), 'old prefix [0,8) remains buffered after remove');
    check(!s.buffered.contains(14), 'old suffix [8,16] was removed');
    check(s.events.flushed.some((d) => d.type === 'audiovideo'), 'BUFFER_FLUSHED was emitted through the queue');

    const targetRequest = await kit.waitFor(
      () => s.network.requests.find((r) => r.frag.level === 1 && r.frag.sn === 102) || null,
      { timeout: 2000 },
    );
    check(!!targetRequest, 'real scheduler requested target fragment sn102 at b=8');
    check(targetRequest.url.endsWith('high-102.ts'), 'request URL is the target b=8 segment');
    check(s.sc.fragCurrent && s.sc.fragCurrent.sn === 102 && s.sc.fragCurrent.start === 8, 'fragCurrent is the aligned target fragment');
    check(s.events.fragLoading.some((d) => d.frag.level === 1 && d.frag.sn === 102), 'FRAG_LOADING fired for the target fragment');

    // Complete the parsed/append boundary through the production stream
    // controller handlers and the real BufferController append queue.
    const target = s.sc.fragCurrent;
    s.deliverSyntheticSegment(target, { start: 8, end: 10 });
    const appendOp = s.strictSb.operations.filter((o) => o.op === 'append').pop();
    check(!!appendOp, 'BUFFER_APPENDING reached the strict SourceBuffer append queue');
    s.completeAppend(8, 10);

    const buffered = await waitForFragBuffered(s, { level: 1, sn: 102, timeout: 3000 });
    check(!!buffered, 'target fragment produced a real FRAG_BUFFERED');
    check(buffered.frag === target || buffered.frag.sn === 102, 'FRAG_BUFFERED belongs to the b=8 target fragment');
    check(s.tracker.getState(target) === 'OK', 'target fragment is recorded as OK in FragmentTracker');
    await s.flushMicrotasks(3);

    check(s.buffered.contains(2) && s.buffered.contains(6) && s.buffered.contains(9), 'old prefix and new target [8,10] are both buffered');
    check(s.tracker.getBufferedFrag(2, PlaylistLevelType.MAIN)?.sn === 10, 'tracker still recognizes old sn10 at t=2');
    check(s.tracker.getBufferedFrag(6, PlaylistLevelType.MAIN)?.sn === 11, 'tracker still recognizes old sn11 at t=6');
    check(s.tracker.getState(low.details.fragments[0]) === 'OK', 'old playing fragment stays OK in FragmentTracker');
    check(s.tracker.getState(low.details.fragments[1]) === 'OK', 'old [4,8] fragment stays OK in FragmentTracker');
    check(s.tracker.getState(low.details.fragments[2]) === 'NOT_LOADED', 'deleted old [8,12] fragment is not kept as buffered');
    check(s.tracker.getState(low.details.fragments[3]) === 'NOT_LOADED', 'deleted old [12,16] fragment is evicted from tracker');
    check(s.events.flushing.length === 1, 'the same suffix is not cleaned repeatedly');
    check(s.media.currentTime === 1 && s.media.paused === false, 'no seek/pause/MSE rebuild masked the switch');
    check(s.events.errors.filter((e) => e.fatal).length === 0, 'no fatal error during the chain');
  } finally {
    await s.destroy();
  }
});

add('playout', 'paused switch completes at the earliest boundary b=4 and appends the target', async (check) => {
  const s = createScenario({
    withSourceBuffer: true,
    currentTime: 1,
    paused: true,
    playbackRate: 2,
    bandwidth: 2_000_000,
    ttfb: 100,
    upFactor: 1,
    initialRanges: [{ start: 0, end: 16 }],
  });
  try {
    const { low, high } = makeLevels();
    s.setLevels([low, high], 0);
    for (const frag of low.details.fragments) {
      s.seedBufferedFragment(frag);
    }
    s.sc.state = 'IDLE';

    s.hls.nextLevel = 1;
    check(s.events.flushing[0].startOffset === 4, 'paused mode switches at earliest structural boundary b=4');
    s.completeRemove();
    await s.flushMicrotasks(3);

    const targetRequest = await kit.waitFor(
      () => s.network.requests.find((r) => r.frag.level === 1 && r.frag.sn === 101) || null,
      { timeout: 2000 },
    );
    check(!!targetRequest, 'scheduler requested the b=4 target segment high-101');
    const target = s.sc.fragCurrent;
    check(target && target.start === 4 && target.duration === 4, 'target is the [4,8] 4s fragment');

    s.deliverSyntheticSegment(target, { start: 4, end: 8 });
    s.completeAppend(4, 8);
    const buffered = await waitForFragBuffered(s, { level: 1, sn: 101, timeout: 3000 });
    check(!!buffered, 'b=4 target produced FRAG_BUFFERED');
    await s.flushMicrotasks(2);

    check(s.buffered.contains(2), 'old [0,4] prefix remains');
    check(s.buffered.contains(6), 'new target [4,8] is buffered');
    check(s.tracker.getState(low.details.fragments[0]) === 'OK', 'old playing fragment [0,4] preserved in tracker');
    check(s.media.paused === true && s.media.currentTime === 1, 'playback state untouched (still paused at 1)');
  } finally {
    await s.destroy();
  }
});

add('playout', 'BufferController queue serializes a second remove behind the in-flight one', async (check) => {
  const s = createScenario({
    withSourceBuffer: true,
    currentTime: 1,
    paused: false,
    playbackRate: 1,
    initialRanges: [{ start: 0, end: 16 }],
  });
  try {
    const { low, high } = makeLevels();
    s.setLevels([low, high], 0);
    for (const frag of low.details.fragments) {
      s.seedBufferedFragment(frag);
    }
    s.sc.state = 'IDLE';

    s.hls.nextLevel = 1; // real preserve flush [8, Infinity)
    check(s.strictSb.updating === true, 'first remove is updating');
    check(s.strictSb.operations.filter((o) => o.op === 'remove').length === 1, 'one remove dispatched');

    // A second flush request while the SourceBuffer is updating must queue
    // through the real BufferOperationQueue instead of touching the SB twice.
    s.hls.trigger(Events.BUFFER_FLUSHING, { startOffset: 10, endOffset: 20, type: null });
    check(s.strictSb.operations.filter((o) => o.op === 'remove').length === 1, 'second remove stays queued');

    s.completeRemove(); // completes remove #1 -> queue advances -> remove #2
    await s.flushMicrotasks(2);
    const removes = s.strictSb.operations.filter((o) => o.op === 'remove');
    check(removes.length === 2, 'queued remove executed after the first updateend');
    check(removes[1].start === 10 && removes[1].end === 20, 'queued remove kept its [10,20] range');
    check(s.strictSb.updating === true, 'second remove is now in flight under the strict SB guard');

    s.completeRemove(); // completes remove #2 (helper pops the latest remove op)
    await s.flushMicrotasks(2);
    check(s.strictSb.updating === false, 'queue drained after manual updateend');
    check(s.events.errors.filter((e) => e.fatal).length === 0, 'no fatal errors from queue serialization');
  } finally {
    await s.destroy();
  }
});

module.exports = cases;
