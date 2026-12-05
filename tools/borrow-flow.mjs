// borrow-flow.mjs — path-sensitive state propagation for the borrow checker.
//
// The input language subset is a straight-line C11 fragment with local JSON
// pointer declarations/assignments/aliases, compound statements, return and
// if/else controlled by integer parameters or local scalars (with !, &&, ||,
// ==, !=). Each feasible path is kept as its own PathState carrying an
// independent copy of the ownership heap and a symbolic path condition.
// Repeated, unmodified conditions share versioned scalar atoms, so a fact
// learned in one if (e.g. "flag is true, therefore index 0 was removed") is
// correlated with every later identical condition, while contradictory
// branch combinations are pruned instead of being spliced into warnings.

import {
  makePositionMapper,
  nodePosition,
  isUserWritten,
  walkAst,
  typeQualType,
  mentionsJsonTypes,
  nodeMentionsJson,
  unwrapExpr,
  calleeInfo,
  callArgNodes,
  literalNonNegativeInt,
  literalString,
  isJsonPointerType,
  isScalarIntType,
  inputFunctions,
  functionBody,
  functionParameters,
  resolveLocation,
  BorrowFatal,
} from './borrow-ast.mjs';
import { isModeledName, dispatchModeledCall } from './borrow-api.mjs';

// ---------------------------------------------------------------------------
// Diagnostics

class DiagnosticBag {
  constructor() { this.map = new Map(); }
  add(d) {
    const key = [d.function, d.code, d.use.line, d.use.column,
      d.origin.line, d.origin.column, d.invalidate.line, d.invalidate.column].join('|');
    if (!this.map.has(key)) this.map.set(key, d);
  }
  sorted() {
    return [...this.map.values()].sort((a, b) =>
      a.use.line - b.use.line
      || a.use.column - b.use.column
      || a.code.localeCompare(b.code)
      || a.origin.line - b.origin.line
      || a.origin.column - b.origin.column
      || a.invalidate.line - b.invalidate.line
      || a.invalidate.column - b.invalidate.column);
  }
}

// ---------------------------------------------------------------------------
// Abstract ownership heap

class Heap {
  constructor() { this.nodes = new Map(); this.counter = 0; }
  createNode({ jtype, pos, external = false }) {
    const id = `${external ? 'x' : 'n'}${++this.counter}`;
    const node = {
      id, jtype, alive: true, deadPos: null, parent: null,
      members: new Map(), // object: member name -> child identity id
      items: [],          // array: ordered child identity ids
      external, createdAt: pos,
    };
    this.nodes.set(id, node);
    return node;
  }
  clone() {
    const h = new Heap();
    h.counter = this.counter;
    for (const [id, n] of this.nodes) {
      h.nodes.set(id, { ...n, members: new Map(n.members), items: [...n.items] });
    }
    return h;
  }
}

// ---------------------------------------------------------------------------
// Symbolic predicates and a tiny DNF satisfiability checker

// Predicate nodes:
//   {t:'c', v:boolean}
//   {t:'a', key:string, fact:null|{kind:'eq'|'ne', slot:string, k:number}}
//   {t:'n', x:Pred}
//   {t:'&'|'|', xs:Pred[]}

const predConst = (v) => ({ t: 'c', v });
const predAtom = (key, fact = null) => ({ t: 'a', key, fact });
const predNot = (x) => ({ t: 'n', x });
function predAnd(xs) {
  const flat = [];
  for (const x of xs) {
    if (!x) continue;
    if (x.t === 'c') { if (!x.v) return predConst(false); continue; }
    if (x.t === '&') flat.push(...x.xs); else flat.push(x);
  }
  return flat.length ? { t: '&', xs: flat } : predConst(true);
}
function predOr(xs) {
  const flat = [];
  for (const x of xs) {
    if (!x) continue;
    if (x.t === 'c') { if (x.v) return predConst(true); continue; }
    if (x.t === '|') flat.push(...x.xs); else flat.push(x);
  }
  return flat.length ? { t: '|', xs: flat } : predConst(false);
}
function negatePred(p) {
  switch (p.t) {
    case 'c': return predConst(!p.v);
    case 'a': return predNot(p);
    case 'n': return p.x;
    case '&': return predOr(p.xs.map(negatePred));
    case '|': return predAnd(p.xs.map(negatePred));
    default: return predNot(p);
  }
}

