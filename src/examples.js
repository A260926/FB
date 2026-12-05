/* Illustrative example projects for the teaching lab.
 *
 * Each project is a plain object accepted by LogicSim.fromProject().
 * Times are integer ticks (1 tick = 1 ms in the UI). Expected behaviour is
 * asserted by test/examples.test.mjs.
 */

/** Example 1 — static-1 hazard in a two-level AND/OR network.
 *
 *   F = A·B + ¬A·C, with B=1, C=1, and A switching 0 -> 1 at t=10.
 *
 *   notA  : NOT  A      (rise 2, fall 2)
 *   g1    : AND  A,B    (rise 6, fall 6)
 *   g2    : AND  nA,C   (rise 2, fall 2)
 *   Y     : OR   g1,g2  (rise 5, fall 5)
 *
 *   A rises at t=10 -> nA falls at t=12 -> g2 (q) falls at t=14, while g1 (p)
 *   only rises at t=16. Y sees both inputs at 0 from t=14, schedules a fall for
 *   t=19, then p arrives and schedules a rise. With OR in **transport** mode
 *   both edges are delivered, so Y has a ~2-tick 0 pulse at t=19..21. Switch OR
 *   to **inertial** and the 2-tick input notch is shorter than its 5-tick
 *   delay, so the pending fall is cancelled and Y never leaves 1.
 */
export const staticHazard = {
  version: 1,
  title: '静态冒险：A 变化时 Y 出现窄脉冲',
  description:
    'F = A·B + ¬A·C，B=1、C=1，A 在 t=10 由 0 变 1。经 ¬A 的下路（q）先到，经 A 的上路（p）后到，' +
    '或门的两个输入短暂全为 0，输出 Y 跌出一个宽约 2 tick 的脉冲。' +
    '传输延迟把它完整保留；把或门换成惯性延迟后，因为这段输入低谷短于门延迟，' +
    '尚未生效的下降沿会被取消，Y 保持为 1。',
  settings: { maxEvents: 600, maxTogglesPerGate: 40, maxIterationsPerTick: 400 },
  sources: [
    { net: 'A', kind: 'switch', label: 'A', value: 0 },
    { net: 'B', kind: 'switch', label: 'B', value: 1 },
    { net: 'C', kind: 'switch', label: 'C', value: 1 },
  ],
  nets: [],
  gates: [
    { id: 'g_notA', kind: 'NOT', label: '¬A', inputs: ['A'], out: 'nA', rise: 2, fall: 2, mode: 'transport' },
    { id: 'g1', kind: 'AND', label: 'A·B', inputs: ['A', 'B'], out: 'p', rise: 6, fall: 6, mode: 'transport' },
    { id: 'g2', kind: 'AND', label: '¬A·C', inputs: ['nA', 'C'], out: 'q', rise: 2, fall: 2, mode: 'transport' },
    { id: 'gY', kind: 'OR', label: 'Y', inputs: ['p', 'q'], out: 'Y', rise: 5, fall: 5, mode: 'transport' },
  ],
  inputs: [
    { tick: 0, edges: [{ net: 'A', value: 0 }, { net: 'B', value: 1 }, { net: 'C', value: 1 }], source: 'setup', actionSeq: 1 },
    { tick: 10, edges: [{ net: 'A', value: 1 }], source: 'script', actionSeq: 2 },
    { tick: 40, edges: [{ net: 'A', value: 0 }], source: 'script', actionSeq: 3 },
  ],
  expectations: {
    glitchNet: 'Y',
    glitchValue: 0,
    glitchWindow: [14, 21],
    // Same circuit, only gY mode changed: pulse must disappear.
    inertialSuppresses: true,
  },
};

/** Example 2 — short input pulse, inertial vs transport.
 *
 *   sw goes 0 -> 1 at t=10, back to 0 at t=15 (a 5-tick pulse).
 *   g_sw is NOT with rise=10, fall=10.
 *
 *   Inertial  : the pending rising output event (would fire at t=20) is
 *               cancelled by the t=15 fall; Y never changes. A later pulse
 *               (t=40..80, 40 ticks wide) is wide enough and must pass.
 *   Transport : every output edge is delivered, including the 5-tick one.
 *
 *   Y2 is the same gate in transport mode with a second switch, making the
 *   two models visible side by side.
 */
