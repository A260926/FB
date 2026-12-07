// LDPC soft-decision teaching workbench: public, synthetic numeric policy.
// This is not a standards-compliant decoder and makes no attempt to be one.
//
// Conventions used throughout:
//   * LLR > 0 favours bit 0, LLR < 0 favours bit 1, LLR == 0 hard-decides to 0.
//   * q(j -> i) is the variable-to-check message on edge (row i, column j).
//   * r(i -> j) is the check-to-variable message on edge (row i, column j).
//   * Every stored message is clipped to [-clip, clip].
//   * sign(0) = +1, but a zero magnitude still makes the produced magnitude 0.

const MAX_ROWS = 8;
const MAX_COLS = 12;

function isFiniteNumber(v) {
  return typeof v === 'number' && Number.isFinite(v);
}

// Normalise -0 to +0.  The public policy treats a zero message as a zero
// magnitude with positive sign, and avoiding -0 keeps JSON output stable.
export function cleanZero(v) {
  return v === 0 ? 0 : v;
}

export function clipValue(v, clip) {
  if (v > clip) return clip;
  if (v < -clip) return -clip;
  return cleanZero(v);
}

// Positive/zero -> 0, negative -> 1.  "Exactly zero hard-decides to 0".
export function hardDecision(v) {
  return v > 0 ? 0 : v < 0 ? 1 : 0;
}

export function syndromeOf(H, bits) {
  return H.map((row) => {
    let s = 0;
    for (let j = 0; j < row.length; j += 1) {
      if (row[j] === 1) s ^= bits[j];
    }
    return s;
  });
}

function invalidResult(errors) {
  return {
    status: 'invalid',
    bits: null,
    syndrome: null,
    posterior: null,
    iterations: 0,
    trace: [],
    errors,
  };
}

function inconsistentResult(errors) {
  return {
    status: 'inconsistent',
    bits: null,
    syndrome: null,
    posterior: null,
    iterations: 0,
    trace: [],
    errors,
  };
}

function validateFixedBits(fixedBits, columns, errors) {
  if (fixedBits === undefined) return new Map();
  if (fixedBits === null || typeof fixedBits !== 'object' || Array.isArray(fixedBits)) {
    errors.push('fixedBits must be a plain object keyed by decimal column index');
    return new Map();
  }
  const fixed = new Map();
  for (const [key, value] of Object.entries(fixedBits)) {
    if (!/^(0|[1-9]\d*)$/.test(key)) {
      errors.push(`fixedBits key "${key}" is not a decimal column index`);
      continue;
    }
    const column = Number(key);
    if (column < 0 || column >= columns) {
      errors.push(`fixedBits key "${key}" is outside the matrix (0..${columns - 1})`);
      continue;
    }
    if (value !== 0 && value !== 1) {
      errors.push(`fixedBits[${key}] must be 0 or 1`);
      continue;
    }
    fixed.set(column, value);
  }
  return fixed;
}