// Render an AST subtree without locations so structurally identical
// conditions at different source positions share an atom key.
function canonical(node) {
  if (!node || typeof node !== 'object') return String(node ?? '');
  let s = node.kind ?? '?';
  if (node.opcode) s += `:${node.opcode}`;
  if (node.name) s += `:${node.name}`;
  if (node.value != null && typeof node.value !== 'object') s += `:v${String(node.value)}`;
  const rd = node.referencedDecl;
  if (rd) s += `:ref${rd.kind ?? ''}:${rd.name ?? ''}`;
  const kids = (node.inner ?? []).map(canonical).join(',');
  return kids ? `${s}(${kids})` : s;
}

function classifySide(node, state) {
  const n = unwrapExpr(node);
  if (!n) return {};
  if (n.kind === 'IntegerLiteral') {
    const raw = String(n.value ?? '').trim();
    if (/^\d+$/u.test(raw)) return { c: Number(raw) };
  }
  if (n.kind === 'DeclRefExpr') {
    const name = n.referencedDecl?.name ?? n.name;
    if (name && (state.scalarVer.has(name) || isScalarIntType(typeQualType(n)))) {
      return { slot: `${name}@${state.scalarVer.get(name) ?? 0}` };
    }
  }
  return { opaque: canonical(n) };
}

function comparisonPred(bin, op, state) {
  const L = classifySide(bin.inner?.[0], state);
  const R = classifySide(bin.inner?.[1], state);
  if (L.slot && R.c != null) return scalarCmpAtom(op, L.slot, R.c);
  if (R.slot && L.c != null) return scalarCmpAtom(op, R.slot, L.c);
  if (L.slot && R.slot) return predAtom(`cmp:${op}:${L.slot}:${R.slot}`);
  return predAtom(`cmp:${op}:${canonical(bin.inner?.[0])}:${canonical(bin.inner?.[1])}`);
}

function scalarCmpAtom(op, slot, k) {
  if (op === '==') return predAtom(`eq:${slot}:${k}`, { kind: 'eq', slot, k });
  return predAtom(`ne:${slot}:${k}`, { kind: 'ne', slot, k });
}

function predicateFromExpr(node, state) {
  const n = unwrapExpr(node);
  if (!n) return predConst(true);
  if (n.kind === 'IntegerLiteral') {
    const raw = String(n.value ?? '0').trim();
    const v = /^-?\d+$/u.test(raw) ? Number(raw) : 0;
    return predConst(v !== 0);
  }
  if (n.kind === 'UnaryOperator' && n.opcode === '!') {
    return predNot(predicateFromExpr(n.inner?.[0], state));
  }
  if (n.kind === 'BinaryOperator') {
    if (n.opcode === '&&') return predAnd([predicateFromExpr(n.inner[0], state), predicateFromExpr(n.inner[1], state)]);
    if (n.opcode === '||') return predOr([predicateFromExpr(n.inner[0], state), predicateFromExpr(n.inner[1], state)]);
    if (n.opcode === '==' || n.opcode === '!=') return comparisonPred(n, n.opcode, state);
    return predAtom(`opaque:${canonical(n)}`);
  }
  if (n.kind === 'DeclRefExpr') {
    const name = n.referencedDecl?.name ?? n.name;
    const qt = typeQualType(n);
    if (name && (state.scalarVer.has(name) || isScalarIntType(qt)
      || n.referencedDecl?.kind === 'ParmVarDecl' || n.referencedDecl?.kind === 'VarDecl')) {
      const slot = `${name}@${state.scalarVer.get(name) ?? 0}`;
      return predAtom(`ne:${slot}:0`, { kind: 'ne', slot, k: 0 }); // truthiness
    }
    if (isJsonPointerType(qt)) return predAtom(`ptr:${name}`);
    return predAtom(`var:${name}:${canonical(n)}`);
  }
  return predAtom(`opaque:${canonical(n)}`);
}

