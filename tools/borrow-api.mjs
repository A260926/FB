// borrow-api.mjs — Parson API semantics for the borrow checker.
//
// This module knows only the ownership/identity rules of the modeled Parson
// calls: which call creates a fresh identity, which call returns an existing
// child alias, which mutation releases a subtree, and the documented failure
// cases (inserting an already-attached value, removing a missing member /
// out-of-range index, ...). It mutates the abstract heap owned by the flow
// state and reports misuse through that state; it never reads Clang nodes
// itself beyond the small literal helpers in borrow-ast.mjs.
//
// Identity model (see parson.c):
//   * every json_value_init_* / json_value_deep_copy result is a fresh Value
//     identity;
//   * json_value_get_object/array and json_*_get_wrapping_value return a
//     handle view of the SAME identity (Object/Array handles are paired with
//     their wrapping Value);
//   * a container node owns an ordered object member map or array item list
//     of child identities; a child's `parent` points at its immediate
//     container's Value identity;
//   * replacement/removal/clear/free release the removed subtree; array
//     removal shifts the remaining identities (they stay alive); object slot
//     compaction moves pointers without invalidating other members;
//   * insertion of a value whose `parent` is already set fails and changes
//     neither side; removing a missing key or an out-of-range index is a
//     no-op failure.

import { literalNonNegativeInt, literalString } from './borrow-ast.mjs';

export const INIT_RE = /^json_value_init_(object|array|number|string|string_with_len|boolean|null)$/;

// Pure read-only accessors covered by the "number / type / string / count
// reads" part of the modeling contract. They only dereference tracked
// handles; their scalar/string results never alias a container identity.
export const READ_NAMES = new Set([
  'json_value_get_number',
  'json_value_get_type',
  'json_value_get_string',
  'json_value_get_string_len',
  'json_value_get_boolean',
  'json_object_get_number',
  'json_object_get_string',
  'json_object_get_string_len',
  'json_object_get_boolean',
  'json_object_get_count',
  'json_array_get_number',
  'json_array_get_string',
  'json_array_get_string_len',
  'json_array_get_boolean',
  'json_array_get_count',
  // Short forms declared in parson.h.
  'json_number',
  'json_type',
  'json_string',
  'json_string_len',
  'json_boolean',
]);

export const MODEL_NAMES = new Set([
  'json_value_get_object',
  'json_value_get_array',
  'json_object_get_wrapping_value',
  'json_array_get_wrapping_value',
  'json_object_set_value',
  'json_object_get_value',
  'json_object_remove',
  'json_object_clear',
  'json_array_append_value',
  'json_array_get_value',
  'json_array_replace_value',
  'json_array_remove',
  'json_array_clear',
  'json_value_deep_copy',
  'json_value_free',
  ...READ_NAMES,
]);

export function isModeledName(name) {
  return !!name && (MODEL_NAMES.has(name) || INIT_RE.test(name));
}

function tempRef(id, pos, handle = 'value') {
  return { id, handle, origin: pos, kind: 'temp' };
}

function nullRef(pos) {
  return { id: null, handle: null, origin: pos, kind: 'null' };
}

function requireKey(state, call, index) {
  const lit = literalString(call.argNodes[index]);
  if (!lit) {
    state.unsupported('object member name is not a string literal', state.posOf(call.argNodes[index]));
  }
  return lit.value;
}

function requireIndex(state, call, index) {
  const lit = literalNonNegativeInt(call.argNodes[index]);
  if (!lit) {
    state.unsupported('array index is not a non-negative integer literal', state.posOf(call.argNodes[index]));
  }
  return lit.value;
}

// Deep-copy an identity subtree into a fresh set of identities.
function cloneSubtree(state, srcId) {
  const heap = state.heap;
  const src = heap.nodes.get(srcId);
  const copy = state.createNode({ jtype: src?.jtype ?? 'unknown', pos: state.lastCopyPos ?? state.callPos, external: false });
  if (src?.jtype === 'object') {
    for (const [key, childId] of src.members) {
      const childCopy = cloneSubtree(state, childId);
      copy.members.set(key, childCopy.id);
      childCopy.parent = copy.id;
    }
  } else if (src?.jtype === 'array') {
    for (const childId of src.items) {
      const childCopy = cloneSubtree(state, childId);
      copy.items.push(childCopy.id);
      childCopy.parent = copy.id;
    }
  }
  return copy;
}

