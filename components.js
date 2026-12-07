// Stateful component layer built on top of the upstream Superfine h/text/patch
// chain. A component descriptor (component()) is a marked child entry; the
// reconciler below owns component instances/state and delegates every plain
// element/text commit to Superfine's patch.
import { h, text, patch } from './vendor/superfine/index.js';

const TEXT_NODE = 3; // matches Superfine's TEXT_NODE vnode type

const COMPONENT_BRAND = Symbol('component-descriptor');
const typeIds = new WeakMap();
let typeSeq = 0;

function typeToken(Type) {
  let id = typeIds.get(Type);
  if (id === undefined) {
    id = 'type' + ++typeSeq;
    typeIds.set(Type, id);
  }
  return id;
}

// A component descriptor. `key` is a non-empty string unique among the
// component entries of the same child list.
export function component(Type, key, props) {
  if (typeof Type !== 'function') throw new Error('component: Type must be a function');
  if (typeof key !== 'string' || key.length === 0) {
    throw new Error('component: key must be a non-empty string');
  }
  return { [COMPONENT_BRAND]: true, Type, key, props: props === undefined || props === null ? {} : props };
}

export function isComponentDescriptor(value) {
  return value !== null && typeof value === 'object' && value[COMPONENT_BRAND] === true;
}

const scheduleMicrotask =
  typeof queueMicrotask === 'function'
    ? (fn) => queueMicrotask(fn)
    : (fn) => Promise.resolve().then(fn);

// Per-mount scheduler: coalesces invalidations of the same instance, drains
// dirty instances depth-first (parents before descendants) in rounds until the
// queue is empty, and lets flush() wait for the whole settled cycle.
function createScheduler() {
  const dirty = new Set();
  let scheduled = false;
  let draining = false;
  let waiters = [];

  function kick() {
    if (scheduled || draining) return;
    scheduled = true;
    scheduleMicrotask(() => {
      scheduled = false;
      drain();
    });
  }

  function enqueue(slot) {
    if (slot.dead) return;
    slot.dirty = true;
    dirty.add(slot);
    kick();
  }

  function drain() {
    if (draining) return;
    draining = true;
    try {
      while (dirty.size > 0) {
        const batch = Array.from(dirty);
        dirty.clear();
        batch.sort((a, b) => a.depth - b.depth);
        for (const slot of batch) {
          if (slot.dead || !slot.dirty) continue;
          slot.dirty = false;
          slot.render();
        }
      }
    } finally {
      draining = false;
    }
    const pending = waiters;
    waiters = [];
    for (const resolve of pending) resolve();
  }

  function flush() {
    return new Promise((resolve) => {
      waiters.push(resolve);
      kick();
    });
  }

  function remove(slot) {
    dirty.delete(slot);
  }

  return { enqueue, flush, drain, remove };
}

// ---------------------------------------------------------------------------
// Entry model.
//
// A child list is an ordered array of entries attached to its DOM element
// (entry.kids for an element entry). Entries are:
//   { kind:'el',    vnode, node, kids }  plain Superfine element vnode
//   { kind:'text',  vnode, node }        text vnode
//   { kind:'cmp',   slot }               component descriptor -> instance
//
// A component slot renders exactly one element root, kept in slot.rootEntry.
// The DOM node a cmp entry contributes to its parent list is always
// slot.rootEntry.node, so a root tag change is followed transparently.
// ---------------------------------------------------------------------------

function entryNode(entry) {
  return entry.kind === 'cmp' ? entry.slot.rootEntry.node : entry.node;
}

function entryToken(entry) {
  if (entry.kind === 'cmp') {
    return 'c|' + typeToken(entry.slot.Type) + '|' + entry.slot.key;
  }
  if (entry.kind === 'el' && entry.vnode.key !== undefined && entry.vnode.key !== null) {
    return 'e|' + String(entry.vnode.key);
  }
  return null;
}

function specToken(spec) {
  if (spec.kind === 'cmp') {
    return 'c|' + typeToken(spec.desc.Type) + '|' + spec.desc.key;
  }
  if (spec.kind === 'el' && spec.vnode.key !== undefined && spec.vnode.key !== null) {
    return 'e|' + String(spec.vnode.key);
  }
  return null;
}

// Flatten h() children and turn primitives into text specs. Arrays are the
// normal children container from h(); nested arrays are tolerated.
function toSpecs(children) {
  const specs = [];
  const walk = (list) => {
    for (const child of list) {
      if (Array.isArray(child)) {
        walk(child);
      } else if (child === null || child === undefined || child === true || child === false) {
        continue;
      } else if (isComponentDescriptor(child)) {
        specs.push({ kind: 'cmp', desc: child });
      } else if (typeof child === 'string' || typeof child === 'number') {
        specs.push({ kind: 'text', vnode: text(String(child)) });
      } else if (child.type === TEXT_NODE) {
        // A Superfine text() vnode carries the literal string in `tag`.
        specs.push({ kind: 'text', vnode: child });
      } else {
        specs.push({ kind: 'el', vnode: child });
      }
    }
  };
  walk(Array.isArray(children) ? children : [children]);
  return specs;
}

