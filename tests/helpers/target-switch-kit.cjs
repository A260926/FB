'use strict';
/**
 * Shared harness for tests/target-switch.cjs and examples/target-switch.cjs.
 *
 * It wires the PRODUCTION M3U8Parser, Hls/StreamController, FragmentTracker
 * and BufferController together. The only doubles are the explicitly allowed
 * environment stand-ins:
 *  - a controllable fake media element / MediaSource / TimeRanges model,
 *  - a network loader double that records the fragments the real scheduler
 *    asks for (and can be driven to completion by the scenario),
 *  - a strict SourceBuffer double that rejects remove/append while `updating`
 *    and requires the scenario to manually complete each operation (firing
 *    `updateend` through the real BufferController queue).
 *
 * The preserve-buffer candidate algorithm and every switch state transition
 * live in production code (`src/controller/preserve-buffer-switch.ts` and
 * `StreamController.preserveBufferOnLevelSwitch`); this kit contains no
 * candidate or switch-state logic.
 */
const path = require('node:path');

const ROOT = path.resolve(__dirname, '..', '..');
const src = (p) => path.join(ROOT, 'src', p);

const Hls = require(src('hls.ts')).default;
const { Events } = require(src('events.ts'));
const M3U8Parser = require(src('loader/m3u8-parser.ts')).default;
const { Level } = require(src('types/level.ts'));
const { AttrList } = require(src('utils/attr-list.ts'));
const { PlaylistLevelType } = require(src('types/loader.ts'));
const { ChunkMetadata } = require(src('types/transmuxer.ts'));
const { LoadStats } = require(src('loader/load-stats.ts'));
const {
  evaluatePreserveBufferSwitch,
  estimatePreserveSwitchFetchDelay,
} = require(src('controller/preserve-buffer-switch.ts'));

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

// Minimal browser element globals so production attach handlers that use
// `instanceof HTMLVideoElement` degrade to "not a real video element" instead
// of throwing ReferenceError under Node. Our FakeMediaElement intentionally
// does not extend these classes.
if (typeof globalThis.HTMLVideoElement === 'undefined') {
  globalThis.HTMLVideoElement = class HTMLVideoElement {};
}
if (typeof globalThis.HTMLMediaElement === 'undefined') {
  globalThis.HTMLMediaElement = class HTMLMediaElement {};
}
if (typeof globalThis.MediaSource === 'undefined') {
  globalThis.MediaSource = class MediaSource {};
}

async function waitFor(predicate, { timeout = 2000, interval = 5 } = {}) {
  const deadline = Date.now() + timeout;
  // eslint-disable-next-line no-constant-condition
  while (true) {
    const value = predicate();
    if (value) {
      return value;
    }
    if (Date.now() > deadline) {
      throw new Error('waitFor timed out');
    }
    await sleep(interval);
  }
}

/** Parse a media playlist with the production M3U8Parser. */
function parsePlaylist(m3u8, url, id) {
  return M3U8Parser.parseLevelPlaylist(
    m3u8,
    url,
    id,
    PlaylistLevelType.MAIN,
    id,
    null,
  );
}

/** Build a production Level carrying parsed details and explicit codecs. */
function createLevel({
  id,
  url,
  m3u8,
  bitrate = 1_000_000,
  videoCodec = 'avc1.42E01E',
  audioCodec = 'mp4a.40.2',
  codecs = `${videoCodec},${audioCodec}`,
  attrs: extraAttrs,
}) {
  const details = parsePlaylist(m3u8, url, id);
  const attrs = new AttrList({
    BANDWIDTH: String(bitrate),
    CODECS: codecs,
    ...(extraAttrs || {}),
  });
  const level = new Level({
    url,
    bitrate,
    name: String(id),
    id,
    attrs,
    videoCodec,
    audioCodec,
  });
  level.details = details;
  return { level, details };
}