function handleInit(state, call) {
  const m = INIT_RE.exec(call.name);
  const variant = m[1];
  const jtype = variant === 'object' ? 'object'
    : variant === 'array' ? 'array'
      : variant === 'number' ? 'number'
        : variant === 'boolean' ? 'boolean'
          : variant === 'null' ? 'null'
            : 'string';
  const node = state.createNode({ jtype, pos: call.pos });
  return tempRef(node.id, call.pos, 'value');
}

function handleValueView(state, call, handle) {
  const ref = call.argRefs[0];
  if (!ref || ref.id == null) return nullRef(call.pos);
  state.requireAlive(ref, call.pos);
  return tempRef(ref.id, call.pos, handle);
}

function handleWrapping(state, call) {
  const ref = call.argRefs[0];
  if (!ref || ref.id == null) return nullRef(call.pos);
  state.requireAlive(ref, call.pos);
  // The Object/Array handle and its wrapping Value share one identity.
  return tempRef(ref.id, call.pos, 'value');
}

function handleObjectGet(state, call) {
  const objRef = call.argRefs[0];
  if (!objRef || objRef.id == null) return nullRef(call.pos);
  const obj = state.requireAlive(objRef, call.pos);
  if (!obj) return nullRef(call.pos);
  const key = requireKey(state, call, 1);
  const childId = obj.members.get(key);
  if (childId == null) return nullRef(call.pos);
  return tempRef(childId, call.pos, 'value');
}

function handleObjectSet(state, call) {
  const objRef = call.argRefs[0];
  const valRef = call.argRefs[2];
  if (!objRef || objRef.id == null || !valRef || valRef.id == null) return nullRef(call.pos);
  const obj = state.requireAlive(objRef, call.pos);
  if (!obj) return nullRef(call.pos);
  const key = requireKey(state, call, 1);
  const val = state.heap.nodes.get(valRef.id);
  // parson.c rejects the insertion whenever the value already has a parent;
  // the old member (if any) is then NOT freed and both sides stay unchanged.
  if (val && val.parent != null) return nullRef(call.pos);
  const oldId = obj.members.get(key);
  if (oldId != null) state.killSubtree(oldId, call.pos);
  obj.members.set(key, valRef.id);
  if (val) val.parent = obj.id;
  return nullRef(call.pos);
}

function handleObjectRemove(state, call) {
  const objRef = call.argRefs[0];
  if (!objRef || objRef.id == null) return nullRef(call.pos);
  const obj = state.requireAlive(objRef, call.pos);
  if (!obj) return nullRef(call.pos);
  const key = requireKey(state, call, 1);
  const oldId = obj.members.get(key);
  if (oldId == null) return nullRef(call.pos); // missing member: no state change
  state.killSubtree(oldId, call.pos);
  obj.members.delete(key);
  return nullRef(call.pos);
}

function handleObjectClear(state, call) {
  const objRef = call.argRefs[0];
  if (!objRef || objRef.id == null) return nullRef(call.pos);
  const obj = state.requireAlive(objRef, call.pos);
  if (!obj) return nullRef(call.pos);
  for (const childId of [...obj.members.values()]) state.killSubtree(childId, call.pos);
  obj.members.clear();
  return nullRef(call.pos);
}

function handleArrayAppend(state, call) {
  const arrRef = call.argRefs[0];
  const valRef = call.argRefs[1];
  if (!arrRef || arrRef.id == null || !valRef || valRef.id == null) return nullRef(call.pos);
  const arr = state.requireAlive(arrRef, call.pos);
  if (!arr) return nullRef(call.pos);
  const val = state.heap.nodes.get(valRef.id);
  if (val && val.parent != null) return nullRef(call.pos); // already attached: failure
  arr.items.push(valRef.id);
  if (val) val.parent = arr.id;
  return nullRef(call.pos);
}

function handleArrayGet(state, call) {
  const arrRef = call.argRefs[0];
  if (!arrRef || arrRef.id == null) return nullRef(call.pos);
  const arr = state.requireAlive(arrRef, call.pos);
  if (!arr) return nullRef(call.pos);
  const index = requireIndex(state, call, 1);
  if (index >= arr.items.length) return nullRef(call.pos); // out of range -> NULL
  return tempRef(arr.items[index], call.pos, 'value');
}

