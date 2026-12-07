// Synthetic fixtures used by the workbench's own explorer and tests.
// Purely pedagogical: no claim of conformance with any communication standard.

export const channelDemo = {
  H: [
    [1, 1, 0, 1, 0, 0],
    [0, 1, 1, 0, 1, 0],
    [1, 0, 1, 0, 0, 1],
  ],
  llr: [3, 3, 3, -1, 3, 3],
  alpha: 1,
  clip: 20,
  maxIterations: 5,
  fixedBits: {},
  schedule: 'flooding',
};

// A single parity check whose two channel LLRs disagree: the hard decisions
// can never satisfy x0 = x1, so flooding cannot fix it and hits the limit.
export const limitDemo = {
  H: [[1, 1]],
  llr: [1, -1],
  alpha: 0.5,
  clip: 4,
  maxIterations: 3,
  fixedBits: {},
  schedule: 'flooding',
};

// A chain of parity checks x0=x1, x1=x2, x2=x3 with a single strong negative
// LLR at x0. Flooding needs several rounds to propagate; layered settles fast.
export const chainDemo = {
  H: [
    [1, 1, 0, 0],
    [0, 1, 1, 0],
    [0, 0, 1, 1],
  ],
  llr: [10, -1, -1, -1],
  alpha: 1,
  clip: 20,
  maxIterations: 5,
  fixedBits: {},
  schedule: 'flooding',
};

// Fixed bits make two rows jointly contradictory: row 0 wants x0=1 and row 3
// wants x3=0, but a single chain ties x0 = x3. The GF(2) pre-check must
// report inconsistent instead of decoding.
export const inconsistentDemo = {
  H: [
    [1, 1, 0, 0],
    [0, 1, 1, 0],
    [0, 0, 1, 1],
  ],
  llr: [10, -1, -1, -1],
  alpha: 1,
  clip: 20,
  maxIterations: 5,
  fixedBits: { 0: 1, 3: 0 },
  schedule: 'flooding',
};
