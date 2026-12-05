// borrow-check.test.mjs — real assertions for the offline Parson borrow checker.
//
// Registered through task_support/check.mjs (caseOf/check) so that
// `node task_support/run.mjs target` executes every group and counts the
// assertions. The file can also be run directly: `node tests/borrow-check.test.mjs`.
//
// Coverage:
//   graph       — identity/ownership graph: nested descendants, array shift,
//                 failed insertion of an attached value, deep-copy independence,
//                 and a compilable/runnable normal C control linked to parson.c
//   flow        — path-sensitive condition correlation across repeated ifs,
//                 impossible-branch non-splicing, pointer alias rebinding
//   diagnostics — JSON shape/positions/sorting, CLI exit codes (0/1/2),
//                 fixed task fixtures and unsupported/compile-error inputs

import { execFileSync, spawnSync } from 'node:child_process';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, dirname, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { caseOf, check, count, cases } from '../task_support/check.mjs';
import { checkFile } from '../tools/borrow-check.mjs';

const here = dirname(fileURLToPath(import.meta.url));
const repoRoot = resolve(here, '..');
const fixtureDir = join(here, 'borrow-check', 'fixtures');
const checkerCli = join(repoRoot, 'tools', 'borrow-check.mjs');

function fixturePath(name) {
  return join(fixtureDir, name);
}

function analyze(name) {
  return checkFile(fixturePath(name));
}

function runCli(file) {
  return spawnSync(process.execPath, [checkerCli, file], { encoding: 'utf8', maxBuffer: 64 * 1024 * 1024 });
}

function expectPos(actual, line, column, label) {
  check(!!actual && actual.line === line && actual.column === column,
    `${label} expected {line:${line},column:${column}} got ${JSON.stringify(actual)}`);
}

// ---------------------------------------------------------------------------
// graph group — ownership identity tracking
// ---------------------------------------------------------------------------

caseOf('graph', 'nested descendants are invalidated while unrelated siblings survive', async () => {
  const { diagnostics } = analyze('nested.c');
  check(diagnostics.length === 1, `nested.c: expected exactly 1 diagnostic, got ${diagnostics.length}: ${JSON.stringify(diagnostics)}`);
  const d = diagnostics[0];
  check(d.function === 'nested_descendants', `function field, got ${d.function}`);
  check(d.code === 'use-after-release', `code field, got ${d.code}`);
  expectPos(d.use, 21, 5, 'use (get_number on deep alias)');
  expectPos(d.origin, 17, 17, 'origin (leaf_alias binding)');
  expectPos(d.invalidate, 20, 5, 'invalidate (json_object_remove outer)');
});

caseOf('graph', 'array removal shifts nodes without releasing them; later remove invalidates shifted alias', async () => {
  const { diagnostics } = analyze('shift.c');
  check(diagnostics.length === 1, `shift.c: expected exactly 1 diagnostic (shifted aliases stay valid), got ${JSON.stringify(diagnostics)}`);
  const d = diagnostics[0];
  check(d.code === 'use-after-release', `code, got ${d.code}`);
  check(d.function === 'array_shift', `function, got ${d.function}`);
  expectPos(d.use, 21, 5, 'use of third_alias after its new index was removed');
  expectPos(d.origin, 16, 17, 'origin (third_alias binding at index 2)');
  expectPos(d.invalidate, 20, 5, 'invalidate (json_array_remove at new index 1)');
});

caseOf('graph', 'inserting an already-attached value fails and does not reparent it', async () => {
  const { diagnostics } = analyze('attached_insert.c');
  check(diagnostics.length === 1, `attached_insert.c: expected 1 diagnostic proving group stayed under root, got ${JSON.stringify(diagnostics)}`);
  const d = diagnostics[0];
  check(d.code === 'use-after-release', `code, got ${d.code}`);
  expectPos(d.use, 22, 5, 'use leaf_alias after root free');
  expectPos(d.origin, 20, 17, 'origin (leaf_alias binding)');
  // The invalidation is the free of the REAL parent root (line 21), proving
  // the failed insertion into `other` did not move group.
  expectPos(d.invalidate, 21, 5, 'invalidate (json_value_free(root), the real owner)');
});

