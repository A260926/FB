// borrow-ast.mjs — Clang JSON AST reading for the Parson borrow checker.
//
// Responsibility: invoke the system Clang to dump a JSON AST, parse it, walk
// nodes, and extract physical (input-file) source positions plus small literal
// helpers. This module contains no borrow/ownership reasoning.

import { spawnSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { dirname, resolve, basename } from 'node:path';
import { fileURLToPath } from 'node:url';

export const REPO_ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');

export const JSON_TYPE_RE = /(?:^|[^A-Za-z0-9_])(JSON_Value|JSON_Object|JSON_Array)(?:[^A-Za-z0-9_]|$)/;

// Thrown when the input uses a construct the checker cannot model. The CLI
// turns this into exit code 2 with the reported locations and reasons.
export class BorrowFatal extends Error {
  constructor(kind, findings) {
    super(kind === 'compile-error' ? 'compilation failed' : 'unsupported input');
    this.name = 'BorrowFatal';
    this.kind = kind; // 'unsupported' | 'compile-error'
    this.findings = findings; // [{function?, reason, line, column, detail?}]
  }
}

// Run `clang -Xclang -ast-dump=json` on the given translation unit.
// The repository root (which contains parson.h) and the input file's own
// directory are added to the quote/include search path.
export function runClangAst(inputPath, options = {}) {
  const abs = resolve(inputPath);
  const clang = options.clang || process.env.BORROW_CLANG || 'clang';
  const args = [
    '-std=c11',
    '-I', REPO_ROOT,
    '-I', dirname(abs),
    '-Xclang',
    '-ast-dump=json',
    '-fsyntax-only',
    abs,
  ];
  const r = spawnSync(clang, args, {
    encoding: 'utf8',
    maxBuffer: 128 * 1024 * 1024,
    timeout: 120000,
  });
  return { clang, args, abs, status: r.status, stdout: r.stdout ?? '', stderr: r.stderr ?? '', error: r.error ?? null };
}

export function parseAstJson(stdout) {
  try {
    return JSON.parse(stdout);
  } catch (e) {
    // Clang occasionally prepends diagnostics to stdout in exotic setups;
    // recover the outermost JSON object if possible.
    const start = stdout.indexOf('{');
    const end = stdout.lastIndexOf('}');
    if (start >= 0 && end > start) {
      return JSON.parse(stdout.slice(start, end + 1));
    }
    throw new BorrowFatal('compile-error', [{ reason: 'clang produced unparseable AST JSON', detail: String(e.message) }]);
  }
}

// Parse `clang` stderr into location-bearing error findings.
export function parseClangErrors(stderr) {
  const findings = [];
  const re = /^([^:\n]+):(\d+):(\d+):\s*(?:fatal\s+)?error:\s*(.*)$/gm;
  let m;
  while ((m = re.exec(stderr)) !== null) {
    findings.push({ file: m[1], line: Number(m[2]), column: Number(m[3]), reason: m[4].trim() });
  }
  const re2 = /^([^:\n]+):(\d+):\s*(?:fatal\s+)?error:\s*(.*)$/gm;
  while ((m = re2.exec(stderr)) !== null) {
    if (!findings.some((f) => f.file === m[1] && f.line === Number(m[2]))) {
      findings.push({ file: m[1], line: Number(m[2]), column: 1, reason: m[3].trim() });
    }
  }
  if (findings.length === 0) {
    const lines = stderr.split('\n').map((l) => l.trim()).filter(Boolean);
    findings.push({ reason: 'clang failed', detail: lines.slice(-4).join(' | ') });
  }
  return findings;
}

// Build an offset -> 1-based {line, column} mapper for the input source.
// Clang JSON location offsets are byte/character offsets into the main file
// buffer for tokens spelled in the input file.
export function makePositionMapper(source) {
  // Clang JSON offsets are byte offsets into the main file buffer and Clang
  // columns are byte columns; scan UTF-8 bytes so non-ASCII comments/strings
  // cannot shift positions.
  const bytes = Buffer.from(source, 'utf8');
  const lineStarts = [0];
  for (let i = 0; i < bytes.length; i++) {
    if (bytes[i] === 0x0a) lineStarts.push(i + 1);
  }
  return function offsetPosition(offset) {
    const o = Math.max(0, Math.min(Number(offset) || 0, bytes.length));
    let lo = 0;
    let hi = lineStarts.length - 1;
    while (lo < hi) {
      const mid = (lo + hi + 1) >> 1;
      if (lineStarts[mid] <= o) lo = mid;
      else hi = mid - 1;
    }
    return { line: lo + 1, column: o - lineStarts[lo] + 1 };
  };
}

function locFile(loc) {
  if (!loc || typeof loc !== 'object') return null;
  return loc.file ? resolve(loc.file) : null;
}

// Resolve a Clang JSON location object ({offset,col,...} or a macro
// {spellingLoc, expansionLoc} wrapper) to a physical position in the input
// file. `inputAbs` identifies the main file so macro-body locations that
// point into system headers are never reported as input positions.
export function resolveLocation(mapper, loc, inputAbs = null) {
  if (!loc || typeof loc !== 'object') return null;
  if (typeof loc.offset === 'number') return mapper(loc.offset);
  // Macro expansion wrapper: prefer the spelling location when the token was
  // spelled in the input file (e.g. a Parson call written inside an assert
  // argument). Otherwise fall back to the expansion site.
  const spell = loc.spellingLoc;
  if (spell && typeof spell.offset === 'number') {
    const f = locFile(spell);
    if (!f || (inputAbs && f === inputAbs)) return mapper(spell.offset);
  }
  const exp = loc.expansionLoc;
  if (exp && typeof exp.offset === 'number') {
    const f = locFile(exp);
    if (!f || (inputAbs && f === inputAbs)) return mapper(exp.offset);
  }
  if (spell && typeof spell.line === 'number' && (!locFile(spell) || !inputAbs || locFile(spell) === inputAbs)) {
    return { line: spell.line, column: spell.col ?? 1 };
  }
  if (exp && typeof exp.line === 'number') return { line: exp.line, column: exp.col ?? 1 };
  if (typeof loc.line === 'number') return { line: loc.line, column: loc.col ?? 1 };
  if (spell && typeof spell.line === 'number') return { line: spell.line, column: spell.col ?? 1 };
  return null;
}

// Physical start position of an AST node (its name/token, not the whole
// source range).
export function nodePosition(mapper, node, inputAbs = null) {
  if (!node || typeof node !== 'object') return null;
  if (node.range && node.range.begin) {
    const p = resolveLocation(mapper, node.range.begin, inputAbs);
    if (p) return p;
  }
  if (node.loc) {
    const p = resolveLocation(mapper, node.loc, inputAbs);
    if (p) return p;
  }
  return null;
}

// True when the node's anchor token is written in the input file rather than
// inside a macro body from a header.
export function isUserWritten(node, inputAbs) {
  const b = node?.range?.begin ?? node?.loc;
  if (!b) return true;
  const check = (l) => {
    const f = locFile(l);
    return !f || !inputAbs || f === inputAbs;
  };
  if (b.file && !check(b)) return false;
  if (b.spellingLoc && b.spellingLoc.file && !check(b.spellingLoc)) return false;
  if (b.expansionLoc && b.expansionLoc.file && !check(b.expansionLoc)) return false;
  return true;
}

// Depth-first walk over Clang JSON `inner` children.
export function walkAst(node, cb) {
  if (!node || typeof node !== 'object') return;
  cb(node);
  for (const child of node.inner ?? []) walkAst(child, cb);
}

export function findAll(node, pred, out = []) {
  walkAst(node, (n) => { if (pred(n)) out.push(n); });
  return out;
}

export function findFirst(node, pred) {
  let found = null;
  walkAst(node, (n) => { if (!found && pred(n)) found = n; });
  return found;
}

// All FunctionDecl nodes that carry a body CompoundStmt: in this translation
// unit those are exactly the functions defined in the input file (parson.h
// only contains declarations).
export function inputFunctions(ast) {
  const fns = [];
  walkAst(ast, (n) => {
    if (n.kind === 'FunctionDecl' && Array.isArray(n.inner) && n.inner.some((c) => c.kind === 'CompoundStmt')) {
      fns.push(n);
    }
  });
  return fns;
}

export function functionBody(fn) {
  return fn.inner.find((c) => c.kind === 'CompoundStmt') ?? null;
}

export function functionParameters(fn) {
  return (fn.inner ?? []).filter((c) => c.kind === 'ParmVarDecl');
}

export function typeQualType(node) {
  return node?.type?.qualType ?? node?.referencedDecl?.type?.qualType ?? '';
}

export function mentionsJsonTypes(text) {
  return typeof text === 'string' && JSON_TYPE_RE.test(text);
}

export function nodeMentionsJson(node) {
  if (!node || typeof node !== 'object') return false;
  if (mentionsJsonTypes(typeQualType(node))) return true;
  let hit = false;
  walkAst(node, (n) => {
    if (hit) return;
    if (mentionsJsonTypes(typeQualType(n))) hit = true;
    if (n.kind === 'CallExpr') {
      const name = calleeName(n);
      if (name && name.startsWith('json_')) hit = true;
    }
  });
  return hit;
}

// Unwrap implicit casts / parentheses / C-style casts to the underlying
// expression.
export function unwrapExpr(node) {
  let cur = node;
  for (let i = 0; i < 8 && cur; i++) {
    if (cur.kind === 'ImplicitCastExpr' || cur.kind === 'CStyleCastExpr' || cur.kind === 'ParenExpr') {
      cur = (cur.inner ?? [])[0] ?? null;
    } else break;
  }
  return cur;
}

// Describe the callee of a CallExpr. Direct calls resolve to a
// referenced FunctionDecl; calls through a variable/pointer are indirect.
export function calleeInfo(callNode) {
  const calleeExpr = (callNode.inner ?? [])[0] ?? null;
  const ref = calleeExpr ? findFirst(calleeExpr, (n) => n.kind === 'DeclRefExpr') : null;
  const decl = ref?.referencedDecl ?? null;
  if (decl && decl.kind === 'FunctionDecl' && decl.name) {
    return { indirect: false, name: decl.name, ref, decl };
  }
  if (decl && decl.name) {
    return { indirect: true, name: decl.name, ref, decl };
  }
  return { indirect: true, name: null, ref, decl };
}

export function calleeName(callNode) {
  return calleeInfo(callNode).name;
}

export function callArgNodes(callNode) {
  return (callNode.inner ?? []).slice(1);
}

// Evaluate a non-negative integer literal argument. Returns null for anything
// else (variables, negative literals, expressions), which the checker treats
// as an unsupported input per the modeling contract.
export function literalNonNegativeInt(node) {
  const n = unwrapExpr(node);
  if (!n || n.kind !== 'IntegerLiteral') return null;
  const raw = String(n.value ?? '').trim();
  if (!/^\d+$/u.test(raw)) return null;
  const value = Number(raw);
  return Number.isSafeInteger(value) && value >= 0 ? { value, node: n } : null;
}

// Extract a C string literal's contents from Clang JSON `value` (the source
// spelling including surrounding quotes).
export function literalString(node) {
  const n = unwrapExpr(node);
  if (!n || n.kind !== 'StringLiteral') return null;
  let raw = typeof n.value === 'string' ? n.value : '';
  if (raw.length >= 2 && raw[0] === '"' && raw[raw.length - 1] === '"') {
    raw = raw.slice(1, -1);
  }
  // Minimal C escape decoding for the member names used by test inputs.
  let out = '';
  for (let i = 0; i < raw.length; i++) {
    const ch = raw[i];
    if (ch !== '\\' || i + 1 >= raw.length) { out += ch; continue; }
    const e = raw[++i];
    switch (e) {
      case 'n': out += '\n'; break;
      case 't': out += '\t'; break;
      case 'r': out += '\r'; break;
      case '0': out += '\0'; break;
      case '"': out += '"'; break;
      case '\\': out += '\\'; break;
      case "'": out += "'"; break;
      default: out += e; break;
    }
  }
  return { value: out, node: n };
}

export function isJsonPointerType(qualType) {
  return /JSON_(Value|Object|Array)\s*\*/.test(qualType ?? '') || /\*\s*const\s+JSON_/.test(qualType ?? '');
}

export function isScalarIntType(qualType) {
  return /\b(?:int|unsigned|signed|long|short|size_t|ssize_t|ptrdiff_t|char|_Bool|bool|intptr_t|uintptr_t)\b/.test(qualType ?? '')
    && !/\*/.test(qualType ?? '');
}

export function basenameOf(p) {
  return basename(p);
}