/** Minimal mutable TimeRanges implementation with range arithmetic. */
class FakeTimeRanges {
  constructor(ranges = []) {
    this._ranges = ranges
      .map((r) => ({ start: r.start, end: r.end }))
      .sort((a, b) => a.start - b.start || b.end - a.end);
  }
  get length() {
    return this._ranges.length;
  }
  start(index) {
    return this._ranges[index].start;
  }
  end(index) {
    return this._ranges[index].end;
  }
  toArray() {
    return this._ranges.map((r) => ({ ...r }));
  }
  contains(position) {
    return this._ranges.some((r) => position >= r.start && position <= r.end);
  }
  add(start, end) {
    this._ranges.push({ start, end });
    this._ranges.sort((a, b) => a.start - b.start || b.end - a.end);
    // Union overlapping and adjacent ranges, like a browser TimeRanges model.
    const merged = [];
    for (const range of this._ranges) {
      const last = merged[merged.length - 1];
      if (last && range.start <= last.end + 1e-9) {
        last.start = Math.min(last.start, range.start);
        last.end = Math.max(last.end, range.end);
      } else {
        merged.push({ start: range.start, end: range.end });
      }
    }
    this._ranges = merged;
  }
  remove(start, end) {
    const result = [];
    for (const range of this._ranges) {
      const cutStart = Math.max(range.start, start);
      const cutEnd = Math.min(range.end, end);
      if (cutStart >= cutEnd) {
        result.push({ ...range });
      } else {
        if (range.start < cutStart) {
          result.push({ start: range.start, end: cutStart });
        }
        if (cutEnd < range.end) {
          result.push({ start: cutEnd, end: range.end });
        }
      }
    }
    this._ranges = result.sort((a, b) => a.start - b.start || b.end - a.end);
  }
}

function createEventTargetLike() {
  const listeners = new Map();
  return {
    addEventListener(type, fn) {
      if (!listeners.has(type)) {
        listeners.set(type, new Set());
      }
      listeners.get(type).add(fn);
    },
    removeEventListener(type, fn) {
      listeners.get(type)?.delete(fn);
    },
    dispatchEvent(event) {
      const set = listeners.get(event.type);
      if (set) {
        for (const fn of [...set]) {
          fn.call(this, event);
        }
      }
    },
    _listeners: listeners,
  };
}

/**
 * Strict SourceBuffer double: mirrors the browser contract that remove() and
 * appendBuffer() are rejected while `updating` is true. The scenario must call
 * completeRemove/completeAppend, which update the simulated buffered ranges and
 * fire `updateend` through the real BufferController listener.
 */
class StrictFakeSourceBuffer {
  constructor(name, buffered) {
    this.name = name;
    this.updating = false;
    this.buffered = buffered;
    this.timestampOffset = 0;
    this.operations = [];
    this.abortCount = 0;
    Object.assign(this, createEventTargetLike());
  }
  remove(start, end) {
    if (this.updating) {
      throw new Error(
        `StrictFakeSourceBuffer(${this.name}): remove(${start},${end}) while updating`,
      );
    }
    this.updating = true;
    this.operations.push({ op: 'remove', start, end });
  }
  appendBuffer(data) {
    if (this.updating) {
      throw new Error(
        `StrictFakeSourceBuffer(${this.name}): appendBuffer while updating`,
      );
    }
    this.updating = true;
    this.operations.push({
      op: 'append',
      bytes: data && typeof data.byteLength === 'number' ? data.byteLength : 0,
    });
  }
  abort() {
    this.abortCount++;
    this.updating = false;
  }
  changeType() {}
  completeRemove(start, end) {
    this.buffered.remove(start, end);
    this.updating = false;
    this.dispatchEvent({ type: 'updateend', target: this });
  }
  completeAppend(start, end) {
    this.buffered.add(start, end);
    this.updating = false;
    this.dispatchEvent({ type: 'updateend', target: this });
  }
  failUpdate() {
    this.updating = false;
    this.dispatchEvent({ type: 'error', target: this });
    this.dispatchEvent({ type: 'updateend', target: this });
  }
}