// DNF as a list of conjunctions; each literal is {atom, neg}.
function toDNF(p) {
  switch (p.t) {
    case 'c': return p.v ? [[]] : [];
    case 'a': return [[{ atom: p, neg: false }]];
    case 'n': {
      const x = p.x;
      if (x.t === 'a') return [[{ atom: x, neg: true }]];
      if (x.t === 'c') return toDNF(predConst(!x.v));
      return toDNF(negatePred(x));
    }
    case '&': {
      let out = [[]];
      for (const x of p.xs) {
        const d = toDNF(x);
        const next = [];
        for (const conj of out) for (const dc of d) next.push([...conj, ...dc]);
        out = next;
      }
      return out;
    }
    case '|': return p.xs.flatMap((x) => toDNF(x));
    default: return [[]];
  }
}

function conjunctionConsistent(lits) {
  const keySign = new Map();
  const eqConst = new Map();
  const neConst = new Map();
  for (const lit of lits) {
    const a = lit.atom;
    const sign = lit.neg ? -1 : 1;
    if (keySign.has(a.key) && keySign.get(a.key) !== sign) return false;
    keySign.set(a.key, sign);
    const f = a.fact;
    if (!f) continue;
    let constraint;
    if (f.kind === 'eq') {
      constraint = sign === 1 ? { kind: 'eq', slot: f.slot, k: f.k } : { kind: 'ne', slot: f.slot, k: f.k };
    } else {
      constraint = sign === 1 ? { kind: 'ne', slot: f.slot, k: f.k } : { kind: 'eq', slot: f.slot, k: f.k };
    }
    if (constraint.kind === 'eq') {
      if (eqConst.has(constraint.slot) && eqConst.get(constraint.slot) !== constraint.k) return false;
      eqConst.set(constraint.slot, constraint.k);
      if (neConst.has(constraint.slot) && neConst.get(constraint.slot).has(constraint.k)) return false;
    } else {
      if (eqConst.has(constraint.slot) && eqConst.get(constraint.slot) === constraint.k) return false;
      if (!neConst.has(constraint.slot)) neConst.set(constraint.slot, new Set());
      neConst.get(constraint.slot).add(constraint.k);
    }
  }
  return true;
}

export function satisfiable(pc) {
  if (!pc) return true;
  return toDNF(pc).some(conjunctionConsistent);
}

// ---------------------------------------------------------------------------
// Path state

class PathState {
  constructor(fnName, posOf, bag, locPos = null) {
    this.fnName = fnName;
    this.posOf = posOf;
    this.locPos = locPos; // raw Clang location -> input position (for Decl.loc name anchors)
    this.bag = bag;
    this.heap = new Heap();
    this.vars = new Map();      // name -> Binding {id, handle, origin, kind:'var'}
    this.scalarVer = new Map(); // scalar name -> current SSA-ish version
    this.pc = null;             // symbolic path condition
  }

  clone() {
    const p = new PathState(this.fnName, this.posOf, this.bag, this.locPos);
    p.heap = this.heap.clone();
    p.vars = new Map([...this.vars].map(([k, b]) => [k, { ...b }]));
    p.scalarVer = new Map(this.scalarVer);
    p.pc = this.pc; // predicate trees are immutable
    return p;
  }

  unsupported(reason, pos) {
    throw new BorrowFatal('unsupported', [{
      function: this.fnName, reason,
      line: pos?.line ?? null, column: pos?.column ?? null,
    }]);
  }

  addDiagnostic(d) { this.bag.add(d); }

  reportUaf(ref, usePos) {
    const node = ref?.id != null ? this.heap.nodes.get(ref.id) : null;
    this.bag.add({
      function: this.fnName,
      code: 'use-after-release',
      use: { line: usePos.line, column: usePos.column },
      origin: { line: ref.origin.line, column: ref.origin.column },
      invalidate: node?.deadPos
        ? { line: node.deadPos.line, column: node.deadPos.column }
        : { line: usePos.line, column: usePos.column },
    });
  }

  reportAttachedFree(ref, usePos) {
    this.bag.add({
      function: this.fnName,
      code: 'attached-free',
      use: { line: usePos.line, column: usePos.column },
      origin: { line: ref.origin.line, column: ref.origin.column },
      invalidate: { line: usePos.line, column: usePos.column },
    });
  }

  requireAlive(ref, usePos) {
    if (!ref || ref.id == null) return null;
    const node = this.heap.nodes.get(ref.id);
    if (node && !node.alive) {
      this.reportUaf(ref, usePos);
      return null;
    }
    return node ?? null;
  }

