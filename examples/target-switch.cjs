'use strict';
/**
 * examples/target-switch.cjs
 *
 * Self-contained demonstration of the opt-in `preserveBufferOnLevelSwitch`
 * mode. It constructs two aligned HLS playlists (same codec, muxed
 * audio/video full segments, both declaring EXT-X-INDEPENDENT-SEGMENTS),
 * wires the production Hls/StreamController/FragmentTracker/BufferController
 * chain to a controllable clock-free media environment and a strict
 * SourceBuffer double, then drives a `hls.nextLevel` switch at the earliest
 * feasible aligned boundary.
 *
 * Run:
 *   node --require task_support/load-source.cjs examples/target-switch.cjs
 *
 * On success the last line is `HLS_SWITCH_DEMO_OK`.
 */
require('../task_support/load-source.cjs');

const kit = require('../tests/helpers/target-switch-kit.cjs');

const { Events, PlaylistLevelType, waitForFragBuffered } = kit;

function log(line) {
  console.log(`[target-switch-demo] ${line}`);
}

// Old level: 4s segments covering [0,16], currently playing fragment [0,4]
// at playhead t=1 with 2x playback.
const LOW_PLAYLIST = `#EXTM3U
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

// Target level: timeline-aligned starts 0/4/8/10/12 with durations
// 4/4/2/2/4. Bandwidth 2 Mbps, target max bitrate 1 Mbps, TTFB 100 ms,
// abrBandWidthUpFactor=1 (same numbers as the task specification).
//  - b=4 (4s segment): T=1+0.1+1e6*4/(2e6)=3.1s -> playhead at arrival
//    1+2*3.1=7.2 > 4 -> not feasible.
//  - b=8 (2s segment): T=1+0.1+1e6*2/(2e6)=2.1s -> playhead at arrival
//    1+2*2.1=5.2 <= 8 -> earliest feasible boundary.
const HIGH_PLAYLIST = `#EXTM3U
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

