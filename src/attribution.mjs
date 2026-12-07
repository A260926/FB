// Attribution of sampled CPU time to call paths over a time window.
//
// Profile clock semantics (see docs/selection.md):
//   t[i] = startTime + sum(timeDeltas[0..i])
//   sample i covers [t[i], t[i + 1]), the last sample ends at endTime
//   [startTime, t[0]) is the unattributed initial gap.
//
// Durations are intersected with the requested window before they are added
// to the full call path of a sample.  Samples are never averaged or spread by
// hit counts; each sample's clipped duration is attributed verbatim.

const FRAME_KEYS = ['functionName', 'url', 'lineNumber', 'columnNumber'];

function frameOf(callFrame) {
  return {
    functionName: callFrame.functionName,
    url: callFrame.url,
    lineNumber: callFrame.lineNumber,
    columnNumber: callFrame.columnNumber,
  };
}

// Stable sibling ordering key: lexicographic order over the JSON encoding of
// the four-tuple frame identity (scriptId deliberately excluded).
function frameKey(frame) {
  return JSON.stringify([
    frame.functionName,
    frame.url,
    frame.lineNumber,
    frame.columnNumber,
  ]);
}

function overlap(a, b, from, to) {
  const left = Math.max(a, from);
  const right = Math.min(b, to);
  return right > left ? right - left : 0;
}

function buildParentMap(nodes) {
  const parentOf = new Map();
  for (const node of nodes) {
    for (const child of node.children || []) parentOf.set(child, node.id);
  }
  return parentOf;
}

function validateFocus(nodes, focus, nodeById, root) {
  if (!Array.isArray(focus)) throw new RangeError('focus must be an array');
  if (focus.length === 0) return;
  if (!root || focus[0] !== root.id) {
    throw new RangeError('focus must be a complete root-to-node path');
  }
  let cursor = root;
  for (let i = 1; i < focus.length; i++) {
    const id = focus[i];
    const node = nodeById.get(id);
    if (!node || !(cursor.children || []).includes(id)) {
      throw new RangeError('focus must be a complete root-to-node path');
    }
    cursor = node;
  }
}

function validateWindow(profile, from, to) {
  if (!Number.isFinite(from) || !Number.isFinite(to)) {
    throw new RangeError('window bounds must be finite');
  }
  if (from > to) throw new RangeError('window from must not exceed to');
  if (from < profile.startTime || to > profile.endTime) {
    throw new RangeError('window must lie within the profile clock');
  }
}

export function analyze(profile, selection) {
  const {from, to, focus = []} = selection || {};
  if (!profile || !Array.isArray(profile.nodes)) {
    throw new RangeError('a profile is required');
  }
  validateWindow(profile, from, to);

  const {nodes, samples, timeDeltas} = profile;
  if (!Array.isArray(samples) || !Array.isArray(timeDeltas)) {
    throw new RangeError('samples and timeDeltas are required');
  }
  if (samples.length !== timeDeltas.length) {
    throw new RangeError('samples and timeDeltas must have equal length');
  }

  const nodeById = new Map(nodes.map((node) => [node.id, node]));
  const parentOf = buildParentMap(nodes);
  const root = nodes.find((node) => !parentOf.has(node.id));
  validateFocus(nodes, focus, nodeById, root);

  // Sampling instants.  timeDeltas[i] advances from the previous sample
  // (or from startTime for i === 0).
  const times = new Array(samples.length);
  let clock = profile.startTime;
  for (let i = 0; i < samples.length; i++) {
    const delta = timeDeltas[i];
    if (!Number.isFinite(delta) || delta < 0) {
      throw new RangeError('timeDeltas must be nonnegative');
    }
    clock += delta;
    times[i] = clock;
  }

  // Root-to-node ID paths, cached across samples.
  const pathCache = new Map();
  function pathOf(id) {
    if (pathCache.has(id)) return pathCache.get(id);
    const path = [];
    const seen = new Set();
    let cursor = id;
    while (cursor !== undefined) {
      if (seen.has(cursor)) throw new RangeError('nodes contain a cycle');
      seen.add(cursor);
      path.push(cursor);
      cursor = parentOf.get(cursor);
    }
    path.reverse();
    pathCache.set(id, path);
    return path;
  }

  const childMaps = new WeakMap();
  function ensureChild(parent, frame) {
    let map = childMaps.get(parent);
    if (!map) {
      map = new Map();
      childMaps.set(parent, map);
    }
    const key = frameKey(frame);
    let child = map.get(key);
    if (!child) {
      child = {frame, self: 0, total: 0, children: []};
      map.set(key, child);
      parent.children.push(child);
    }
    return child;
  }

  // Add one clipped sample duration along a view path.  Every node on the
  // path gains the duration in total; only the final node of the view gains
  // it in self.
  function addPath(rootNode, frames, weight) {
    rootNode.total += weight;
    let current = rootNode;
    for (const frame of frames) {
      current = ensureChild(current, frame);
      current.total += weight;
    }
    if (frames.length > 0) current.self += weight;
  }

  const topDown = {frame: null, self: 0, total: 0, children: []};
  const bottomUp = {frame: null, self: 0, total: 0, children: []};
  let total = 0;

  for (let i = 0; i < samples.length; i++) {
    const start = times[i];
    const end = i + 1 < samples.length ? times[i + 1] : profile.endTime;
    const weight = overlap(start, end, from, to);
    if (weight <= 0) continue;

    const path = pathOf(samples[i]);
    if (focus.length > 0) {
      if (path.length < focus.length) continue;
      let matches = true;
      for (let j = 0; j < focus.length; j++) {
        if (path[j] !== focus[j]) {
          matches = false;
          break;
        }
      }
      if (!matches) continue;
    }

    // Keep the complete original caller path in both views; the focus only
    // filters which samples are retained.
    const frames = [];
    for (let j = 1; j < path.length; j++) {
      const node = nodeById.get(path[j]);
      if (!node) throw new RangeError('sample references an unknown node');
      frames.push(frameOf(node.callFrame));
    }

    total += weight;
    addPath(topDown, frames, weight);
    addPath(bottomUp, frames.slice().reverse(), weight);
  }

  // Only the clipped initial sampling gap counts as unattributed, and only
  // when the whole profile is in view (no focus).
  const firstSampleTime = samples.length > 0 ? times[0] : profile.endTime;
  const unattributed =
    focus.length === 0 ? overlap(profile.startTime, firstSampleTime, from, to) : 0;

  function sortTree(node) {
    node.children.sort((a, b) => {
      const ka = frameKey(a.frame);
      const kb = frameKey(b.frame);
      return ka < kb ? -1 : ka > kb ? 1 : 0;
    });
    for (const child of node.children) sortTree(child);
  }
  sortTree(topDown);
  sortTree(bottomUp);

  return {total, unattributed, topDown, bottomUp};
}