  killSubtree(id, pos) {
    const node = this.heap.nodes.get(id);
    if (!node || !node.alive) return;
    node.alive = false;
    node.deadPos = { line: pos.line, column: pos.column };
    for (const childId of node.members.values()) this.killSubtree(childId, pos);
    for (const childId of node.items) this.killSubtree(childId, pos);
  }

  createNode(spec) { return this.heap.createNode(spec); }
}

// ---------------------------------------------------------------------------
// Unsupported-construct pre-scan (whole function, independent of paths)

const OBJECT_NAME_KEY_ARGS = new Set([
  'json_object_set_value', 'json_object_get_value', 'json_object_remove',
  'json_object_get_string', 'json_object_get_string_len',
  'json_object_get_number', 'json_object_get_boolean',
]);
const ARRAY_INDEX_ARGS = new Set([
  'json_array_get_value', 'json_array_replace_value', 'json_array_remove',
  'json_array_get_string', 'json_array_get_string_len',
  'json_array_get_number', 'json_array_get_boolean',
]);

function findingPos(posOf, node) {
  const p = posOf(node);
  return p ? { line: p.line, column: p.column } : { line: null, column: null };
}

function jsonTypeThroughCasts(node) {
  if (!node) return false;
  if (mentionsJsonTypes(typeQualType(node))) return true;
  const u = unwrapExpr(node);
  return u !== node && mentionsJsonTypes(typeQualType(u));
}

function callInvolvesJson(call) {
  if (mentionsJsonTypes(typeQualType(call))) return true;
  for (const arg of callArgNodes(call)) {
    if (mentionsJsonTypes(typeQualType(arg))) return true;
  }
  return false;
}

function scanUnsupported(fn, posOf, inputAbs) {
  const findings = [];
  const body = functionBody(fn);
  if (!body) return findings;
  walkAst(body, (n) => {
    if (n.kind === 'ForStmt' || n.kind === 'WhileStmt' || n.kind === 'DoStmt') {
      if (isUserWritten(n, inputAbs) && nodeMentionsJson(n)) {
        findings.push({ reason: 'loops involving JSON_Value/JSON_Object/JSON_Array are outside the modeled subset', ...findingPos(posOf, n) });
      }
      return;
    }
    if (n.kind === 'BinaryOperator' && (n.opcode === '+' || n.opcode === '-')) {
      const ops = n.inner ?? [];
      if (jsonTypeThroughCasts(ops[0]) || jsonTypeThroughCasts(ops[1])) {
        findings.push({ reason: `pointer arithmetic ('${n.opcode}') on a JSON_* pointer is not modeled`, ...findingPos(posOf, n) });
      }
    }
    if (n.kind === 'UnaryOperator' && (n.opcode === '++' || n.opcode === '--' || n.opcode === '*')) {
      if (jsonTypeThroughCasts(n.inner?.[0])) {
        findings.push({ reason: `pointer ${n.opcode === '*' ? 'dereference' : 'increment/decrement'} on a JSON_* pointer is not modeled`, ...findingPos(posOf, n) });
      }
    }
    if (n.kind === 'ArraySubscriptExpr' && jsonTypeThroughCasts(n.inner?.[0])) {
      findings.push({ reason: 'subscripting a JSON_* pointer is not modeled', ...findingPos(posOf, n) });
    }
    if (n.kind === 'CallExpr') {
      const info = calleeInfo(n);
      const involves = callInvolvesJson(n);
      if (info.indirect && involves) {
        findings.push({ reason: `indirect call${info.name ? ` through '${info.name}'` : ''} involving JSON_* types is not modeled`, ...findingPos(posOf, n) });
        return;
      }
      if (!info.indirect && info.name && !isModeledName(info.name) && involves) {
        findings.push({ reason: `unmodeled external function '${info.name}' involving JSON_* types`, ...findingPos(posOf, n) });
        return;
      }
      if (!info.indirect && info.name && isModeledName(info.name)) {
        const args = callArgNodes(n);
        if (OBJECT_NAME_KEY_ARGS.has(info.name) && args[1] && !literalString(args[1])) {
          findings.push({ reason: `${info.name}: object member name must be a string literal`, ...findingPos(posOf, args[1]) });
        }
        if (ARRAY_INDEX_ARGS.has(info.name) && args[1] && !literalNonNegativeInt(args[1])) {
          findings.push({ reason: `${info.name}: array index must be a non-negative integer literal`, ...findingPos(posOf, args[1]) });
        }
      }
    }
  });
  return findings;
}