async function main() {
  log('Constructing two timeline-aligned playlists with production M3U8Parser...');
  const low = kit.createLevel({
    id: 0,
    url: 'https://demo.invalid/low/index.m3u8',
    m3u8: LOW_PLAYLIST,
    bitrate: 1_000_000,
  });
  const high = kit.createLevel({
    id: 1,
    url: 'https://demo.invalid/high/index.m3u8',
    m3u8: HIGH_PLAYLIST,
    bitrate: 1_000_000,
  });
  log(
    `old level fragments: ${low.details.fragments
      .map((f) => `sn${f.sn}@[${f.start},${f.end}]cc${f.cc}`)
      .join(' ')} independent=${low.details.independentSegments}`,
  );
  log(
    `target fragments: ${high.details.fragments
      .map((f) => `sn${f.sn}@[${f.start},${f.end}]cc${f.cc} d=${f.duration}`)
      .join(' ')} independent=${high.details.independentSegments}`,
  );

  // Production hls.js logger, streamed to stdout as the real chain runs.
  const demoLogger = {
    trace() {},
    debug(...args) {
      console.log('[hls:debug]', args.map(String).join(' '));
    },
    log(...args) {
      console.log('[hls:log]', args.map(String).join(' '));
    },
    info(...args) {
      console.log('[hls:info]', args.map(String).join(' '));
    },
    warn(...args) {
      console.warn('[hls:warn]', args.map(String).join(' '));
    },
    error(...args) {
      console.error('[hls:error]', args.map(String).join(' '));
    },
  };

  const scenario = kit.createScenario({
    withSourceBuffer: true,
    preserve: true,
    currentTime: 1,
    paused: false,
    playbackRate: 2,
    bandwidth: 2_000_000,
    ttfb: 100,
    upFactor: 1,
    initialRanges: [{ start: 0, end: 16 }],
    extraConfig: { debug: demoLogger },
  });

  // Extra narration of the production event stream.
  scenario.hls.on(Events.BUFFER_FLUSHING, (_e, d) => {
    log(`event BUFFER_FLUSHING type=${d.type || 'all'} range=[${d.startOffset},${d.endOffset}]`);
  });
  scenario.hls.on(Events.BUFFER_FLUSHED, (_e, d) => {
    log(`event BUFFER_FLUSHED type=${d.type} range=[${d.start},${d.end}]`);
  });
  scenario.hls.on(Events.FRAG_LOADING, (_e, d) => {
    log(`event FRAG_LOADING level=${d.frag.level} sn=${d.frag.sn} start=${d.frag.start}`);
  });
  scenario.hls.on(Events.FRAG_BUFFERED, (_e, d) => {
    log(`event FRAG_BUFFERED level=${d.frag.level} sn=${d.frag.sn} range=[${d.frag.start},${d.frag.end}]`);
  });

  try {
    scenario.setLevels([low, high], 0);

    log('Seeding the old buffer: all four low-level fragments are already appended (real FragmentTracker records)...');
    for (const frag of low.details.fragments) {
      scenario.seedBufferedFragment(frag);
    }
    log(`fake SourceBuffer buffered before switch: ${JSON.stringify(scenario.buffered.toArray())}`);
    log('playhead=1s, playbackRate=2, bandwidth=2Mbps, target maxBitrate=1Mbps, ttfb=100ms, upFactor=1');

    log('Calling hls.nextLevel = 1 (quality menu switch through hls.nextLevel)...');
    scenario.sc.state = 'IDLE';
    scenario.hls.nextLevel = 1;

    const flush = scenario.events.flushing[0];
    if (!flush || flush.startOffset !== 8 || flush.endOffset !== Infinity) {
      throw new Error(`unexpected flush scope: ${JSON.stringify(flush)}`);
    }
    log(`preserve switch decided boundary b=${flush.startOffset} and queued the real BufferController remove`);
    log(`strict SourceBuffer operations: ${JSON.stringify(scenario.strictSb.operations)}`);

    // Manually complete the remove (browser fires updateend); the real
    // BufferController queue emits BUFFER_FLUSHED and the stream controller
    // re-schedules from b=8.
    log('Manually completing SourceBuffer.remove -> updateend through the real queue...');
    scenario.completeRemove();
    await scenario.flushMicrotasks(3);
    log(`buffered ranges after remove: ${JSON.stringify(scenario.buffered.toArray())}`);

    const targetRequest = await kit.waitFor(
      () => scenario.network.requests.find((r) => r.frag.level === 1 && r.frag.sn === 102) || null,
      { timeout: 3000 },
    );
    if (!targetRequest) {
      throw new Error('target b=8 fragment was not requested by the real scheduler');
    }
    log(`real scheduler requested target segment: ${targetRequest.url}`);

    // Deliver the parsed segment through the production stream-controller
    // handlers; the BufferController queues the append on the strict SB.
    const target = scenario.sc.fragCurrent;
    if (!target || target.sn !== 102 || target.start !== 8) {
      throw new Error(`scheduler selected wrong fragment: ${target && `${target.level}/${target.sn}@${target.start}`}`);
    }
    log(`Driving parse/append boundary for target sn=${target.sn} [${target.start},${target.end}]...`);
    scenario.deliverSyntheticSegment(target, { start: 8, end: 10 });
    log(`SourceBuffer append queued; operations: ${JSON.stringify(scenario.strictSb.operations.map((o) => o.op))}`);

    log('Manually completing SourceBuffer.append -> updateend...');
    scenario.completeAppend(8, 10);
    const buffered = await waitForFragBuffered(scenario, { level: 1, sn: 102, timeout: 3000 });
    if (!buffered) {
      throw new Error('target fragment never produced FRAG_BUFFERED');
    }
    await scenario.flushMicrotasks(3);

    log(`final buffered ranges: ${JSON.stringify(scenario.buffered.toArray())}`);
    log(
      `tracker at t=2 -> ${scenario.tracker.getBufferedFrag(2, PlaylistLevelType.MAIN)?.sn} (old sn10); ` +
        `at t=6 -> ${scenario.tracker.getBufferedFrag(6, PlaylistLevelType.MAIN)?.sn} (old sn11); ` +
        `old sn12 state=${scenario.tracker.getState(low.details.fragments[2])}`,
    );

    // Success criteria for the demo.
    const checks = [
      ['flush starts at b=8', flush.startOffset === 8],
      ['old prefix t=2 still buffered', scenario.buffered.contains(2)],
      ['old prefix t=6 still buffered', scenario.buffered.contains(6)],
      ['new target t=9 buffered', scenario.buffered.contains(9)],
      ['old suffix t=14 removed', !scenario.buffered.contains(14)],
      ['target FRAG_BUFFERED sn102', !!buffered],
      ['no fatal error', scenario.events.errors.filter((e) => e.fatal).length === 0],
      ['no seek/pause rebuild', scenario.media.currentTime === 1 && scenario.media.paused === false],
    ];
    let failed = false;
    for (const [label, ok] of checks) {
      log(`${ok ? 'PASS' : 'FAIL'}: ${label}`);
      if (!ok) {
        failed = true;
      }
    }
    if (failed) {
      throw new Error('demo success criteria failed');
    }

    log('Preserve-buffer level switch demo completed successfully.');
    console.log('HLS_SWITCH_DEMO_OK');
  } finally {
    await scenario.destroy();
  }
}

main().catch((err) => {
  console.error('[target-switch-demo] FATAL', err);
  process.exitCode = 1;
});
