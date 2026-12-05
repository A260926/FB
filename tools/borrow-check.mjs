#!/usr/bin/env node
// borrow-check.mjs — offline borrowed-pointer checker for Parson C call code.
//
// Usage:
//   node tools/borrow-check.mjs <input.c>
//
// Exit codes:
//   0  no misuse diagnostics
//   1  one or more diagnostics were found (stdout: {"diagnostics":[...]})
//   2  compilation failure or unsupported input (stdout: {"fatal":{...}})
//
// The checker runs the system Clang to produce a JSON AST, analyzes only the
// functions defined in the input file, and never compiles or executes the
// input. See tools/README.md for the modeled API subset and position rules.

import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import {
  runClangAst, parseAstJson, parseClangErrors, BorrowFatal,
} from './borrow-ast.mjs';
import { analyzeAst } from './borrow-flow.mjs';

export const USAGE = 'Usage: node tools/borrow-check.mjs <input.c>';

// Programmatic entry used by tests: returns { diagnostics } or throws
// BorrowFatal (kind 'compile-error' | 'unsupported').
export function checkFile(inputPath) {
  const abs = resolve(inputPath);
  let source;
  try {
    source = readFileSync(abs, 'utf8');
  } catch (e) {
    throw new BorrowFatal('compile-error', [{
      reason: `cannot read input file '${abs}': ${e.message}`,
    }]);
  }
  const clangRun = runClangAst(abs);

  if (clangRun.error) {
    throw new BorrowFatal('compile-error', [{
      reason: `failed to invoke Clang (${clangRun.clang}): ${clangRun.error.message}`,
    }]);
  }
  if (clangRun.status !== 0) {
    throw new BorrowFatal('compile-error', parseClangErrors(clangRun.stderr));
  }

  const ast = parseAstJson(clangRun.stdout);
  return analyzeAst(ast, source, abs);
}

function emitFatal(err) {
  const payload = {
    fatal: {
      kind: err?.kind ?? 'internal',
      message: err?.message ?? String(err),
      findings: Array.isArray(err?.findings) ? err.findings : [],
    },
  };
  process.stdout.write(`${JSON.stringify(payload, null, 2)}\n`);
  for (const f of payload.fatal.findings) {
    const where = f.line ? `${f.file ? `${f.file}:` : ''}${f.line}${f.column ? `:${f.column}` : ''} ` : '';
    process.stderr.write(`borrow-check: ${payload.fatal.kind}: ${where}${f.reason}\n`);
  }
  return 2;
}

function main(argv) {
  const args = argv.slice(2);
  if (args.length !== 1 || args[0] === '-h' || args[0] === '--help') {
    process.stderr.write(`${USAGE}\n`);
    if (args.length === 0) process.exit(2);
    process.stdout.write(`Parson borrow checker\n\n${USAGE}\n`);
    process.stdout.write('See tools/README.md for details.\n');
    process.exit(0);
  }

  let result;
  try {
    result = checkFile(args[0]);
  } catch (err) {
    if (err instanceof BorrowFatal) process.exit(emitFatal(err));
    process.stderr.write(`borrow-check: internal error: ${err?.stack ?? err}\n`);
    process.exit(emitFatal(new BorrowFatal('internal', [{ reason: String(err?.message ?? err) }])));
  }

  process.stdout.write(`${JSON.stringify({ diagnostics: result.diagnostics }, null, 2)}\n`);
  process.exit(result.diagnostics.length ? 1 : 0);
}

const invokedPath = process.argv[1] ? resolve(process.argv[1]) : null;
if (invokedPath === fileURLToPath(import.meta.url)) {
  main(process.argv);
}

export { BorrowFatal };