function validateInput(input) {
  const errors = [];
  if (input === null || typeof input !== 'object' || Array.isArray(input)) {
    errors.push('input must be an object');
    return { errors, H: null, llr: null, fixed: new Map(), alpha: null, clip: null, maxIterations: null, schedule: null };
  }

  // Matrix shape and elements.
  const H = input.H;
  let rows = 0;
  let columns = 0;
  if (!Array.isArray(H)) {
    errors.push('H must be a two-dimensional array');
  } else if (H.length === 0) {
    errors.push('H must have at least one row');
  } else {
    rows = H.length;
    if (rows > MAX_ROWS) errors.push(`H has ${rows} rows; at most ${MAX_ROWS} are allowed`);
    if (!Array.isArray(H[0]) || H[0].length === 0) {
      errors.push('H must have at least one column');
    } else {
      columns = H[0].length;
      if (columns > MAX_COLS) errors.push(`H has ${columns} columns; at most ${MAX_COLS} are allowed`);
      for (let i = 0; i < H.length; i += 1) {
        if (!Array.isArray(H[i]) || H[i].length !== columns) {
          errors.push(`H is not rectangular at row ${i}`);
          break;
        }
        for (let j = 0; j < columns; j += 1) {
          if (H[i][j] !== 0 && H[i][j] !== 1) {
            errors.push(`H[${i}][${j}] must be 0 or 1`);
          }
        }
      }
    }
  }

  // Channel LLRs.
  const llr = input.llr;
  if (!Array.isArray(llr)) {
    errors.push('llr must be an array');
  } else {
    if (columns !== 0 && llr.length !== columns) {
      errors.push(`llr length ${llr.length} does not match H column count ${columns}`);
    }
    for (let j = 0; j < llr.length; j += 1) {
      if (!isFiniteNumber(llr[j])) errors.push(`llr[${j}] must be a finite number`);
    }
  }

  const fixed = validateFixedBits(input.fixedBits, columns, errors);

  if (!isFiniteNumber(input.alpha) || input.alpha <= 0 || input.alpha > 1) {
    errors.push('alpha must be a finite number in (0, 1]');
  }
  if (!isFiniteNumber(input.clip) || input.clip <= 0) {
    errors.push('clip must be a finite positive number');
  }
  if (!Number.isInteger(input.maxIterations) || input.maxIterations < 1 || input.maxIterations > 50) {
    errors.push('maxIterations must be an integer in 1..50');
  }
  if (input.schedule !== 'flooding' && input.schedule !== 'layered') {
    errors.push('schedule must be "flooding" or "layered"');
  }

  if (errors.length > 0) {
    return { errors, H, llr, fixed, alpha: input.alpha, clip: input.clip, maxIterations: input.maxIterations, schedule: input.schedule };
  }
  return { errors, H, llr, fixed, alpha: input.alpha, clip: input.clip, maxIterations: input.maxIterations, schedule: input.schedule };
}

// Turn fixed bits into per-row right-hand parity b and free-column equations,
// then test consistency over GF(2).  This runs before numeric decoding.
function buildParity(H, fixed) {
  const rows = H.length;
  const columns = H[0].length;
  const freeColumns = [];
  for (let j = 0; j < columns; j += 1) {
    if (!fixed.has(j)) freeColumns.push(j);
  }
  const freeIndex = new Map(freeColumns.map((j, idx) => [j, idx]));

  const b = new Array(rows).fill(0);
  const equations = [];
  for (let i = 0; i < rows; i += 1) {
    let rhs = 0;
    const coeffs = new Array(freeColumns.length).fill(0);
    for (let j = 0; j < columns; j += 1) {
      if (H[i][j] !== 1) continue;
      if (fixed.has(j)) {
        // A fixed 1 flips the right-hand parity of that row.
        if (fixed.get(j) === 1) rhs ^= 1;
      } else {
        coeffs[freeIndex.get(j)] = 1;
      }
    }
    b[i] = rhs;
    equations.push({ coeffs, rhs, row: i });
  }

  // Gaussian elimination over GF(2); a reduced 0 = 1 row is a contradiction.
  const work = equations.map((eq) => ({ coeffs: eq.coeffs.slice(), rhs: eq.rhs, row: eq.row }));
  let rank = 0;
  for (let c = 0; c < freeColumns.length && rank < work.length; c += 1) {
    let pivot = -1;
    for (let r = rank; r < work.length; r += 1) {
      if (work[r].coeffs[c] === 1) {
        pivot = r;
        break;
      }
    }
    if (pivot === -1) continue;
    const tmp = work[rank];
    work[rank] = work[pivot];
    work[pivot] = tmp;
    for (let r = 0; r < work.length; r += 1) {
      if (r === rank) continue;
      if (work[r].coeffs[c] === 1) {
        for (let k = 0; k < freeColumns.length; k += 1) {
          work[r].coeffs[k] ^= work[rank].coeffs[k];
        }
        work[r].rhs ^= work[rank].rhs;
      }
    }
    rank += 1;
  }
  for (const eq of work) {
    if (eq.rhs === 1 && eq.coeffs.every((c) => c === 0)) {
      return { consistent: false, row: eq.row, freeColumns, b };
    }
  }
  return { consistent: true, row: null, freeColumns, b };
}