class FakeMediaElement {
  constructor({
    currentTime = 0,
    paused = true,
    playbackRate = 1,
    readyState = 0,
    duration = 100,
    buffered,
  } = {}) {
    this.currentTime = currentTime;
    this.paused = paused;
    this.playbackRate = playbackRate;
    this.readyState = readyState;
    this.duration = duration;
    this.buffered = buffered || new FakeTimeRanges();
    this.src = '';
    this.seeking = false;
    this.ended = false;
    this.error = null;
    this.loadCalls = 0;
    Object.assign(this, createEventTargetLike());
  }
  load() {
    this.loadCalls++;
  }
  canPlayType() {
    return 'probably';
  }
  removeAttribute() {}
}

class FakeMediaSource {
  constructor(buffered) {
    this.readyState = 'closed';
    this.duration = 100;
    this._buffered = buffered;
    this.sourceBuffers = [];
    this.endOfStreamCalls = 0;
    Object.assign(this, createEventTargetLike());
  }
  addSourceBuffer(mimeType) {
    const sb = new StrictFakeSourceBuffer('audiovideo', this._buffered);
    sb.mimeType = mimeType;
    this.sourceBuffers.push(sb);
    return sb;
  }
  addSourceBufferVideo(mimeType) {
    const sb = new StrictFakeSourceBuffer('video', this._buffered);
    sb.mimeType = mimeType;
    this.sourceBuffers.push(sb);
    return sb;
  }
  removeSourceBuffer(sb) {
    const index = this.sourceBuffers.indexOf(sb);
    if (index !== -1) {
      this.sourceBuffers.splice(index, 1);
    }
  }
  open() {
    this.readyState = 'open';
    this.dispatchEvent({ type: 'sourceopen', target: this });
  }
  endOfStream() {
    this.endOfStreamCalls++;
    this.readyState = 'ended';
    this.dispatchEvent({ type: 'sourceended', target: this });
  }
  setLiveSeekableRange() {}
  clearLiveSeekableRange() {}
}

/**
 * Network loader double used via config.fLoader. Every fragment load the real
 * scheduler issues creates a new instance (matching FragmentLoader behavior);
 * requests are aggregated on the shared `network` object. Loads stay pending
 * until the scenario resolves or aborts them — the harness drives the
 * parse/append boundary itself so no real transmuxing/media bytes are needed.
 */
function createFakeFragmentLoaderClass(network) {
  return class FakeFragmentLoader {
    constructor() {
      this.stats = new LoadStats();
      this.aborted = false;
      this.context = null;
      this.callbacks = null;
    }
    load(context, _loaderConfig, callbacks) {
      this.context = context;
      this.callbacks = callbacks;
      const request = {
        frag: context.frag,
        url: context.url,
        loader: this,
        aborted: false,
        resolved: false,
      };
      network.requests.push(request);
      network.pending.push(request);
    }
    abort() {
      this.aborted = true;
      const request = network.pending.find((r) => r.loader === this);
      if (request) {
        request.aborted = true;
        network.pending.splice(network.pending.indexOf(request), 1);
      }
      // The network double simulates a cancelled request; it does not settle
      // the FragmentLoader promise, so no abort error/Retry path runs against
      // the scenario after the controller has moved on.
    }
    destroy() {
      this.abort();
    }
    resolve(request, payload = new ArrayBuffer(0)) {
      request.resolved = true;
      const idx = network.pending.indexOf(request);
      if (idx !== -1) {
        network.pending.splice(idx, 1);
      }
      this.callbacks?.onSuccess(
        { data: payload, code: 200 },
        this.stats,
        this.context,
        null,
      );
    }
  };
}

