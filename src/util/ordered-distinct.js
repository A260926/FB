import { key } from './key-function.js';
import { NULL } from './null.js';

// Binary min-heap of records { p, node, level }, ordered by position p.
function heapPush(heap, record) {
  let i = heap.push(record) - 1;
  while (i > 0) {
    const j = (i - 1) >> 1;
    if (heap[j].p <= heap[i].p) break;
    const t = heap[j];
    heap[j] = heap[i];
    heap[i] = t;
    i = j;
  }
}

function heapPop(heap) {
  const top = heap[0];
  const last = heap.pop();
  const n = heap.length;
  if (n > 0) {
    heap[0] = last;
    let i = 0;
    for (;;) {
      const l = 2 * i + 1;
      if (l >= n) break;
      const r = l + 1;
      const m = r < n && heap[r].p < heap[l].p ? r : l;
      if (heap[m].p >= heap[i].p) break;
      const t = heap[m];
      heap[m] = heap[i];
      heap[i] = t;
      i = m;
    }
  }
  return top;
}

// Randomized treap keyed by first-occurrence position, used to enumerate
// values in first-occurrence order in O(k) time.
function split(root, pos) {
  if (!root) return [null, null];
  if (root.pos < pos) {
    const [l, r] = split(root.right, pos);
    root.right = l;
    return [root, r];
  } else {
    const [l, r] = split(root.left, pos);
    root.left = r;
    return [l, root];
  }
}

function merge(a, b) {
  if (!a) return b;
  if (!b) return a;
  if (a.prio < b.prio) {
    a.right = merge(a.right, b);
    return a;
  } else {
    b.left = merge(a, b.left);
    return b;
  }
}

function insert(root, node) {
  node.left = node.right = null;
  if (!root) return node;
  if (node.prio < root.prio) {
    const [l, r] = split(root, node.pos);
    node.left = l;
    node.right = r;
    return node;
  }
  if (node.pos < root.pos) root.left = insert(root.left, node);
  else root.right = insert(root.right, node);
  return root;
}

function erase(root, pos) {
  if (!root) return null;
  if (root.pos === pos) return merge(root.left, root.right);
  if (pos < root.pos) root.left = erase(root.left, pos);
  else root.right = erase(root.right, pos);
  return root;
}

/**
 * A distinct-value accumulator for sliding (streaming) windows.
 *
 * Unlike a plain Map-backed counter, this keeps values in the order of their
 * first occurrence *within the current window*, independent of values that
 * have previously entered and left the window. This makes windowed `mode` and
 * `array_agg_distinct` results identical to a direct aggregation over the same
 * window contents.
 *
 * Values are tracked by observation order (a monotonically advancing counter),
 * which mirrors row order for the sliding-window scans performed by the window
 * verb: rows enter and leave in increasing position order, so each value's
 * live occurrences can be maintained as a FIFO queue.
 *
 * Live values are also bucketed by count. Buckets form a doubly linked list
 * sorted by count, with the highest count at the tail. Each bucket holds a
 * lazy min-heap of values keyed by first-occurrence position, so the mode (the
 * most frequent value, earliest first occurrence breaking ties) is available
 * in amortized O(log n) time rather than a full scan over all distinct values.
 *
 * Value enumeration in first-occurrence order (needed by array_agg_distinct)
 * uses an auxiliary treap, which is only built when requested.
 */
export function orderedDistinct(ordered = true, values = true) {
  // Count-only use (ordered = false) skips first-occurrence bookkeeping,
  // which is only needed to reproduce mode and array_agg_distinct results.
  // The values flag further skips ordered value enumeration when only the
  // mode is consumed.
  return ordered
    ? orderedAccumulator(values)
    : countAccumulator();
}

function countAccumulator() {
  const map = new Map();
  return {
    count: () => map.size,
    values: () => Array.from(map.values(), _ => _.v),
    increment(v) {
      const k = key(v);
      const e = map.get(k);
      e ? ++e.n : map.set(k, { v, n: 1 });
    },
    decrement(v) {
      const k = key(v);
      const e = map.get(k);
      if (e) e.n === 1 ? map.delete(k) : --e.n;
    },
    forEach(fn) {
      map.forEach(({ v, n }) => fn(v, n));
    },
    mode() {
      let value = NULL;
      let max = 0;
      map.forEach(e => {
        if (e.n > max) {
          max = e.n;
          value = e.v;
        }
      });
      return value;
    }
  };
}