function prepare(input) {
  const validation = validateInput(input);
  if (validation.errors.length > 0) return { invalid: true, errors: validation.errors };
  const { H, llr, fixed, alpha, clip, maxIterations, schedule } = validation;
  const parity = buildParity(H, fixed);
  if (!parity.consistent) {
    return {
      invalid: false,
      inconsistent: true,
      errors: [`GF(2) consistency check failed at row ${parity.row}: fixed bits and parity equations contradict`],
    };
  }

  const columns = H[0].length;
  const freeColumns = parity.freeColumns;
  const b = parity.b;
  const baseL = new Array(columns);
  const posterior = new Array(columns).fill(null);
  const bits = new Array(columns);
  for (let j = 0; j < columns; j += 1) {
    if (fixed.has(j)) {
      bits[j] = fixed.get(j);
    } else {
      baseL[j] = clipValue(llr[j], clip);
      posterior[j] = baseL[j];
      bits[j] = hardDecision(baseL[j]);
    }
  }

  const rowColumns = H.map((row) => {
    const cols = [];
    for (let j = 0; j < columns; j += 1) {
      if (row[j] === 1 && !fixed.has(j)) cols.push(j);
    }
    return cols;
  });

  return {
    invalid: false,
    inconsistent: false,
    errors: [],
    H,
    llr,
    fixed,
    alpha,
    clip,
    maxIterations,
    schedule,
    columns,
    rows: H.length,
    freeColumns,
    rowColumns,
    b,
    baseL,
    initialBits: bits,
    initialPosterior: posterior,
    initialSyndrome: syndromeOf(H, bits),
  };
}

function edgeKey(row, column) {
  return `${row},${column}`;
}

function traceEntry(row, column, value) {
  return { row, column, value: cleanZero(value) };
}

// Compute one row's check messages from a batch of q values.  Order follows the
// row's free columns; the caller may rely on that for stable trace ordering.
// Degree-1 rows send (-1)^b * clip directly and do not apply alpha.
function checkRowMessages(cols, qValues, b, alpha, clip, row) {
  const messages = [];
  const d = cols.length;
  if (d === 0) return messages;
  const bSign = b === 1 ? -1 : 1;
  if (d === 1) {
    messages.push(traceEntry(row, cols[0], cleanZero(bSign * clip)));
    return messages;
  }
  for (let a = 0; a < d; a += 1) {
    let sign = 1;
    let minAbs = Infinity;
    let hasZero = false;
    for (let o = 0; o < d; o += 1) {
      if (o === a) continue; // Exclude the edge's own q message.
      const v = qValues[o];
      if (v < 0) sign = -sign;
      const abs = Math.abs(v);
      if (abs === 0) hasZero = true;
      if (abs < minAbs) minAbs = abs;
    }
    let value;
    if (hasZero) {
      value = 0; // A zero magnitude elsewhere forces a zero message.
    } else {
      value = cleanZero(sign * bSign * alpha * minAbs);
    }
    messages.push(traceEntry(row, cols[a], value));
  }
  return messages;
}