// Create a plain element shell (tag + props + listeners) through Superfine's
// patch chain. An anchored detached container gives patch a real parent for
// the tag-mismatch replacement path; the returned node is the committed root.
function createShellNode(vnode) {
  const shell = h(vnode.tag, vnode.props, []);
  const box = document.createElement('div');
  const anchor = document.createElement('div');
  box.appendChild(anchor);
  const node = patch(anchor, shell);
  box.remove();
  return node;
}

// Patch tag/props/listeners of an existing element without touching its
// reconciled children (children are owned by the entry ListState below).
function patchShellProps(node, vnode) {
  patch(node, h(vnode.tag, vnode.props, []));
}

function reconcileText(entry, vnode) {
  if (!entry.node) {
    entry.node = document.createTextNode(vnode.tag);
  }
  patch(entry.node, vnode);
  entry.vnode = vnode;
}

function reconcileElement(entry, vnode, runtime, ownerSlot) {
  const previousTag = entry.vnode ? entry.vnode.tag : null;
  entry.vnode = vnode;
  if (!entry.node) {
    entry.node = createShellNode(vnode);
    entry.kids = reconcileList(entry.node, [], toSpecs(vnode.children), runtime, ownerSlot);
    return;
  }
  if (previousTag === vnode.tag) {
    patchShellProps(entry.node, vnode);
    entry.kids = reconcileList(entry.node, entry.kids || [], toSpecs(vnode.children), runtime, ownerSlot);
    return;
  }
  // Root (or any plain position) changed tag: build the new shell, move the
  // reconciled child entries into it (preserving component slots/state), then
  // swap it into the old node's position and drop the old element. Doing the
  // swap here keeps a component's own invalidate correct even when no
  // ancestor list reconciliation runs afterwards.
  const newNode = createShellNode(vnode);
  const oldNode = entry.node;
  entry.kids = reconcileList(newNode, entry.kids || [], toSpecs(vnode.children), runtime, ownerSlot);
  if (oldNode.parentNode) oldNode.parentNode.insertBefore(newNode, oldNode);
  oldNode.remove();
  entry.node = newNode;
}

function releaseEntry(entry) {
  if (entry.kind === 'cmp') {
    entry.slot.unmount();
  } else if (entry.kind === 'el') {
    if (entry.kids) {
      for (const child of entry.kids) releaseEntry(child);
    }
    if (entry.node) entry.node.remove();
  } else if (entry.node) {
    entry.node.remove();
  }
}

// Order the committed entry nodes exactly as `out` using reverse insertBefore
// so forward moves/reorders never disturb the placements already made.
function commitOrder(parent, out) {
  for (let i = out.length - 1; i >= 0; i--) {
    const node = entryNode(out[i]);
    const reference = i + 1 < out.length ? entryNode(out[i + 1]) : null;
    if (node.parentNode !== parent || node.nextSibling !== reference) {
      parent.insertBefore(node, reference);
    }
  }
}

// Reconcile one child list against `parent` DOM element. `oldItems` is the
// previous ListState entries; returns the new ordered Entry array.
function reconcileList(parent, oldItems, specs, runtime, ownerSlot) {
  const oldByToken = new Map();
  for (const entry of oldItems) {
    const token = entryToken(entry);
    if (token !== null) oldByToken.set(token, entry);
  }

  // Pair new specs with old entries. Keyed entries match by token (component
  // tokens include Type identity + key); keyless entries pair positionally
  // with same-kind keyless old entries.
  const pairs = specs.map((spec) => ({ spec, old: null }));
  const matched = new Set();

  for (const pair of pairs) {
    const token = specToken(pair.spec);
    if (token === null) continue;
    const old = oldByToken.get(token);
    if (old && !matched.has(old) && entryKind(old) === pair.spec.kind) {
      pair.old = old;
      matched.add(old);
    }
  }

  const oldKeyless = oldItems.filter((entry) => entryToken(entry) === null && !matched.has(entry));
  let keylessIndex = 0;
  for (const pair of pairs) {
    if (specToken(pair.spec) !== null) continue;
    while (keylessIndex < oldKeyless.length) {
      const candidate = oldKeyless[keylessIndex++];
      if (entryKind(candidate) === pair.spec.kind && !matched.has(candidate)) {
        pair.old = candidate;
        matched.add(candidate);
        break;
      }
    }
  }

  const out = [];
  for (const pair of pairs) {
    const { spec, old } = pair;
    if (spec.kind === 'cmp') {
      if (old && old.kind === 'cmp') {
        old.slot.receive(spec.desc);
        out.push(old);
      } else {
        const slot = new Slot(runtime, spec.desc, ownerSlot);
        slot.mountInitial();
        out.push({ kind: 'cmp', slot });
      }
    } else if (spec.kind === 'el') {
      const entry = old && old.kind === 'el' ? old : { kind: 'el' };
      reconcileElement(entry, spec.vnode, runtime, ownerSlot);
      out.push(entry);
    } else {
      const entry = old && old.kind === 'text' ? old : { kind: 'text' };
      reconcileText(entry, spec.vnode);
      out.push(entry);
    }
  }

  for (const entry of oldItems) {
    if (!matched.has(entry)) releaseEntry(entry);
  }

  commitOrder(parent, out);
  return out;
}

