# CTU detection of array accesses through parameter indices

This note explains how the cross-translation-unit (CTU) buffer overrun check
correlates a buffer size and an index value that belong to the same call, how
that relation survives forwarding and save/load, and where the analysis stops
instead of guessing.

## What is supported

A function such as

```c
void leaf(int *p, int i) { p[i] = 1; }
```

is only dangerous in context. The check now recognizes the restricted pattern
where a pointer parameter is unconditionally indexed by an `int` parameter using
one of these forms:

- `p[i]`
- `p[i + k]` and `p[k + i]`
- `p[i - k]`

with `k` a known integer constant. Reads and writes are treated the same. The
element type must be `char` or `int`, and the element size comes from the
selected platform (for example `unix64` makes `int` four bytes).

At the call site the buffer must be a one-dimensional array with a compile-time
known length of the same `char`/`int` element type, and the index must be a
known `int`. The byte offset is `(index + k) * elementSize`, the byte size is
`length * elementSize`. An offset below zero (negative index) or greater than or
equal to the buffer size is reported as `ctuArrayIndex` with severity `error`,
using the existing message format and CWE 786/788.

## How the correlation is kept

The analysis extracts three independent summaries per translation unit:

1. `parameter-index`: "function F indexes pointer parameter a by int parameter
   b plus constant k". This is a *shape*, not a value.
2. `parameter-forward`: "function F forwards its parameter x to argument y of a
   call to G", where a pointer is forwarded unchanged and an int is forwarded as
   `x + offset`.
3. `parameter-argument`: "at this call site, argument y is a buffer of N bytes"
   or "argument y is the integer value v".

Whole-program matching starts from one `parameter-index` usage and walks towards
the callers. At every level the pointer and the index are resolved **from the
same call site** — the same call-id together with the same file/line/column.
This is the key invariant: a buffer size and an index value are only ever paired
when they come from one and the same call. Two safe calls such as
`leaf(a2, 1); leaf(a20, 10);` therefore cannot be combined into a bogus pair,
and two calls on the same source line are still distinguished because their
columns differ.

A forward record carries the location of the call it belongs to. When the walk
reaches a forwarding level, the pointer forward and the int forward whose
locations match are followed together, so changing the argument order (for
example `relay(int n, int *q)` calling `leaf(q, n + 1)`) keeps the buffer and
the index tied to each other. The integer offsets of every level are summed, and
the buffer is taken from the outermost call that supplies a concrete array.

Because each candidate pair is produced from one call site, safe and unsafe calls
can coexist: only the genuinely out-of-bounds chain is reported, and the first
safe path does not stop the search for a real one.

## Save and load

The new summaries are plain data (ids, argument numbers, offsets, element sizes
and source locations). They are serialized into the check file info as
`parameter-index-usage`, `parameter-forwarding` and `parameter-arguments`
elements and can be loaded again without any live `Token` pointers or in-process
tables. The build-directory mode therefore reconstructs exactly the same
diagnostics as the single-process scan. Old analyzer files that lack these
elements simply yield no parameter-index findings; nothing defaults to a zero
index, so the previous capabilities are unchanged.

## Where the analysis gives up

The check is intentionally conservative and only reports certain errors. It
does not report — and never invents a value — when:

- the integer argument or the array size is not known at compile time;
- the pointer is cast or offset (`(int*)a`, `a + 1`) instead of being passed
  unchanged;
- the index is computed in any way other than `i ± k` with constant `k`;
- the pointer or index parameter is modified, has its address taken, or is
  passed to another function before the access;
- the access is conditional (inside an `if`/loop/switch, or a `?:`, `&&`, `||`
  expression).

Corners that are already known to be in bounds are quiet. All synthesized
constants are bounds-checked, so implausible or overflowing offsets are dropped
instead of wrapping around. Forwarding recursion is bounded by
`--max-ctu-depth`, matching the existing CTU traversal rules; when a path is cut
off it does not affect the analysis of sibling paths.