export const shortPulse = {
  version: 1,
  title: '短脉冲：惯性延迟取消 vs 传输延迟保留',
  description:
    '开关 sw 在 t=10 变 1、t=15 变 0，只持续 5 个 tick，而反相器延迟是 10。' +
    '惯性模式下这次翻转太窄、不得传播，Y 始终为 0；传输模式下 t=20..25 能看到完整窄脉冲。' +
    't=40 开始的第二次脉冲宽 40，已经超过惯性延迟，必须正常通过——' +
    '这证明取消窄脉冲不会误删之后产生的有效事件。',
  settings: { maxEvents: 600, maxTogglesPerGate: 40, maxIterationsPerTick: 400 },
  sources: [
    { net: 'sw', kind: 'switch', label: 'sw', value: 0 },
    { net: 'sw2', kind: 'switch', label: 'sw2', value: 0 },
  ],
  nets: [],
  gates: [
    { id: 'g_inv', kind: 'NOT', label: '¬sw (惯性)', inputs: ['sw'], out: 'Y', rise: 10, fall: 10, mode: 'inertial' },
    { id: 'g_inv2', kind: 'NOT', label: '¬sw2 (传输)', inputs: ['sw2'], out: 'Y2', rise: 10, fall: 10, mode: 'transport' },
  ],
  inputs: [
    { tick: 0, edges: [{ net: 'sw', value: 0 }, { net: 'sw2', value: 0 }], source: 'setup', actionSeq: 1 },
    { tick: 10, edges: [{ net: 'sw', value: 1 }, { net: 'sw2', value: 1 }], source: 'script', actionSeq: 2 },
    { tick: 15, edges: [{ net: 'sw', value: 0 }, { net: 'sw2', value: 0 }], source: 'script', actionSeq: 3 },
    { tick: 40, edges: [{ net: 'sw', value: 1 }, { net: 'sw2', value: 1 }], source: 'script', actionSeq: 4 },
    { tick: 80, edges: [{ net: 'sw', value: 0 }, { net: 'sw2', value: 0 }], source: 'script', actionSeq: 5 },
  ],
  expectations: {
    inertialNet: 'Y',
    transportNet: 'Y2',
    narrowPulse: [10, 15],
    widePulse: [40, 80],
    note: '惯性：窄脉冲不出现，宽脉冲正常出现；传输：两个脉冲都出现。',
  },
};

/** Example 3 — simultaneous input edges.
 *
 *   XOR sees both inputs change at the same tick: a 0->1, b 1->0. Honest
 *   simultaneous evaluation leaves the output at 1. A naive array-order loop
 *   would briefly produce a 0 (a=1,b=1) and then back to 1: a phantom glitch.
 */
export const simultaneousEdges = {
  version: 1,
  title: '同时边沿：异或不应产生顺序相关的假毛刺',
  description:
    'XOR 的两个输入在同一 tick 同时翻转（a: 0→1，b: 1→0），输出逻辑上始终为 1。' +
    '如果按数组顺序逐条求值，会先看到 a=1,b=1（输出 0）再看到 a=1,b=0（输出 1），' +
    '凭空产生一个毛刺。本台把同一 tick 的边沿作为一批提交，XOR 只看到最终向量。',
  settings: { maxEvents: 400, maxTogglesPerGate: 20, maxIterationsPerTick: 400 },
  sources: [
    { net: 'a', kind: 'switch', label: 'a', value: 0 },
    { net: 'b', kind: 'switch', label: 'b', value: 1 },
  ],
  nets: [],
  gates: [
    { id: 'g_xor', kind: 'XOR', label: 'a⊕b', inputs: ['a', 'b'], out: 'x', rise: 3, fall: 3, mode: 'transport' },
  ],
  inputs: [
    { tick: 0, edges: [{ net: 'a', value: 0 }, { net: 'b', value: 1 }], source: 'setup', actionSeq: 1 },
    { tick: 10, edges: [{ net: 'a', value: 1 }, { net: 'b', value: 0 }], source: 'script', actionSeq: 2 },
  ],
  expectations: { quietNet: 'x', note: 'x 在整个仿真中始终为 1，没有任何翻转。' },
};

