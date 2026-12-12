// Strict numeric coercion for LOESS input rows.
//
// A row is only usable when both accessed values coerce to a finite number.
// This rejects null/undefined ("empty" cells), empty or whitespace-only
// strings, non-numeric text, NaN and positive/negative Infinity -- the
// values that previously produced a spurious x=0 point or poisoned the
// whole fit with NaN. Numeric strings (e.g. "3") still coerce as before.
export function finiteNumber(value) {
  if (value == null) return null;
  if (typeof value === 'string') {
    const text = value.trim();
    if (text === '') return null;
    value = Number(text);
  } else if (typeof value === 'boolean') {
    value = value ? 1 : 0;
  } else {
    value = Number(value);
  }
  return Number.isFinite(value) ? value : null;
}

// Single validation pass over the raw data. Returns the original row
// elements that have finite numeric x and y (so accessor semantics are
// preserved downstream), together with whether two valid rows share an x.
// The duplicate flag lets the caller choose the order-independent grouped
// engine while the all-distinct case keeps the historical row-wise path.
export function collectValidRows(data, x, y) {
  const rows = [];
  const seenX = new Set();
  let duplicateX = false;

  for (let i = 0; i < data.length; ++i) {
    const d = data[i];
    const xv = finiteNumber(x(d));
    if (xv === null) continue;
    const yv = finiteNumber(y(d));
    if (yv === null) continue;

    rows.push(d);
    if (!duplicateX) {
      if (seenX.has(xv)) duplicateX = true;
      else seenX.add(xv);
    }
  }

  return {rows, duplicateX};
}