function handleArrayReplace(state, call) {
  const arrRef = call.argRefs[0];
  const valRef = call.argRefs[2];
  if (!arrRef || arrRef.id == null || !valRef || valRef.id == null) return nullRef(call.pos);
  const arr = state.requireAlive(arrRef, call.pos);
  if (!arr) return nullRef(call.pos);
  const index = requireIndex(state, call, 1);
  const val = state.heap.nodes.get(valRef.id);
  // The API checks the attached flag (and the index) before touching slots.
  if (val && val.parent != null) return nullRef(call.pos);
  if (index >= arr.items.length) return nullRef(call.pos);
  const oldId = arr.items[index];
  state.killSubtree(oldId, call.pos);
  arr.items[index] = valRef.id;
  if (val) val.parent = arr.id;
  return nullRef(call.pos);
}

function handleArrayRemove(state, call) {
  const arrRef = call.argRefs[0];
  if (!arrRef || arrRef.id == null) return nullRef(call.pos);
  const arr = state.requireAlive(arrRef, call.pos);
  if (!arr) return nullRef(call.pos);
  const index = requireIndex(state, call, 1);
  if (index >= arr.items.length) return nullRef(call.pos); // out of range: no-op
  const removedId = arr.items[index];
  state.killSubtree(removedId, call.pos); // frees only the removed node's subtree
  arr.items.splice(index, 1);             // later identities shift, stay alive
  return nullRef(call.pos);
}

function handleArrayClear(state, call) {
  const arrRef = call.argRefs[0];
  if (!arrRef || arrRef.id == null) return nullRef(call.pos);
  const arr = state.requireAlive(arrRef, call.pos);
  if (!arr) return nullRef(call.pos);
  for (const childId of arr.items) state.killSubtree(childId, call.pos);
  arr.items = [];
  return nullRef(call.pos);
}

function handleDeepCopy(state, call) {
  const srcRef = call.argRefs[0];
  if (!srcRef || srcRef.id == null) return nullRef(call.pos);
  const src = state.requireAlive(srcRef, call.pos);
  if (!src) return nullRef(call.pos);
  const copy = cloneSubtree(state, src.id);
  copy.parent = null; // the returned root is unattached
  return tempRef(copy.id, call.pos, 'value');
}

function handleFree(state, call) {
  const ref = call.argRefs[0];
  if (!ref || ref.id == null) return nullRef(call.pos); // json_value_free(NULL) is safe
  const node = state.heap.nodes.get(ref.id);
  if (node && !node.alive) {
    state.reportUaf(ref, call.pos);
    return nullRef(call.pos);
  }
  // Freeing a value that still has a parent in the modeled ownership graph is
  // the attached-free misuse; this call is also the invalidation site.
  if (node && node.parent != null) state.reportAttachedFree(ref, call.pos);
  state.killSubtree(ref.id, call.pos);
  return nullRef(call.pos);
}

function handleRead(state, call) {
  // Every read takes at least one JSON handle/value as its first argument.
  const ref = call.argRefs[0];
  if (ref && ref.id != null) state.requireAlive(ref, call.pos);
  return { id: null, handle: null, origin: call.pos, kind: 'scalar' };
}

// Apply one modeled call. Returns the abstract Ref of the call result.
export function dispatchModeledCall(state, call) {
  const name = call.name;
  if (INIT_RE.test(name)) return handleInit(state, call);
  switch (name) {
    case 'json_value_get_object': return handleValueView(state, call, 'object');
    case 'json_value_get_array': return handleValueView(state, call, 'array');
    case 'json_object_get_wrapping_value': return handleWrapping(state, call);
    case 'json_array_get_wrapping_value': return handleWrapping(state, call);
    case 'json_object_get_value': return handleObjectGet(state, call);
    case 'json_object_set_value': return handleObjectSet(state, call);
    case 'json_object_remove': return handleObjectRemove(state, call);
    case 'json_object_clear': return handleObjectClear(state, call);
    case 'json_array_append_value': return handleArrayAppend(state, call);
    case 'json_array_get_value': return handleArrayGet(state, call);
    case 'json_array_replace_value': return handleArrayReplace(state, call);
    case 'json_array_remove': return handleArrayRemove(state, call);
    case 'json_array_clear': return handleArrayClear(state, call);
    case 'json_value_deep_copy': return handleDeepCopy(state, call);
    case 'json_value_free': return handleFree(state, call);
    default:
      if (READ_NAMES.has(name)) return handleRead(state, call);
      state.unsupported(`unmodeled Parson call '${name}'`, call.pos);
      return nullRef(call.pos);
  }
}