function orderedAccumulator(useTree) {
  const map = new Map();    // key -> node
  const levels = new Map(); // count -> level
  let head = null;          // lowest count level
  let tail = null;          // highest count level
  let root = null;          // treap of live values by first-occurrence pos
  let clock = 0;            // observation counter
  let seed = 0x9e3779b9;    // deterministic treap priority seed

  const isLive = (node, record) =>
    node.alive && node.level === record.level && node.pos === record.p;

  const priority = () => {
    seed ^= seed << 13;
    seed ^= seed >>> 17;
    seed ^= seed << 5;
    return seed >>> 0;
  };

  function linkAfter(level, ref) {
    levels.set(level.count, level);
    level.prev = ref;
    level.next = ref.next;
    if (ref.next) ref.next.prev = level;
    else tail = level;
    ref.next = level;
  }

  function linkBefore(level, ref) {
    levels.set(level.count, level);
    level.next = ref;
    level.prev = ref.prev;
    if (ref.prev) ref.prev.next = level;
    else head = level;
    ref.prev = level;
  }

  function removeLevel(level) {
    if (--level.size === 0) {
      levels.delete(level.count);
      if (level.prev) level.prev.next = level.next;
      else head = level.next;
      if (level.next) level.next.prev = level.prev;
      else tail = level.prev;
      level.prev = level.next = null;
    }
  }

  // move a node to the bucket for the given count
  function setCount(node, count) {
    const old = node.level;
    if (old && old.count === count) return;
    let level = levels.get(count);
    if (!level) {
      level = { count, size: 0, heap: [], prev: null, next: null };
      if (old) {
        count > old.count ? linkAfter(level, old) : linkBefore(level, old);
      } else if (head) {
        // a new value always starts at the minimum count
        linkBefore(level, head);
      } else {
        head = tail = level;
        levels.set(count, level);
      }
    }
    node.level = level;
    heapPush(level.heap, { p: node.pos, node, level });
    ++level.size;
    if (old) removeLevel(old);
  }

  return {
    count() {
      return map.size;
    },

    values() {
      const values = [];
      if (!useTree) {
        // no order-sensitive consumer: iteration order is unspecified
        map.forEach(e => values.push(e.v));
        return values;
      }
      const stack = [];
      let node = root;
      while (node || stack.length) {
        while (node) {
          stack.push(node);
          node = node.left;
        }
        node = stack.pop();
        values.push(node.v);
        node = node.right;
      }
      return values;
    },

    increment(v) {
      const k = key(v);
      ++clock;
      let node = map.get(k);
      if (node) {
        ++node.n;
        node.occ.push(clock);
        setCount(node, node.n);
      } else {
        node = {
          v,
          n: 1,
          pos: clock,
          occ: [clock],
          occHead: 0,
          level: null,
          alive: true,
          prio: 0,
          left: null,
          right: null
        };
        map.set(k, node);
        if (useTree) {
          node.prio = priority();
          root = insert(root, node);
        }
        setCount(node, 1);
      }
    },

    decrement(v) {
      const k = key(v);
      const node = map.get(k);
      if (!node) return;
      const p = node.occ[node.occHead++];
      if (--node.n === 0) {
        map.delete(k);
        node.alive = false;
        if (useTree) root = erase(root, node.pos);
        removeLevel(node.level);
        node.level = null;
        return;
      }
      if (p === node.pos) {
        // the earliest occurrence left; advance to the next one
        if (useTree) root = erase(root, p);
        node.pos = node.occ[node.occHead];
        if (useTree) root = insert(root, node);
        const level = node.level;
        if (level.count === node.n) {
          heapPush(level.heap, { p: node.pos, node, level });
          return;
        }
      }
      setCount(node, node.n);
    },

    forEach(fn) {
      if (!useTree) {
        map.forEach(e => fn(e.v, e.n));
        return;
      }
      const stack = [];
      let node = root;
      while (node || stack.length) {
        while (node) {
          stack.push(node);
          node = node.left;
        }
        node = stack.pop();
        fn(node.v, node.n);
        node = node.right;
      }
    },

    mode() {
      let level = tail;
      while (level) {
        const heap = level.heap;
        while (heap.length) {
          const record = heap[0];
          if (isLive(record.node, record)) {
            return record.node.v;
          }
          heapPop(heap);
        }
        level = level.prev;
      }
      return NULL;
    }
  };
}