function decodeFlooding(ctx) {
  const { H, alpha, clip, maxIterations, columns, freeColumns, rowColumns, b, baseL, initialBits, initialPosterior, initialSyndrome } = ctx;
  const trace = [];
  let lastBits = initialBits;
  let lastPosterior = initialPosterior;
  let lastSyndrome = initialSyndrome;
  let iterations = 0;

  // Initial check-to-variable messages are zero; q starts at the clipped channel.
  const q = new Map();
  for (let i = 0; i < rowColumns.length; i += 1) {
    for (const col of rowColumns[i]) q.set(edgeKey(i, col), baseL[col]);
  }

  for (let iteration = 1; iteration <= maxIterations; iteration += 1) {
    const newR = new Map();
    const checkMessages = [];
    const inputsToChecks = [];
    // Every new r in a flooding round reads only the previous round's q map.
    for (let i = 0; i < H.length; i += 1) {
      const cols = rowColumns[i];
      if (cols.length === 0) continue; // degree 0; b must be 0 after consistency check
      const qValues = cols.map((col) => q.get(edgeKey(i, col)));
      for (let k = 0; k < cols.length; k += 1) inputsToChecks.push(traceEntry(i, cols[k], qValues[k]));
      const messages = checkRowMessages(cols, qValues, b[i], alpha, clip, i);
      for (const msg of messages) {
        newR.set(edgeKey(i, msg.column), msg.value);
        checkMessages.push(msg);
      }
    }

    // Un-clipped posterior sum S = L + sum(new r), then display clip, and the
    // next q is clip(S - r(j->i)) -- never clip(S) first and then subtract.
    const S = new Array(columns).fill(0);
    for (let j = 0; j < columns; j += 1) {
      if (ctx.fixed.has(j)) continue;
      S[j] = baseL[j];
    }
    for (let i = 0; i < H.length; i += 1) {
      for (const col of rowColumns[i]) {
        S[col] += newR.get(edgeKey(i, col));
      }
    }

    const posterior = new Array(columns).fill(null);
    const bits = new Array(columns);
    for (let j = 0; j < columns; j += 1) {
      if (ctx.fixed.has(j)) {
        bits[j] = ctx.fixed.get(j);
      } else {
        posterior[j] = clipValue(S[j], clip);
        bits[j] = hardDecision(posterior[j]);
      }
    }

    const nextQ = new Map();
    const variableMessages = [];
    for (let i = 0; i < H.length; i += 1) {
      for (const col of rowColumns[i]) {
        const value = clipValue(S[col] - newR.get(edgeKey(i, col)), clip);
        nextQ.set(edgeKey(i, col), value);
        variableMessages.push(traceEntry(i, col, value));
      }
    }

    const syndrome = syndromeOf(H, bits);
    trace.push({
      iteration,
      freeColumns: freeColumns.slice(),
      checkMessages,
      variableMessages,
      // For flooding: the q values the check nodes consumed this round.
      checkInputs: inputsToChecks,
      posterior,
      // Unclipped S per column; fixed columns show null, matching posterior.
      rawPosterior: S.map((v, j) => (ctx.fixed.has(j) ? null : cleanZero(v))),
      bits,
      syndrome,
    });
    iterations = iteration;
    lastBits = bits;
    lastPosterior = posterior;
    lastSyndrome = syndrome;

    if (syndrome.every((s) => s === 0)) {
      return { status: 'converged', bits, syndrome, posterior, iterations, trace, errors: [] };
    }
    for (const [key, value] of nextQ) {
      q.set(key, value);
    }
  }

  return { status: 'limit', bits: lastBits, syndrome: lastSyndrome, posterior: lastPosterior, iterations, trace, errors: [] };
}

function decodeLayered(ctx) {
  const { H, alpha, clip, maxIterations, columns, freeColumns, rowColumns, b, baseL, initialBits, initialPosterior, initialSyndrome } = ctx;
  const trace = [];
  let lastBits = initialBits;
  let lastPosterior = initialPosterior;
  let lastSyndrome = initialSyndrome;
  let iterations = 0;

  // Raw, un-clipped free-variable beliefs; only display clips them.
  const B = new Array(columns).fill(0);
  for (const col of freeColumns) B[col] = baseL[col];
  const r = new Map(); // old check messages, all zero initially
  for (let i = 0; i < H.length; i += 1) {
    for (const col of rowColumns[i]) r.set(edgeKey(i, col), 0);
  }

  for (let iteration = 1; iteration <= maxIterations; iteration += 1) {
    const checkMessages = [];
    const variableMessages = [];
    const rowsTrace = [];

    for (let i = 0; i < H.length; i += 1) {
      const cols = rowColumns[i];
      const before = freeColumns.map((col) => B[col]);
      if (cols.length === 0) {
        // Degree-0 b=0 rows are ignored; still expose their unchanged beliefs.
        rowsTrace.push({ row: i, before, after: freeColumns.map((col) => B[col]) });
        continue;
      }

      // q for this row is computed from the current raw beliefs and the old r.
      const qValues = cols.map((col) => clipValue(B[col] - r.get(edgeKey(i, col)), clip));
      for (let k = 0; k < cols.length; k += 1) {
        variableMessages.push(traceEntry(i, cols[k], qValues[k]));
      }

      // The whole row's new r uses this single batch of q, simultaneously.
      const messages = checkRowMessages(cols, qValues, b[i], alpha, clip, i);
      for (let k = 0; k < cols.length; k += 1) {
        const col = cols[k];
        const newR = messages[k].value;
        const oldR = r.get(edgeKey(i, col));
        r.set(edgeKey(i, col), newR);
        B[col] += newR - oldR;
        checkMessages.push(messages[k]);
        // later rows see the updated raw B immediately
      }
      rowsTrace.push({ row: i, before, after: freeColumns.map((col) => B[col]) });
    }

    const posterior = new Array(columns).fill(null);
    const bits = new Array(columns);
    for (let j = 0; j < columns; j += 1) {
      if (ctx.fixed.has(j)) {
        bits[j] = ctx.fixed.get(j);
      } else {
        posterior[j] = clipValue(B[j], clip);
        bits[j] = hardDecision(posterior[j]);
      }
    }

    const syndrome = syndromeOf(H, bits);
    trace.push({
      iteration,
      freeColumns: freeColumns.slice(),
      checkMessages,
      variableMessages,
      posterior,
      rawPosterior: B.map((v, j) => (ctx.fixed.has(j) ? null : cleanZero(v))),
      bits,
      syndrome,
      rows: rowsTrace,
    });
    iterations = iteration;
    lastBits = bits;
    lastPosterior = posterior;
    lastSyndrome = syndrome;

    if (syndrome.every((s) => s === 0)) {
      return { status: 'converged', bits, syndrome, posterior, iterations, trace, errors: [] };
    }
  }

  return { status: 'limit', bits: lastBits, syndrome: lastSyndrome, posterior: lastPosterior, iterations, trace, errors: [] };
}