caseOf('graph', 'deep copy is an independent tree with its own invalidation chain', async () => {
  const { diagnostics } = analyze('deep_copy.c');
  check(diagnostics.length === 2, `deep_copy.c: expected 2 diagnostics, got ${diagnostics.length}: ${JSON.stringify(diagnostics)}`);
  const [originalUse, copyUse] = diagnostics;
  check(originalUse.code === 'use-after-release' && copyUse.code === 'use-after-release', 'both are use-after-release');
  // Sorted by use line: original leaf use (line 19) before copy alias use (line 21).
  expectPos(originalUse.use, 19, 5, 'original leaf use');
  expectPos(originalUse.origin, 12, 17, 'original leaf binding');
  expectPos(originalUse.invalidate, 17, 5, 'original subtree invalidated by object remove');
  expectPos(copyUse.use, 21, 5, 'copy alias use after copy free');
  expectPos(copyUse.origin, 16, 17, 'copy_leaf binding inside deep-copied tree');
  expectPos(copyUse.invalidate, 20, 5, 'copy tree invalidated by json_value_free(copy)');
  // The read of copy_leaf at line 18 (before freeing the copy) must not appear:
  // the diagnostic use lines are exactly 19 and 21.
  check(diagnostics.every((d) => d.use.line !== 18), 'deep-copied tree stays usable after original removal');
});

caseOf('graph', 'normal C control compiles with bundled parson.c and runs clean under the checker', async () => {
  const buildDir = mkdtempSync(join(tmpdir(), 'borrow-control-'));
  try {
    const exe = join(buildDir, 'control-normal');
    const compile = spawnSync('cc', [
      '-std=c11', '-Wall', '-Wextra', '-Werror',
      '-I', repoRoot,
      join(repoRoot, 'parson.c'),
      fixturePath('control_normal.c'),
      '-o', exe,
    ], { encoding: 'utf8' });
    check(compile.status === 0, `control C must compile with parson.c: ${compile.stderr}`);
    const run = execFileSync(exe, [], { encoding: 'utf8' });
    check(run.includes('BORROW_CONTROL_OK'), `control program must print BORROW_CONTROL_OK, got: ${run}`);

    const { diagnostics } = analyze('control_normal.c');
    check(diagnostics.length === 0, `control_normal.c must be checker-clean, got ${JSON.stringify(diagnostics)}`);

    const cli = runCli(fixturePath('control_normal.c'));
    check(cli.status === 0, `CLI on control should exit 0, stderr: ${cli.stderr}`);
    check(JSON.parse(cli.stdout).diagnostics.length === 0, 'CLI control output has empty diagnostics');
  } finally {
    rmSync(buildDir, { recursive: true, force: true });
  }
});

// ---------------------------------------------------------------------------
// flow group — path conditions and alias rebinding

caseOf('flow', 'identical unmodified conditions stay correlated across separate ifs', async () => {
  const { diagnostics } = analyze('correlate_repeat.c');
  check(diagnostics.length === 2, `correlate_repeat.c: expected 2 reachable misuses, got ${JSON.stringify(diagnostics)}`);
  const repeat = diagnostics.find((d) => d.function === 'correlated_repeat');
  const compound = diagnostics.find((d) => d.function === 'correlated_compound');
  check(!!repeat, 'correlated_repeat diagnostic present');
  check(!!compound, 'correlated_compound diagnostic present');

  expectPos(repeat.use, 22, 9, 'second if(flag) then-branch use (indented call)');
  expectPos(repeat.origin, 17, 17, 'borrow binding');
  expectPos(repeat.invalidate, 19, 9, 'removal inside first if(flag) then-branch');

  expectPos(compound.use, 42, 9, 'second if(a && b) then-branch use');
  expectPos(compound.origin, 37, 17, 'compound case borrow binding');
  expectPos(compound.invalidate, 39, 9, 'removal inside first if(a && b)');
});

caseOf('flow', 'mutually exclusive branch conditions are never spliced into a warning', async () => {
  const { diagnostics } = analyze('correlate_impossible.c');
  check(diagnostics.length === 0,
    `impossible_splice: removal under flag=true and use under !flag must be unrelated paths; got ${JSON.stringify(diagnostics)}`);
});