function entryKind(entry) {
  return entry.kind;
}

// ---------------------------------------------------------------------------
// Slot: one live instance of a component Type at one list position.
// Type(ctx) runs exactly once; its return value is the render function that
// receives the latest props on every refresh.
// ---------------------------------------------------------------------------

class Slot {
  constructor(runtime, descriptor, parentSlot) {
    this.runtime = runtime;
    this.parent = parentSlot || null;
    this.depth = parentSlot ? parentSlot.depth + 1 : 0;
    this.Type = descriptor.Type;
    this.key = descriptor.key;
    this.descriptor = descriptor;
    this.props = descriptor.props;
    this.dead = false;
    this.dirty = false;
    this.rootEntry = null;
    this.disposers = [];

    const ctx = {
      invalidate: () => this.runtime.scheduler.enqueue(this),
      onDispose: (fn) => {
        if (typeof fn === 'function') this.disposers.push(fn);
      },
    };
    this.ctx = ctx;
    this.renderFn = this.Type(ctx);
    if (typeof this.renderFn !== 'function') {
      throw new Error('component Type must return a render function');
    }
  }

  mountInitial() {
    this.render();
  }

  // Driven by an ancestor reconciliation with a new descriptor for the same
  // Type+key position: adopt latest props and refresh immediately so the
  // instance does not render again from a stale queue entry.
  receive(descriptor) {
    if (this.dead) return;
    this.descriptor = descriptor;
    this.props = descriptor.props;
    this.render();
  }

  render() {
    this.dirty = false;
    this.runtime.scheduler.remove(this);
    const vnode = this.renderFn(this.props);
    if (!vnode || isComponentDescriptor(vnode) || typeof vnode.tag === 'undefined') {
      throw new Error('component render must return a single element root');
    }
    if (this.rootEntry === null) {
      this.rootEntry = { kind: 'el' };
      reconcileElement(this.rootEntry, vnode, this.runtime, this);
    } else {
      reconcileElement(this.rootEntry, vnode, this.runtime, this);
    }
  }

  unmount() {
    if (this.dead) return;
    this.dead = true;
    this.dirty = false;
    this.runtime.scheduler.remove(this);
    if (this.rootEntry) releaseEntry(this.rootEntry);
    for (const dispose of this.disposers) dispose();
    this.disposers.length = 0;
    this.rootEntry = null;
  }
}

// ---------------------------------------------------------------------------
// Public mount() handle.
// ---------------------------------------------------------------------------

export function mount(host, descriptor) {
  if (!host || typeof host.appendChild !== 'function') {
    throw new Error('mount: host must be a DOM element');
  }
  if (!isComponentDescriptor(descriptor)) {
    throw new Error('mount: descriptor must be created by component()');
  }

  const scheduler = createScheduler();
  const runtime = { scheduler, host };
  let rootSlot = new Slot(runtime, descriptor, null);
  runtime.rootSlot = rootSlot;
  rootSlot.mountInitial();
  host.appendChild(rootSlot.rootEntry.node);

  return {
    update(nextDescriptor) {
      if (!isComponentDescriptor(nextDescriptor)) {
        throw new Error('update: descriptor must be created by component()');
      }
      if (!rootSlot.dead && nextDescriptor.Type === rootSlot.Type) {
        rootSlot.descriptor = nextDescriptor;
        rootSlot.props = nextDescriptor.props;
        scheduler.enqueue(rootSlot);
      } else {
        // Root identity changed (different Type): tear the old root down and
        // mount the new descriptor as a fresh instance.
        if (!rootSlot.dead) rootSlot.unmount();
        rootSlot = new Slot(runtime, nextDescriptor, null);
        runtime.rootSlot = rootSlot;
        rootSlot.mountInitial();
        host.appendChild(rootSlot.rootEntry.node);
      }
    },
    flush() {
      return scheduler.flush();
    },
    unmount() {
      if (!rootSlot.dead) rootSlot.unmount();
    },
  };
}