// ---------------------------------------------------------------------------
// Expression evaluation

const STATEMENT_KINDS = new Set([
  'CompoundStmt', 'DeclStmt', 'IfStmt', 'ReturnStmt', 'ExprStmt', 'NullStmt',
  'ForStmt', 'WhileStmt', 'DoStmt', 'SwitchStmt', 'CaseStmt', 'DefaultStmt',
  'LabelStmt', 'GotoStmt', 'BreakStmt', 'ContinueStmt', 'AttributedStmt',
]);

// This Clang JSON dump does not emit ExprStmt wrappers: an expression
// statement appears as the expression node itself inside CompoundStmt.inner.
const EXPRESSION_KINDS = new Set([
  'CallExpr', 'BinaryOperator', 'UnaryOperator', 'DeclRefExpr', 'IntegerLiteral',
  'StringLiteral', 'CharacterLiteral', 'ConditionalOperator', 'ImplicitCastExpr',
  'CStyleCastExpr', 'ParenExpr', 'ArraySubscriptExpr', 'MemberExpr',
  'CompoundLiteralExpr', 'PredefinedExpr', 'OffsetOfExpr', 'UnaryExprOrTypeTraitExpr',
  'VAArgExpr', 'StmtExpr', 'LambdaExpr', 'CXXOperatorCallExpr', 'CXXMemberCallExpr',
]);

function refFromDeclRef(node, state) {
  const name = node.referencedDecl?.name ?? node.name;
  const pos = state.posOf(node);
  if (name && state.vars.has(name)) return { ...state.vars.get(name), kind: 'var' };
  return { kind: 'scalar-or-unknown', name: name ?? null, id: null, origin: pos };
}

function handleAssignment(node, state) {
  const lhs = node.inner?.[0];
  const rhs = node.inner?.[1];
  const rhsRef = rhs ? evalExpr(rhs, state) : { kind: 'unknown', id: null, origin: null };
  const lhsU = unwrapExpr(lhs);
  if (lhsU && lhsU.kind === 'DeclRefExpr') {
    const name = lhsU.referencedDecl?.name ?? lhsU.name;
    const bindPos = state.posOf(lhsU);
    if (name && state.vars.has(name)) {
      const old = state.vars.get(name);
      state.vars.set(name, {
        id: rhsRef?.id ?? null,
        handle: rhsRef?.handle ?? old.handle ?? 'value',
        origin: bindPos,
        kind: 'var',
      });
    } else if (name && (state.scalarVer.has(name) || isScalarIntType(typeQualType(lhsU)))) {
      state.scalarVer.set(name, (state.scalarVer.get(name) ?? 0) + 1);
    }
  }
  return rhsRef;
}

function evalExpr(node, state) {
  if (!node || typeof node !== 'object') return { kind: 'unknown', id: null, origin: null };
  switch (node.kind) {
    case 'CallExpr': return processCall(node, state);
    case 'DeclRefExpr': return refFromDeclRef(node, state);
    case 'IntegerLiteral':
      return { kind: 'const', value: Number(String(node.value ?? '0')), id: null, origin: state.posOf(node) };
    case 'StringLiteral':
      return { kind: 'string', value: node.value, id: null, origin: state.posOf(node) };
    case 'ImplicitCastExpr':
    case 'CStyleCastExpr':
    case 'ParenExpr':
      return node.inner?.[0] ? evalExpr(node.inner[0], state) : { kind: 'unknown', id: null, origin: null };
    case 'UnaryOperator':
      for (const c of node.inner ?? []) evalExpr(c, state);
      return { kind: 'scalar', id: null, origin: state.posOf(node) };
    case 'BinaryOperator':
      if (node.opcode === '=') return handleAssignment(node, state);
      for (const c of node.inner ?? []) evalExpr(c, state);
      return { kind: 'scalar', id: null, origin: state.posOf(node) };
    default: {
      // ConditionalOperator (assert expansion), ExprWithCleanups, casts not
      // listed above, sizeof, ...: evaluate every child so Parson calls inside
      // are still analyzed.
      for (const c of node.inner ?? []) {
        if (STATEMENT_KINDS.has(c.kind)) propagateStmt(c, state);
        else evalExpr(c, state);
      }
      return { kind: 'unknown', id: null, origin: state.posOf(node) };
    }
  }
}