caseOf('flow', 'rebound variable references the new identity; older alias keeps its own origin', async () => {
  const { diagnostics } = analyze('rebind.c');
  check(diagnostics.length === 1, `rebind.c: expected only the stale alias diagnostic, got ${JSON.stringify(diagnostics)}`);
  const d = diagnostics[0];
  check(d.function === 'alias_rebind', `function, got ${d.function}`);
  check(d.code === 'use-after-release', `code, got ${d.code}`);
  expectPos(d.use, 21, 5, 'use of stale alias after rebinding `alias`');
  // The reported alias is `stale = alias` (line 15), not the rebound `alias`
  // whose most recent binding is the line-19 assignment to the fresh member.
  expectPos(d.origin, 15, 17, 'stale alias most recent binding');
  expectPos(d.invalidate, 16, 5, 'json_object_remove(obj, "old")');
});

// ---------------------------------------------------------------------------
// diagnostics group — output contract, positions, sorting, exit codes

caseOf('diagnostics', 'fixed task fixtures produce the probe-required JSON and exit codes', async () => {
  const stale = runCli(resolve(repoRoot, 'task_support', 'fixtures', 'stale.c'));
  check(stale.status === 1, `stale.c exit 1, got ${stale.status} stderr=${stale.stderr}`);
  const staleJson = JSON.parse(stale.stdout);
  check(Array.isArray(staleJson.diagnostics), 'stale stdout has diagnostics array');
  check(staleJson.diagnostics.length === 1, 'stale has exactly one diagnostic');
  const s = staleJson.diagnostics[0];
  check(s.function === 'stale' && s.code === 'use-after-release', 'stale function/code');
  expectPos(s.use, 10, 5, 'stale use');
  expectPos(s.origin, 8, 17, 'stale origin (borrow decl name)');
  expectPos(s.invalidate, 9, 5, 'stale invalidate (object remove)');

  const attached = runCli(resolve(repoRoot, 'task_support', 'fixtures', 'attached.c'));
  check(attached.status === 1, `attached.c exit 1, got ${attached.status}`);
  const a = JSON.parse(attached.stdout).diagnostics[0];
  check(a.code === 'attached-free', `attached code, got ${a.code}`);
  check(a.function === 'attached', 'attached function');
  expectPos(a.use, 6, 5, 'attached free call');
  expectPos(a.origin, 4, 17, 'child binding');
  expectPos(a.invalidate, 6, 5, 'attached-free invalidate equals the current free call');
  check(a.invalidate.line === a.use.line && a.invalidate.column === a.use.column,
    'attached-free invalidate is the current call position');

  const normal = runCli(resolve(repoRoot, 'task_support', 'fixtures', 'normal.c'));
  check(normal.status === 0, `task normal.c exit 0, got ${normal.status} stderr=${normal.stderr}`);
  const n = JSON.parse(normal.stdout);
  check(Array.isArray(n.diagnostics) && n.diagnostics.length === 0, 'task normal.c clean envelope');
});

caseOf('diagnostics', 'Parson API calls nested inside assert() expressions are still analyzed', async () => {
  const { diagnostics } = analyze('assert_expr.c');
  check(diagnostics.length === 1, `assert_expr.c: expected 1 UAF from calls inside asserts, got ${JSON.stringify(diagnostics)}`);
  const d = diagnostics[0];
  check(d.function === 'assert_expression_calls' && d.code === 'use-after-release', 'assert fixture function/code');
  expectPos(d.use, 16, 12, 'json_value_get_number inside the second assert (callee column after assert()');
  expectPos(d.origin, 14, 17, 'borrow binding');
  expectPos(d.invalidate, 15, 12, 'json_object_remove inside the first assert');
});