/** Example 4 — feedback: one stable latch and one genuinely oscillating ring.
 *
 *   Left: NAND SR latch with a consistent initial state (q=1, qbar=0). It must
 *   be accepted, follow its S̄/R̄ inputs, settle after each edge, and never be
 *   reported as an oscillation.
 *   Right: two NOT gates feeding each other (r1 -> r2 -> r1), delay 5, with
 *   inconsistent initial values. It oscillates forever and must be stopped at
 *   an explainable event limit, with only g_r1/g_r2 listed as the loop nodes.
 */
export const feedback = {
  version: 1,
  title: '组合反馈：稳定锁存 vs 振荡反相环',
  description:
    '左侧 NAND 锁存有反馈环但初始状态一致，上电后保持稳定，不能因为“有环”被拒绝；' +
    '右侧两级反相器首尾相接，初始值不一致，会持续振荡。仿真在可解释的事件上限处停止，' +
    '并高亮循环节点 g_r1、g_r2。',
  settings: { maxEvents: 600, maxTogglesPerGate: 30, maxIterationsPerTick: 400 },
  sources: [
    { net: 'Sbar', kind: 'switch', label: 'S̄', value: 1 },
    { net: 'Rbar', kind: 'switch', label: 'R̄', value: 1 },
  ],
  nets: [
    { id: 'q', initialValue: 1 },
    { id: 'qb', initialValue: 0 },
    { id: 'r1', initialValue: 0 },
    { id: 'r2', initialValue: 0 },
  ],
  gates: [
    { id: 'g_q', kind: 'NAND', label: 'Q', inputs: ['Sbar', 'qb'], out: 'q', rise: 4, fall: 4, mode: 'transport' },
    { id: 'g_qb', kind: 'NAND', label: 'Q̄', inputs: ['Rbar', 'q'], out: 'qb', rise: 4, fall: 4, mode: 'transport' },
    { id: 'g_r1', kind: 'NOT', label: 'ring1', inputs: ['r2'], out: 'r1', rise: 5, fall: 5, mode: 'transport' },
    { id: 'g_r2', kind: 'NOT', label: 'ring2', inputs: ['r1'], out: 'r2', rise: 5, fall: 5, mode: 'transport' },
  ],
  inputs: [
    { tick: 0, edges: [{ net: 'Sbar', value: 1 }, { net: 'Rbar', value: 1 }], source: 'setup', actionSeq: 1 },
    // Latch exercise: reset, release, set, release — q/qb settle after each step.
    { tick: 50, edges: [{ net: 'Rbar', value: 0 }], source: 'script', actionSeq: 2 },
    { tick: 80, edges: [{ net: 'Rbar', value: 1 }], source: 'script', actionSeq: 3 },
    { tick: 110, edges: [{ net: 'Sbar', value: 0 }], source: 'script', actionSeq: 4 },
    { tick: 140, edges: [{ net: 'Sbar', value: 1 }], source: 'script', actionSeq: 5 },
  ],
  expectations: {
    stableGates: ['g_q', 'g_qb'],
    loopGates: ['g_r1', 'g_r2'],
    latchTransitions: { q: [[58, 0], [114, 1]], qb: [[54, 1], [118, 0]] },
    note: '反相环达到翻转上限后停止，循环节点只报告 g_r1/g_r2；NAND 锁存的 q/qb 随 S̄/R̄ 正常翻转、每一步都重新稳定，不参与振荡判定。',
  },
};

export const EXAMPLES = { staticHazard, shortPulse, simultaneousEdges, feedback };

export default EXAMPLES;