export function validateLDPCInput(input) {
  const result = validateInput(input);
  return { ok: result.errors.length === 0, errors: result.errors.slice() };
}

// Canonical signature covering every input that affects a trace: matrix,
// channel, fixed bits, numeric policy and schedule.  The UI stamps a run with
// this and refuses to paint a trace whose signature no longer matches.
export function inputSignature(input) {
  const norm = (v) => (typeof v === 'number' && v === 0 ? 0 : v);
  const fixed = isPlainObjectLike(input && input.fixedBits) ? input.fixedBits : {};
  const fixedKeys = Object.keys(fixed)
    .sort((a, b) => Number(a) - Number(b))
    .map((k) => [k, norm(fixed[k])]);
  return JSON.stringify({
    H: input && Array.isArray(input.H) ? input.H : null,
    llr: input && Array.isArray(input.llr) ? input.llr.map(norm) : null,
    alpha: norm(input && input.alpha),
    clip: norm(input && input.clip),
    maxIterations: norm(input && input.maxIterations),
    schedule: input && input.schedule,
    fixedBits: fixedKeys,
  });
}

function isPlainObjectLike(v) {
  return v !== null && typeof v === 'object' && !Array.isArray(v);
}

export function traceMatchesInput(runInput, currentInput) {
  return inputSignature(runInput) === inputSignature(currentInput);
}

// Initial (round 0) snapshot for the UI.  This is the same starting state the
// decoder uses; it is not a separately simulated animation state.
export function initialSnapshot(input) {
  const ctx = prepare(input);
  if (ctx.invalid) return { status: 'invalid', errors: ctx.errors, bits: null, syndrome: null, posterior: null, freeColumns: [], checkMessages: [], variableMessages: [] };
  if (ctx.inconsistent) return { status: 'inconsistent', errors: ctx.errors, bits: null, syndrome: null, posterior: null, freeColumns: ctx.freeColumns.slice(), checkMessages: [], variableMessages: [] };
  const checkMessages = [];
  const variableMessages = [];
  for (let i = 0; i < ctx.H.length; i += 1) {
    for (const col of ctx.rowColumns[i]) {
      checkMessages.push(traceEntry(i, col, 0));
      variableMessages.push(traceEntry(i, col, ctx.baseL[col]));
    }
  }
  return {
    status: 'ready',
    errors: [],
    bits: ctx.initialBits.slice(),
    syndrome: ctx.initialSyndrome.slice(),
    posterior: ctx.initialPosterior.slice(),
    freeColumns: ctx.freeColumns.slice(),
    checkMessages,
    variableMessages,
  };
}

export function decodeLDPC(input) {
  const ctx = prepare(input);
  if (ctx.invalid) return invalidResult(ctx.errors);
  if (ctx.inconsistent) return inconsistentResult(ctx.errors);

  if (ctx.initialSyndrome.every((s) => s === 0)) {
    // Initial hard decisions already form a legal word: stop at round 0.
    return {
      status: 'converged',
      bits: ctx.initialBits.slice(),
      syndrome: ctx.initialSyndrome.slice(),
      posterior: ctx.initialPosterior.slice(),
      iterations: 0,
      trace: [],
      errors: [],
    };
  }

  if (ctx.schedule === 'layered') return decodeLayered(ctx);
  return decodeFlooding(ctx);
}