caseOf('diagnostics', 'diagnostics are sorted by position/code and carry the exact schema', async () => {
  const cli = runCli(fixturePath('deep_copy.c'));
  check(cli.status === 1, 'deep_copy.c CLI exits 1');
  const envelope = JSON.parse(cli.stdout);
  check(Object.keys(envelope).length === 1 && Array.isArray(envelope.diagnostics), 'envelope is exactly {diagnostics:[...]}');
  const ds = envelope.diagnostics;
  check(ds.length === 2, 'two diagnostics through CLI');
  for (const d of ds) {
    check(JSON.stringify(Object.keys(d).sort()) === JSON.stringify(['code', 'function', 'invalidate', 'origin', 'use'].sort()),
      `diagnostic keys exactly function/code/use/origin/invalidate, got ${Object.keys(d)}`);
    for (const p of ['use', 'origin', 'invalidate']) {
      check(typeof d[p]?.line === 'number' && typeof d[p]?.column === 'number', `${p} is {line,column}`);
    }
  }
  check(ds[0].use.line < ds[1].use.line, 'sorted by use line');
  const sorted = [...ds].sort((x, y) => x.use.line - y.use.line || x.use.column - y.use.column || x.code.localeCompare(y.code));
  check(JSON.stringify(sorted) === JSON.stringify(ds), 'output order matches line/column/code sort');
});

caseOf('diagnostics', 'unsupported constructs and compile failures exit 2 with location and reason', async () => {
  const loop = runCli(fixturePath('unsupported_loop.c'));
  check(loop.status === 2, `unsupported_loop exits 2, got ${loop.status}`);
  const loopJson = JSON.parse(loop.stdout);
  check(loopJson.fatal?.kind === 'unsupported', 'loop fatal kind unsupported');
  check(Array.isArray(loopJson.fatal.findings) && loopJson.fatal.findings.length > 0, 'loop findings present');
  check(loopJson.fatal.findings.some((f) => /loop/i.test(f.reason) && f.line === 8 && f.column === 5),
    `loop finding at 8:5 with reason, got ${JSON.stringify(loopJson.fatal.findings)}`);

  const unmodeled = runCli(fixturePath('unsupported_unmodeled.c'));
  check(unmodeled.status === 2, `unsupported_unmodeled exits 2, got ${unmodeled.status}`);
  const um = JSON.parse(unmodeled.stdout);
  check(um.fatal?.kind === 'unsupported' && /json_parse_string/.test(um.fatal.findings[0]?.reason ?? ''),
    `unmodeled call named in reason, got ${JSON.stringify(um.fatal)}`);

  const indirect = runCli(fixturePath('unsupported_indirect.c'));
  check(indirect.status === 2, `unsupported_indirect exits 2, got ${indirect.status}`);
  const ind = JSON.parse(indirect.stdout);
  check(ind.fatal?.kind === 'unsupported' && /indirect call/.test(ind.fatal.findings[0]?.reason ?? ''),
    `indirect call reason, got ${JSON.stringify(ind.fatal)}`);

  const broken = runCli(fixturePath('compile_error.c'));
  check(broken.status === 2, `compile_error exits 2, got ${broken.status}`);
  const be = JSON.parse(broken.stdout);
  check(be.fatal?.kind === 'compile-error', `compile-error kind, got ${be.fatal?.kind}`);
  check(!!be.fatal.findings[0]?.reason && typeof be.fatal.findings[0].line === 'number',
    `compile error carries location and reason, got ${JSON.stringify(be.fatal)}`);

  const missing = runCli(join(fixtureDir, 'does-not-exist.c'));
  check(missing.status === 2, 'missing input exits 2');
  check(JSON.parse(missing.stdout).fatal?.kind === 'compile-error', 'missing input reported as compile-error');
});

// Direct execution: run every registered case and report the tally.
const invokedDirectly = process.argv[1] && pathToFileURL(resolve(process.argv[1])).href === import.meta.url;
if (invokedDirectly) {
  const groupOrder = ['graph', 'flow', 'diagnostics'];
  let failed = 0;
  for (const group of groupOrder) {
    for (const c of cases.filter((x) => x.group === group)) {
      const before = count();
      try {
        await c.run();
        console.log(`PASS [${c.group}] ${c.name} (assertions ${count() - before})`);
      } catch (e) {
        failed += 1;
        console.error(`FAIL [${c.group}] ${c.name}: ${e?.message ?? e}`);
      }
    }
  }
  console.log(`\nborrow-check tests: ${cases.length} cases, ${count()} assertions, ${failed} failed`);
  process.exit(failed ? 1 : 0);
}