function processCall(callNode, state) {
  const info = calleeInfo(callNode);
  const pos = state.posOf(callNode) ?? { line: 0, column: 0 };
  const argNodes = callArgNodes(callNode);
  const argRefs = argNodes.map((a) => evalExpr(a, state));

  if (info.indirect) {
    if (callInvolvesJson(callNode)) {
      state.unsupported(`indirect call${info.name ? ` through '${info.name}'` : ''} involving JSON_* types is not modeled`, pos);
    }
    return { kind: 'scalar', id: null, origin: pos };
  }

  const name = info.name;
  if (!isModeledName(name)) {
    if (callInvolvesJson(callNode)) {
      state.unsupported(`unmodeled external function '${name}' involving JSON_* types`, pos);
    }
    // Ordinary assert runtime / builtins / scalar library calls: ignored.
    return { kind: 'scalar', id: null, origin: pos };
  }

  return dispatchModeledCall(state, { name, node: callNode, pos, argNodes, argRefs });
}

// ---------------------------------------------------------------------------
// Statement propagation

function registerParameters(state, fn) {
  for (const p of functionParameters(fn)) {
    const name = p.name;
    if (!name) continue;
    const qt = typeQualType(p);
    const pos = (state.locPos?.(p.loc) ?? state.posOf(p));
    if (isJsonPointerType(qt)) {
      const jtype = /JSON_Object/.test(qt) ? 'object' : /JSON_Array/.test(qt) ? 'array' : 'unknown';
      const node = state.createNode({ jtype, pos, external: true });
      const handle = jtype === 'object' ? 'object' : jtype === 'array' ? 'array' : 'value';
      state.vars.set(name, { id: node.id, handle, origin: pos, kind: 'var' });
    } else if (isScalarIntType(qt) || !/\*/.test(qt)) {
      state.scalarVer.set(name, 0);
    }
  }
}

function bindVarDecl(state, vd) {
  const name = vd.name;
  if (!name) return;
  const qt = typeQualType(vd);
  // VarDecl.loc anchors the declared identifier; range.begin is the type start.
  const origin = state.locPos?.(vd.loc) ?? state.posOf(vd);
  const initNode = (vd.inner ?? []).find((c) => c.kind !== 'ParmVarDecl') ?? (vd.inner ?? [])[0] ?? null;

  if (isJsonPointerType(qt)) {
    const declaredHandle = /JSON_Object\s*\*/.test(qt) ? 'object'
      : /JSON_Array\s*\*/.test(qt) ? 'array' : 'value';
    let ref = null;
    if (initNode) ref = evalExpr(initNode, state);
    if (ref && ref.id != null) {
      state.vars.set(name, { id: ref.id, handle: declaredHandle === 'value' ? (ref.handle ?? 'value') : declaredHandle, origin, kind: 'var' });
    } else if (ref && ref.kind === 'null') {
      state.vars.set(name, { id: null, handle: declaredHandle, origin, kind: 'var' });
    } else {
      // Uninitialized / non-tracked initializer: a fresh external identity so
      // later operations stay defined; its ownership is unknown.
      const jtype = declaredHandle === 'object' ? 'object' : declaredHandle === 'array' ? 'array' : 'unknown';
      const node = state.createNode({ jtype, pos: origin, external: true });
      state.vars.set(name, { id: node.id, handle: declaredHandle, origin, kind: 'var' });
    }
    return;
  }

  // Scalar / other local: evaluate the initializer for any Parson calls it
  // contains (e.g. JSON_Status status = json_array_append_value(...)).
  if (initNode) evalExpr(initNode, state);
  if (isScalarIntType(qt) || !/\*/.test(qt)) {
    state.scalarVer.set(name, 0);
  }
}