function createCapturedLogger() {
  const logs = [];
  const push = (level) => (...args) => {
    const text = args
      .map((arg) =>
        typeof arg === 'string' ? arg : safeStringify(arg),
      )
      .join(' ');
    logs.push({ level, text, at: Date.now() });
  };
  return {
    logs,
    trace: () => {},
    debug: push('debug'),
    log: push('log'),
    info: push('info'),
    warn: push('warn'),
    error: push('error'),
  };
}

function safeStringify(value) {
  try {
    return JSON.stringify(value);
  } catch {
    return String(value);
  }
}

/**
 * Create a fully wired scenario: real Hls instance (real controllers,
 * FragmentTracker, BufferController) with the fake environment installed.
 *
 * options:
 *  - preserve: config.preserveBufferOnLevelSwitch (default true)
 *  - currentTime/paused/playbackRate/readyState/duration for the fake media
 *  - initialRanges: initial raw buffered ranges shared by media and SourceBuffer
 *  - bandwidth/ttfb/factor overrides applied as own properties on the hls
 *    instance (like the baseline harness)
 *  - withSourceBuffer: run the real attachMedia + BUFFER_CODECS path so the
 *    real BufferController queue owns a StrictFakeSourceBuffer
 *  - extraConfig: additional Hls config
 */
function createScenario(options = {}) {
  const {
    preserve = true,
    currentTime = 1,
    paused = false,
    playbackRate = 1,
    readyState = 4,
    mediaDuration = 100,
    initialRanges = [{ start: 0, end: 16 }],
    bandwidth = 2_000_000,
    ttfb = 100,
    upFactor = 1,
    withSourceBuffer = false,
    extraConfig = {},
  } = options;

  const logger = createCapturedLogger();
  const network = { requests: [], pending: [] };
  const fLoader = createFakeFragmentLoaderClass(network);
  const playlistNetwork = { requests: [], pending: [] };
  const pLoader = createFakeFragmentLoaderClass(playlistNetwork);

  const hls = new Hls({
    autoStartLoad: false,
    enableWorker: false,
    debug: logger,
    preserveBufferOnLevelSwitch: preserve,
    abrBandWidthUpFactor: upFactor,
    fLoader,
    pLoader,
    ...extraConfig,
  });

  // Deterministic estimates (own properties shadow the ABR estimator getters).
  Object.defineProperty(hls, 'bandwidthEstimate', {
    value: bandwidth,
    configurable: true,
  });
  Object.defineProperty(hls, 'ttfbEstimate', {
    value: ttfb,
    configurable: true,
  });

  const sc = hls.streamController;
  const bc = hls.bufferController;
  const tracker = sc.fragmentTracker;

  const buffered = new FakeTimeRanges(initialRanges);
  const media = new FakeMediaElement({
    currentTime,
    paused,
    playbackRate,
    readyState,
    duration: mediaDuration,
    buffered,
  });

  const events = {
    flushing: [],
    flushed: [],
    fragLoading: [],
    fragBuffered: [],
    bufferAppending: [],
    levelLoaded: [],
    levelSwitched: [],
    errors: [],
  };
  hls.on(Events.BUFFER_FLUSHING, (_e, data) => events.flushing.push(data));
  hls.on(Events.BUFFER_FLUSHED, (_e, data) => events.flushed.push(data));
  hls.on(Events.FRAG_LOADING, (_e, data) => events.fragLoading.push(data));
  hls.on(Events.FRAG_BUFFERED, (_e, data) => events.fragBuffered.push(data));
  hls.on(Events.BUFFER_APPENDING, (_e, data) =>
    events.bufferAppending.push(data),
  );
  hls.on(Events.LEVEL_LOADED, (_e, data) => events.levelLoaded.push(data));
  hls.on(Events.LEVEL_SWITCHED, (_e, data) => events.levelSwitched.push(data));
  hls.on(Events.ERROR, (_e, data) => events.errors.push(data));

  let fakeMediaSource = null;
  let strictSb = null;
  const originalMediaSource = globalThis.MediaSource;
  const originalCreateObjectURL = globalThis.URL?.createObjectURL;

  if (withSourceBuffer) {
    fakeMediaSource = new FakeMediaSource(buffered);
    globalThis.MediaSource = class {
      constructor() {
        return fakeMediaSource;
      }
      static isTypeSupported() {
        return true;
      }
    };
    if (globalThis.URL) {
      globalThis.URL.createObjectURL = () => 'blob:target-switch-fake';
      globalThis.URL.revokeObjectURL = () => {};
    }
    hls.attachMedia(media);
    fakeMediaSource.open();

    // Create the single muxed audiovideo SourceBuffer through the real
    // BufferController codec/track path.
    hls.trigger(Events.BUFFER_CODECS, {
      audiovideo: {
        id: PlaylistLevelType.MAIN,
        type: 'audiovideo',
        codec: 'avc1.42E01E,mp4a.40.2',
        levelCodec: 'avc1.42E01E,mp4a.40.2',
        container: 'video/mp2t',
        metadata: undefined,
        supplemental: undefined,
      },
    });
    strictSb = fakeMediaSource.sourceBuffers[0] || null;
  } else {
    // Lightweight wiring for candidate/event unit cases: the stream controller
    // uses the fake media directly; the real BufferController has no tracks.
    sc.media = media;
    sc.mediaBuffer = media;
  }

  sc._hasEnoughToStart = true;
  // Keep the LevelController's manual index consistent so hls.nextLoadLevel
  // resolves to the levels we attach to the StreamController.
  hls.levelController.manualLevelIndex = 0;

  const scenario = {
    hls,
    sc,
    bc,
    tracker,
    media,
    buffered,
    logger,
    network,
    playlistNetwork,
    events,
    get strictSb() {
      return strictSb;
    },
    get fakeMediaSource() {
      return fakeMediaSource;
    },
    /** Attach parsed levels (indices must match fragment.level / array order). */
    setLevels(levelEntries, currentIndex = 0) {
      const levels = levelEntries.map((entry) => entry.level || entry);
      sc.levels = levels;
      sc.level = currentIndex;
      sc.levelLastLoaded = levels[currentIndex] || null;
      hls.levelController._levels = levels;
      hls.levelController.currentLevelIndex = currentIndex;
      hls.levelController.currentLevel = levels[currentIndex] || null;
      return levels;
    },
    /**
     * Register an already-buffered old fragment in the production
     * FragmentTracker (entity + buffered flag, as a completed load/append
     * would) and then run the real BUFFER_APPENDED/FRAG_BUFFERED bookkeeping so
     * its buffered time range and eviction behavior are production-driven.
     */
    seedBufferedFragment(frag, rangeStart = frag.start, rangeEnd = frag.end) {
      frag.setElementaryStreamInfo(
        ElementaryStreamTypes.AUDIOVIDEO,
        rangeStart,
        rangeEnd,
        rangeStart,
        rangeEnd,
      );
      // Create the tracker entity the way FRAG_LOADED would, and mark it
      // buffered (fragBuffered force-creates the entity).
      tracker.fragBuffered(frag, true);
      const chunkMeta = new ChunkMetadata(
        frag.level,
        frag.sn,
        1,
        0,
        -1,
        false,
        frag.duration,
        false,
      );
      hls.trigger(Events.BUFFER_APPENDED, {
        type: 'audiovideo',
        frag,
        part: null,
        chunkMeta,
        parent: PlaylistLevelType.MAIN,
        timeRanges: { audiovideo: buffered },
      });
      hls.trigger(Events.FRAG_BUFFERED, {
        frag,
        part: null,
        stats: frag.stats,
        id: PlaylistLevelType.MAIN,
        chunkMeta,
      });
      return chunkMeta;
    },
    /**
     * Drive the demux/remux boundary for a selected fragment using the real
     * StreamController completion/flush handlers (the network/transmux edge
     * is the stand-in). This queues the real BufferController append op.
     * The FragmentTracker entity is registered as a completed load would do;
     * the subsequent real FRAG_BUFFERED bookkeeping fills its buffered range.
     */
    deliverSyntheticSegment(frag, { start = frag.start, end = frag.end } = {}) {
      tracker.fragBuffered(frag, true);
      const chunkMeta = new ChunkMetadata(
        frag.level,
        frag.sn,
        1,
        0,
        -1,
        false,
        frag.duration,
        false,
      );
      const payload = new Uint8Array(new ArrayBuffer(64));
      const track = {
        type: ElementaryStreamTypes.AUDIOVIDEO,
        data1: payload,
        data2: undefined,
        startPTS: start,
        endPTS: end,
        startDTS: start,
        endDTS: end,
        independent: true,
        firstKeyFrame: false,
        dropped: false,
      };
      sc._handleTransmuxComplete({ remuxResult: { video: track }, chunkMeta });
      sc._handleTransmuxerFlush(chunkMeta);
      return chunkMeta;
    },
    /** Manually complete the current remove operation on the strict SB. */
    completeRemove() {
      const op = strictSb?.operations.filter((o) => o.op === 'remove').pop();
      if (!strictSb || !op) {
        throw new Error('no pending remove operation to complete');
      }
      strictSb.completeRemove(op.start, op.end);
      return op;
    },
    /** Manually complete the current append operation on the strict SB. */
    completeAppend(start, end) {
      if (!strictSb) {
        throw new Error('no SourceBuffer wired');
      }
      strictSb.completeAppend(start, end);
    },
    async flushMicrotasks(count = 5) {
      for (let i = 0; i < count; i++) {
        await Promise.resolve();
        await sleep(0);
      }
    },
    async destroy() {
      try {
        hls.destroy();
      } catch (err) {
        // destruction must not mask the scenario result
        logger.warn(`destroy error: ${err && err.message}`);
      }
      if (originalMediaSource === undefined) {
        delete globalThis.MediaSource;
      } else {
        globalThis.MediaSource = originalMediaSource;
      }
      if (globalThis.URL && originalCreateObjectURL) {
        globalThis.URL.createObjectURL = originalCreateObjectURL;
      }
    },
  };

  return scenario;
}