function propagateIf(state, ifNode) {
  const kids = ifNode.inner ?? [];
  const condNode = kids[0] ?? null;
  if (condNode) evalExpr(condNode, state);
  const pred = predicateFromExpr(condNode, state);

  const out = [];
  const thenPC = predAnd([state.pc, pred]);
  if (satisfiable(thenPC)) {
    const thenState = state.clone();
    thenState.pc = thenPC;
    const thenStmt = kids[1] ?? null;
    if (thenStmt) out.push(...propagateStmt(thenState, thenStmt));
    else out.push(thenState);
  }
  const elsePC = predAnd([state.pc, predNot(pred)]);
  if (satisfiable(elsePC)) {
    const elseState = state.clone();
    elseState.pc = elsePC;
    const elseStmt = kids[2] ?? null;
    if (elseStmt) out.push(...propagateStmt(elseState, elseStmt));
    else out.push(elseState);
  }
  return out;
}

function propagateLoop(state, loopNode) {
  // User-written JSON loops are rejected by the pre-scan. Reaching here means
  // a scalar-only loop or a macro-generated wrapper (e.g. an assert do/while):
  // evaluate the loop header expressions and execute the body once.
  for (const c of loopNode.inner ?? []) {
    if (STATEMENT_KINDS.has(c.kind)) propagateStmt(c, state);
    else evalExpr(c, state);
  }
  return [state];
}

function propagateStmt(state, stmt) {
  if (!stmt || typeof stmt !== 'object') return [state];
  // Bare expression statement (no ExprStmt node in this JSON format).
  if (EXPRESSION_KINDS.has(stmt.kind)) {
    evalExpr(stmt, state);
    return [state];
  }
  switch (stmt.kind) {
    case 'CompoundStmt': {
      let configs = [state];
      for (const s of stmt.inner ?? []) {
        const next = [];
        for (const cfg of configs) next.push(...propagateStmt(cfg, s));
        configs = next;
        if (configs.length === 0) break;
      }
      return configs;
    }
    case 'DeclStmt': {
      for (const vd of stmt.inner ?? []) if (vd.kind === 'VarDecl') bindVarDecl(state, vd);
      return [state];
    }
    case 'VarDecl':
      bindVarDecl(state, stmt);
      return [state];
    case 'ExprStmt': {
      const e = (stmt.inner ?? [])[0];
      if (e) evalExpr(e, state);
      return [state];
    }
    case 'IfStmt':
      return propagateIf(state, stmt);
    case 'ReturnStmt': {
      const e = (stmt.inner ?? [])[0];
      if (e) evalExpr(e, state);
      return []; // no path continues past return
    }
    case 'NullStmt':
      return [state];
    case 'ForStmt':
    case 'WhileStmt':
    case 'DoStmt':
      return propagateLoop(state, stmt);
    default: {
      for (const c of stmt.inner ?? []) {
        if (STATEMENT_KINDS.has(c.kind)) propagateStmt(c, state);
        else evalExpr(c, state);
      }
      return [state];
    }
  }
}

function propagateList(configs, stmts) {
  let current = configs;
  for (const s of stmts) {
    const next = [];
    for (const cfg of current) next.push(...propagateStmt(cfg, s));
    current = next;
    if (current.length === 0) break;
  }
  return current;
}

// ---------------------------------------------------------------------------
// Entry point

export function analyzeAst(ast, source, inputAbs) {
  const mapper = makePositionMapper(source);
  const posOf = (node) => nodePosition(mapper, node, inputAbs);
  const posLoc = (loc) => resolveLocation(mapper, loc, inputAbs);
  const bag = new DiagnosticBag();
  const fatalFindings = [];

  for (const fn of inputFunctions(ast)) {
    const fnName = fn.name ?? '<unknown>';
    const findings = scanUnsupported(fn, posOf, inputAbs).map((f) => ({ function: fnName, ...f }));
    if (findings.length) {
      fatalFindings.push(...findings);
      continue;
    }
    const state = new PathState(fnName, posOf, bag, posLoc);
    registerParameters(state, fn);
    const body = functionBody(fn);
    try {
      propagateList([state], body?.inner ?? []);
    } catch (e) {
      if (e instanceof BorrowFatal) {
        for (const f of e.findings) fatalFindings.push({ function: fnName, ...f });
      } else {
        throw e;
      }
    }
  }

  if (fatalFindings.length) throw new BorrowFatal('unsupported', fatalFindings);
  return { diagnostics: bag.sorted() };
}