const ElementaryStreamTypes = { AUDIOVIDEO: 'audiovideo' };

/** Emit a production-shape LEVEL_LOADED event for a parsed level. */
function emitLevelLoaded(scenario, levelId, level, details) {
  scenario.hls.trigger(Events.LEVEL_LOADED, {
    level: levelId,
    levelInfo: level,
    details,
    stats: { loading: { start: 0, first: 0, end: 0 } },
    withoutMultiVariant: true,
  });
}

/** Collect FRAG_BUFFERED events matching a level/sn with a timeout. */
async function waitForFragBuffered(scenario, { level, sn, timeout = 3000 } = {}) {
  return waitFor(
    () =>
      scenario.events.fragBuffered.find(
        (d) =>
          d.frag &&
          (level === undefined || d.frag.level === level) &&
          (sn === undefined || d.frag.sn === sn),
      ) || null,
    { timeout },
  );
}

module.exports = {
  ROOT,
  src,
  Hls,
  Events,
  M3U8Parser,
  Level,
  AttrList,
  PlaylistLevelType,
  ChunkMetadata,
  LoadStats,
  evaluatePreserveBufferSwitch,
  estimatePreserveSwitchFetchDelay,
  sleep,
  waitFor,
  parsePlaylist,
  createLevel,
  FakeTimeRanges,
  StrictFakeSourceBuffer,
  FakeMediaElement,
  FakeMediaSource,
  createScenario,
  emitLevelLoaded,
  waitForFragBuffered,
};
