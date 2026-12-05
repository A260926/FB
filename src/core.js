/*
 * 小型乱序执行教学内核（无内存指令）
 *
 * 模型要点：
 *  - 指令集：MOVI / ADD / MUL / BRANCH / TRAP，架构寄存器固定为 r0..r7。
 *  - 每周期阶段顺序：取指 -> 提交 -> 执行 -> 发射。
 *    因此一条指令执行完成的当周期不会提交；它最早在下一周期按 ROB 顺序提交。
 *  - 发射（issue）时分配唯一的 ROB 标签（tag），并把该指令放入一个空保留站。
 *    指令的操作数以“生产者标签”记录，写回时只唤醒标签完全相同的消费者。
 *  - 执行完成只把结果写进 ROB 表项并唤醒消费者；架构寄存器只在 ROB 队首提交时更新。
 *  - 分支固定“预测不跳转”；实际跳转目标等于顺序下一条时算预测正确，否则在分支
 *    提交时回退取指、丢弃所有年轻指令，并把重命名表恢复为已提交值。
 *  - TRAP 执行完成后只“挂起”；只有它成为 ROB 队首并提交时才报告精确异常。
 *    更老的分支若随后判定走错路径，年轻 TRAP 会随错路径一起丢弃，不报告异常。
 *  - 全部状态都是纯 JS 数据，逐周期快照可直接 JSON 序列化，用于保存和重新播放。
 */

const REGISTER_NAMES = Object.freeze(['r0', 'r1', 'r2', 'r3', 'r4', 'r5', 'r6', 'r7']);

const MNEMONICS = Object.freeze({
  MOVI: { reads: 0, writes: 1, latencyKey: 'MOVI' },
  ADD: { reads: 2, writes: 1, latencyKey: 'ADD' },
  MUL: { reads: 2, writes: 1, latencyKey: 'MUL' },
  BRANCH: { reads: 1, writes: 0, latencyKey: 'BRANCH' },
  TRAP: { reads: 0, writes: 0, latencyKey: 'TRAP' },
});

const DEFAULT_LATENCIES = Object.freeze({
  MOVI: 1,
  ADD: 2,
  MUL: 6,
  BRANCH: 1,
  TRAP: 1,
});

const DEFAULT_CONFIG = Object.freeze({
  issueWidth: 2,        // 每周期最多发射 2 条（对应两个保留站）
  commitWidth: 1,       // 每周期最多提交 1 条，突出“顺序提交”瓶颈
  robSize: 8,           // 8 项重排序缓冲
  stationCount: 2,      // 两个保留站
  fetchQueueSize: 4,    // 取指/译码队列容量（教学用的小前端缓冲）
  latencies: DEFAULT_LATENCIES,
  initialRegisters: Object.freeze({ r0: 0, r1: 1, r2: 2, r3: 3, r4: 4, r5: 5, r6: 6, r7: 7 }),
});

function assertInteger(value, name, min) {
  if (!Number.isInteger(value) || value < min) {
    throw new TypeError(`${name} 必须是 >= ${min} 的整数，收到 ${JSON.stringify(value)}`);
  }
}

function normalizeConfig(overrides = {}) {
  const cfg = overrides && typeof overrides === 'object' ? overrides : {};
  const out = {
    issueWidth: cfg.issueWidth ?? DEFAULT_CONFIG.issueWidth,
    commitWidth: cfg.commitWidth ?? DEFAULT_CONFIG.commitWidth,
    robSize: cfg.robSize ?? DEFAULT_CONFIG.robSize,
    stationCount: cfg.stationCount ?? DEFAULT_CONFIG.stationCount,
    fetchQueueSize: cfg.fetchQueueSize ?? DEFAULT_CONFIG.fetchQueueSize,
    latencies: { ...DEFAULT_LATENCIES, ...(cfg.latencies ?? {}) },
    initialRegisters: { ...DEFAULT_CONFIG.initialRegisters, ...(cfg.initialRegisters ?? {}) },
  };
  assertInteger(out.issueWidth, 'issueWidth', 1);
  assertInteger(out.commitWidth, 'commitWidth', 1);
  assertInteger(out.robSize, 'robSize', 1);
  assertInteger(out.stationCount, 'stationCount', 1);
  assertInteger(out.fetchQueueSize, 'fetchQueueSize', 1);
  for (const mnemonic of Object.keys(DEFAULT_LATENCIES)) {
    assertInteger(out.latencies[mnemonic], `latencies.${mnemonic}`, 1);
  }
  for (const [reg, value] of Object.entries(out.initialRegisters)) {
    if (!REGISTER_NAMES.includes(reg)) throw new TypeError(`initialRegisters 含未知寄存器 ${reg}`);
    if (!Number.isInteger(value)) throw new TypeError(`initialRegisters.${reg} 必须是整数`);
  }
  return Object.freeze({
    ...out,
    latencies: Object.freeze(out.latencies),
    initialRegisters: Object.freeze(out.initialRegisters),
  });
}

function splitSourceLines(source) {
  let raw;
  if (typeof source === 'string') raw = source.split(/\r?\n/);
  else if (Array.isArray(source)) raw = source.map((line) => String(line));
  else throw new TypeError('程序必须是字符串或字符串数组');
  return raw.map((line) => line.replace(/\/\/.*$/, '').replace(/#.*$/, '').trim());
}

function isRegister(token) {
  return typeof token === 'string' && REGISTER_NAMES.includes(token);
}

function parseRegister(token, lineNo, errors, role) {
  if (!isRegister(token)) {
    errors.push({ lineNo, message: `${role} 必须是 ${REGISTER_NAMES[0]}..${REGISTER_NAMES.at(-1)} 之一，收到 ${JSON.stringify(token)}` });
    return null;
  }
  return token;
}

/**
 * 解析教学汇编程序。
 * 标签既可单独占一行，也可写成 `label: INSTR`。
 * BRANCH 目标可以写标签或 0 基的指令序号；序号允许等于指令总数（跳到程序末尾）。
 * 返回 { instructions, errors, labels, sourceLines }；有 errors 时不可运行。
 */
function parseProgram(source) {
  const sourceLines = splitSourceLines(source);
  const errors = [];
  const labels = new Map();
  const lineRecords = [];
  let instrCount = 0;

  // 第一遍：识别标签与指令所在行，建立“标签 -> 指令序号”映射。
  // 纯标签行不占用序号；行内标签 `label: INSTR` 与同一行的指令共用序号。
  for (let li = 0; li < sourceLines.length; li += 1) {
    const lineNo = li + 1;
    let code = sourceLines[li];
    if (!code) continue;
    const lineLabels = [];
    let match = code.match(/^([A-Za-z_][A-Za-z0-9_]*)\s*:\s*(.*)$/);
    while (match) {
      const label = match[1];
      if (labels.has(label)) {
        errors.push({ lineNo, message: `标签 ${label} 重复定义` });
      } else {
        labels.set(label, instrCount);
        lineLabels.push(label);
      }
      code = match[2].trim();
      match = code.match(/^([A-Za-z_][A-Za-z0-9_]*)\s*:\s*(.*)$/);
    }
    if (!code) continue;
    lineRecords.push({ lineNo, code, instIndex: instrCount, labels: lineLabels });
    instrCount += 1;
  }

  const instructionCount = instrCount;
  const instructions = [];
  for (const record of lineRecords) {
    const { lineNo, code, instIndex, labels: instLabels } = record;
    const mnemonicMatch = code.match(/^([A-Za-z]+)\s*(.*)$/);
    if (!mnemonicMatch) {
      errors.push({ lineNo, message: `无法识别指令 ${JSON.stringify(code)}` });
      instructions.push({ index: instIndex, lineNo, labels: instLabels, mnemonic: 'INVALID', text: code, operands: [] });
      continue;
    }
    const mnemonic = mnemonicMatch[1].toUpperCase();
    const rest = mnemonicMatch[2].trim();
    if (!MNEMONICS[mnemonic]) {
      errors.push({ lineNo, message: `未知指令 ${mnemonic}` });
      instructions.push({ index: instIndex, lineNo, labels: instLabels, mnemonic: 'INVALID', text: code, operands: [] });
      continue;
    }
    const tokens = rest ? rest.split(',').map((x) => x.trim()) : [];
    const operands = [];
    let dest = null;
    let imm = null;
    let target = null;
    let text = mnemonic;

    if (mnemonic === 'MOVI') {
      if (tokens.length !== 2) {
        errors.push({ lineNo, message: 'MOVI 需要 2 个操作数：MOVI rD, 立即数' });
      } else {
        dest = parseRegister(tokens[0], lineNo, errors, 'MOVI 目的操作数');
        if (!/^[+-]?\d+$/.test(tokens[1])) {
          errors.push({ lineNo, message: `MOVI 立即数必须是十进制整数，收到 ${JSON.stringify(tokens[1])}` });
        } else {
          imm = Number(tokens[1]);
          if (!Number.isSafeInteger(imm)) errors.push({ lineNo, message: 'MOVI 立即数超出安全整数范围' });
        }
      }
    } else if (mnemonic === 'ADD' || mnemonic === 'MUL') {
      if (tokens.length !== 3) {
        errors.push({ lineNo, message: `${mnemonic} 需要 3 个操作数：${mnemonic} rD, rS1, rS2` });
      } else {
        dest = parseRegister(tokens[0], lineNo, errors, `${mnemonic} 目的操作数`);
        const s1 = parseRegister(tokens[1], lineNo, errors, `${mnemonic} 源操作数 1`);
        const s2 = parseRegister(tokens[2], lineNo, errors, `${mnemonic} 源操作数 2`);
        if (s1) operands.push({ kind: 'reg', reg: s1 });
        if (s2) operands.push({ kind: 'reg', reg: s2 });
      }
    } else if (mnemonic === 'BRANCH') {
      if (tokens.length !== 2) {
        errors.push({ lineNo, message: 'BRANCH 需要 2 个操作数：BRANCH 条件, 目标' });
      } else {
        const condToken = tokens[0];
        if (/^(true|false)$/i.test(condToken)) {
          operands.push({ kind: 'imm', value: condToken.toLowerCase() === 'true' ? 1 : 0 });
        } else if (isRegister(condToken)) {
          operands.push({ kind: 'reg', reg: condToken });
        } else if (/^[+-]?\d+$/.test(condToken)) {
          operands.push({ kind: 'imm', value: Number(condToken) });
        } else {
          errors.push({ lineNo, message: `BRANCH 条件必须是 true/false、整数或寄存器，收到 ${JSON.stringify(condToken)}` });
        }
        const targetToken = tokens[1];
        if (/^\d+$/.test(targetToken)) {
          const idx = Number(targetToken);
          if (idx > instructionCount) errors.push({ lineNo, message: `BRANCH 目标序号 ${idx} 超出程序范围 0..${instructionCount}` });
          else target = { token: targetToken, index: idx, label: null };
        } else if (/^[A-Za-z_][A-Za-z0-9_]*$/.test(targetToken)) {
          if (!labels.has(targetToken)) errors.push({ lineNo, message: `BRANCH 目标标签 ${targetToken} 未定义` });
          else {
            const idx = labels.get(targetToken);
            target = { token: targetToken, index: idx, label: targetToken };
          }
        } else {
          errors.push({ lineNo, message: `BRANCH 目标必须是标签或非负整数，收到 ${JSON.stringify(targetToken)}` });
        }
      }
    } else if (mnemonic === 'TRAP') {
      if (tokens.length !== 0) errors.push({ lineNo, message: 'TRAP 不接受操作数' });
    }

    if (mnemonic === 'MOVI') text = `MOVI ${dest ?? tokens[0] ?? '?'},${imm ?? tokens[1] ?? '?'}`;
    else if (mnemonic === 'ADD' || mnemonic === 'MUL') {
      text = `${mnemonic} ${dest ?? tokens[0] ?? '?'},${operands[0]?.reg ?? tokens[1] ?? '?'},${operands[1]?.reg ?? tokens[2] ?? '?'}`;
    } else if (mnemonic === 'BRANCH') {
      const condText = operands[0]?.kind === 'reg' ? operands[0].reg : (operands[0]?.value === 1 ? 'true' : operands[0]?.value === 0 ? 'false' : String(operands[0]?.value));
      text = `BRANCH ${condText ?? tokens[0] ?? '?'},${target?.label ?? target?.token ?? tokens[1] ?? '?'}`;
    }

    instructions.push({
      index: instIndex,
      lineNo,
      labels: instLabels,
      label: instLabels[0] ?? null,
      pcLabel: instLabels[0] ? `${instLabels[0]}(#${instIndex})` : `#${instIndex}`,
      mnemonic,
      dest,
      imm,
      operands,
      target,
      text,
    });
  }

  if (instructions.length === 0 && errors.length === 0) {
    errors.push({ lineNo: 1, message: '程序为空，至少需要一条指令' });
  }
  const sourceText = typeof source === 'string' ? source : source.join('\n');
  return { instructions, errors, labels, sourceLines, sourceText, instructionCount };
}

function fmtTag(tag) {
  return `#${tag}`;
}

function taglessRefText(ref) {
  if (ref.kind === 'imm') return String(ref.value);
  if (ref.kind === 'arch') return `${ref.reg}@${ref.value}`;
  if (ref.kind === 'rob') return ref.ready ? `${fmtTag(ref.tag)}=${ref.value}` : `${fmtTag(ref.tag)}(等待)`;
  return '?';
}

function mappingText(ref) {
  if (ref.kind === 'arch') return `${ref.reg}@${ref.value}`;
  return fmtTag(ref.tag);
}

function makeImmRef(name, value) {
  return { name, kind: 'imm', ready: true, value, reg: null, tag: null };
}

function serializeRef(ref) {
  return {
    name: ref.name,
    kind: ref.kind,
    reg: ref.reg ?? null,
    tag: ref.kind === 'rob' ? fmtTag(ref.tag) : null,
    ready: Boolean(ref.ready),
    value: ref.ready && ref.kind !== 'imm' ? (ref.value ?? null) : null,
    immediate: ref.kind === 'imm' ? ref.value : null,
    display: taglessRefText(ref),
  };
}

function digestTimeline(timeline) {
  // FNV-1a 32 位摘要，仅用于核对“保存后重放”的一致性。
  const text = JSON.stringify(timeline);
  let hash = 0x811c9dc5;
  for (let i = 0; i < text.length; i += 1) {
    hash ^= text.charCodeAt(i);
    hash = Math.imul(hash, 0x01000193);
  }
  return (hash >>> 0).toString(16).padStart(8, '0');
}

class Machine {
  constructor(source, configOverrides = {}) {
    this.config = normalizeConfig(configOverrides);
    const parsed = parseProgram(source);
    if (parsed.errors.length) {
      const error = new Error(`程序解析失败：${parsed.errors.map((e) => `第 ${e.lineNo} 行 ${e.message}`).join('；')}`);
      error.name = 'ProgramParseError';
      error.parseErrors = parsed.errors;
      throw error;
    }
    this.programSource = parsed.sourceText;
    this.program = parsed.instructions;
    this.pcLabels = parsed.labels;
    this.segments = [{ atCycle: 0, source: parsed.sourceText, instructionCount: parsed.instructionCount }];
    this.reset();
  }

  _pcLabel(index) {
    if (index >= this.program.length) return 'END';
    const inst = this.program[index];
    return inst.pcLabel;
  }

  _pcShort(index) {
    if (index >= this.program.length) return 'END';
    const inst = this.program[index];
    return inst.label ?? `#${index}`;
  }

  reset() {
    this.cycle = 0;
    this.arch = { ...this.config.initialRegisters };
    this.trueRegs = {};
    for (const reg of REGISTER_NAMES) {
      this.trueRegs[reg] = { kind: 'arch', reg, value: this.arch[reg] };
    }
    this.rob = [];
    this.stations = Array.from({ length: this.config.stationCount }, (_, i) => ({
      name: `S${i}`,
      tag: null,
      refs: [],
    }));
    this.decoded = [];
    this.fetchIndex = 0;
    this.nextTag = 0;
    this.commitHistory = [];
    this.fault = null;
    this.trapReported = false;
    this.halted = false;
    this.didReachLimit = false;
    this.branchMispredicts = 0;
    this.squashCount = 0;
    this.timeline = [];
    this.lastCycle = null;
    this.cycleEvents = [];
    this.eventLog = [];
    this.segments = [{ atCycle: 0, source: this.programSource, instructionCount: this.program.length }];
    this.maxRobOccupancy = 0;
    this.maxStationUse = 0;
    this._startCycleData();
    this.cycleEvents.push({ type: 'reset', detail: '复位：重命名表全部指向架构寄存器，ROB 与保留站为空；未提交状态已清空' });
    this.eventLog.push(...this.cycleEvents);
    const snapshot = this._makeSnapshot('setup');
    this.timeline.push(snapshot);
    this.lastCycle = snapshot;
  }

  /**
   * 暂停后改下一段程序：清空全部未提交状态（ROB、保留站、译码队列、挂起的 TRAP、
   * 重命名表），架构寄存器回到初值，已提交结果不跨段保留。周期号、时间线、
   * 已提交历史保留，便于对照“换程序前后”。返回换段信息。
   */
  /**
   * 暂停后改下一段程序：清空全部未提交状态（ROB、保留站、译码队列、挂起的 TRAP、
   * 重命名表），架构寄存器可选保留或复位。周期号、时间线、已提交历史保留，便于对照
   * “换程序前后”。返回换段信息。
   */
  replaceProgram(source, reason = '暂停后改下一段程序', options = {}) {
    const parsed = parseProgram(source);
    if (parsed.errors.length) {
      const error = new Error(`程序解析失败：${parsed.errors.map((e) => `第 ${e.lineNo} 行 ${e.message}`).join('；')}`);
      error.name = 'ProgramParseError';
      error.parseErrors = parsed.errors;
      throw error;
    }
    const keepArch = options.keepArchitecturalState !== false;
    const discardedRob = this.rob.map((entry) => ({ tag: fmtTag(entry.tag), index: entry.index, pc: entry.pc, text: entry.op.text }));
    const discardedQueue = this.decoded.map((d) => ({ index: d.index, pc: d.pc, text: d.text }));
    const discardedTraps = this.rob
      .filter((entry) => entry.op.mnemonic === 'TRAP')
      .map((entry) => ({ tag: fmtTag(entry.tag), index: entry.index, armed: Boolean(entry.trapArmed) }));
    const previousProgram = this.programSource;
    const previousProgramLength = this.program.length;
    const wasState = {
      cycle: this.cycle,
      robCount: this.rob.length,
      stationUse: this.stations.filter((s) => s.tag !== null).length,
      queueCount: this.decoded.length,
      fault: this.fault ? fmtTag(this.fault.tag) : null,
      trapArmed: this.rob.some((entry) => entry.trapArmed),
      arch: { ...this.arch },
    };
    // 清空未提交执行状态。
    this.rob = [];
    for (const station of this.stations) {
      station.tag = null;
      station.refs = [];
    }
    this.decoded = [];
    this.fault = null;
    this.trapReported = false;
    this.halted = false;
    this.didReachLimit = false;
    this.fetchIndex = 0;
    if (!keepArch) this.arch = { ...this.config.initialRegisters };
    // 无论是否保留架构结果，重命名表都必须回到已提交状态，丢弃投机映射。
    for (const reg of REGISTER_NAMES) {
      this.trueRegs[reg] = { kind: 'arch', reg, value: this.arch[reg] };
    }
    this.program = parsed.instructions;
    this.programSource = parsed.sourceText;
    this.pcLabels = parsed.labels;
    this.segments.push({ atCycle: this.cycle, source: parsed.sourceText, instructionCount: parsed.instructionCount, reason, keepArch });
    this._startCycleData();
    this.cycleEvents.push({
      type: 'program-replaced',
      detail: `${reason}：丢弃 ${discardedRob.length} 项 ROB、${discardedTraps.length} 条挂起 TRAP、${discardedQueue.length} 条译码队列项与全部保留站${keepArch ? '；保留已提交架构结果' : '；架构寄存器也复位为初值'}；重命名表回到已提交状态；周期号从 ${this.cycle} 继续递增`,
    });
    this.eventLog.push(...this.cycleEvents);
    const snapshot = this._makeSnapshot('replace');
    snapshot.replaced = {
      previousProgram,
      previousProgramLength,
      reason,
      keepArchitecturalState: keepArch,
      discardedRob,
      discardedQueue,
      discardedTraps,
      wasState,
    };
    this.timeline.push(snapshot);
    this.lastCycle = snapshot;
    return snapshot.replaced;
  }

  _startCycleData() {
    this.cycleEvents = [];
    this.cycleData = {
      fetch: [],
      issue: [],
      executeStart: [],
      completions: [],
      commits: [],
      squashes: [],
      stalls: [],
      fetchRedirect: null,
    };
  }

  _recordStall(stage, kind, detail) {
    this.cycleData.stalls.push({ stage, kind, detail });
  }

  _mappingStrings() {
    const out = {};
    for (const reg of REGISTER_NAMES) out[reg] = mappingText(this.trueRegs[reg]);
    return out;
  }

  _stationFor(tag) {
    return this.stations.find((s) => s.tag === tag) ?? null;
  }

  _findRob(tag) {
    return this.rob.find((entry) => entry.tag === tag) ?? null;
  }

  _entryStateText(entry) {
    if (!entry) return '';
    if (entry.state === 'done') return entry.op.mnemonic === 'TRAP' && entry.trapArmed ? '完成·异常挂起' : '完成待提交';
    if (entry.state === 'busy') return `执行中(剩${entry.remaining})`;
    const waiting = entry.refs.filter((r) => r.kind === 'rob' && !r.ready).map((r) => fmtTag(r.tag));
    return waiting.length ? `等待 ${waiting.join(',')}` : '就绪待执行';
  }

  _serializeEntry(entry) {
    return {
      tag: fmtTag(entry.tag),
      tagNumber: entry.tag,
      tagText: fmtTag(entry.tag),
      index: entry.index,
      pc: entry.pc,
      text: entry.op.text,
      mnemonic: entry.op.mnemonic,
      dest: entry.dest,
      destMapping: entry.destMapping,
      sources: entry.refs.map(serializeRef),
      state: entry.state,
      stateText: this._entryStateText(entry),
      station: this._stationFor(entry.tag)?.name ?? null,
      remaining: entry.remaining,
      issueCycle: entry.issueCycle,
      startCycle: entry.startCycle,
      doneCycle: entry.doneCycle,
      value: entry.value ?? null,
      trapArmed: Boolean(entry.trapArmed),
      branch: entry.result ? { ...entry.result } : null,
    };
  }

  _serializeStation(station) {
    const entry = station.tag === null ? null : this._findRob(station.tag);
    return {
      name: station.name,
      tag: station.tag === null ? null : fmtTag(station.tag),
      index: entry?.index ?? null,
      text: entry?.op.text ?? null,
      state: station.tag === null ? '空' : this._entryStateText(entry),
      remaining: entry?.remaining ?? 0,
      sources: station.refs.map(serializeRef),
    };
  }

  _serializeSquash(victim) {
    return {
      tag: fmtTag(victim.tag),
      tagNumber: victim.tag,
      index: victim.index,
      pc: victim.pc,
      text: victim.op.text,
      mnemonic: victim.op.mnemonic,
      dest: victim.dest,
      state: victim.state,
      stateText: victim.stateText,
      value: victim.value ?? null,
      trapArmed: Boolean(victim.trapArmed),
      reason: victim.reason,
    };
  }

  _report() {
    if (this.fault) {
      return {
        reported: true,
        status: 'reported',
        label: fmtTag(this.fault.tag),
        tag: fmtTag(this.fault.tag),
        index: this.fault.index,
        pc: this.fault.pc,
        cycle: this.fault.cycle,
        message: this.fault.message,
      };
    }
    return {
      reported: false,
      status: this._isProgramDone() ? 'none' : 'pending',
      label: null,
      tag: null,
      index: null,
      pc: null,
      cycle: null,
      message: this._isProgramDone() ? '程序结束，没有报告异常' : '尚无已提交异常',
    };
  }

  _makeSnapshot(kind = 'cycle') {
    this.maxRobOccupancy = Math.max(this.maxRobOccupancy, this.rob.length);
    this.maxStationUse = Math.max(this.maxStationUse, this.stations.filter((s) => s.tag !== null).length);
    const mapping = this._mappingStrings();
    return {
      kind,
      cycle: this.cycle,
      fetch: kind === 'setup' ? [] : this.cycleData.fetch,
      issue: kind === 'setup' ? [] : this.cycleData.issue,
      executeStart: kind === 'setup' ? [] : this.cycleData.executeStart,
      completions: kind === 'setup' ? [] : this.cycleData.completions,
      commits: kind === 'setup' ? [] : this.cycleData.commits,
      squashes: kind === 'setup' ? [] : this.cycleData.squashes,
      stalls: kind === 'setup' ? [] : this.cycleData.stalls,
      fetchRedirect: kind === 'setup' ? null : this.cycleData.fetchRedirect,
      events: [...this.cycleEvents],
      queue: this.decoded.map((d) => ({ index: d.index, pc: d.pc, text: d.text })),
      rob: this.rob.map((entry) => this._serializeEntry(entry)),
      stations: this.stations.map((s) => this._serializeStation(s)),
      rename: mapping,
      arch: { ...this.arch },
      traps: this.rob
        .filter((entry) => entry.op.mnemonic === 'TRAP')
        .map((entry) => ({
          tag: fmtTag(entry.tag),
          index: entry.index,
          pc: entry.pc,
          armed: Boolean(entry.trapArmed),
          stateText: this._entryStateText(entry),
          isHead: this.rob[0]?.tag === entry.tag,
        })),
      pc: this.fetchIndex >= this.program.length ? 'END' : this._pcLabel(this.fetchIndex),
      halted: this.halted,
      finished: this.isFinished(),
      trapReported: this.trapReported,
      report: this._report(),
      committedIndices: this.commitHistory.map((h) => h.index),
      committedTags: this.commitHistory.map((h) => fmtTag(h.tag)),
      commitCount: this.commitHistory.length,
      robOccupancy: this.rob.length,
      robCapacity: this.config.robSize,
      maxRobOccupancy: this.maxRobOccupancy,
      nextTag: fmtTag(this.nextTag),
      branchMispredicts: this.branchMispredicts,
      squashCount: this.squashCount,
      programSource: this.programSource,
      programLength: this.program.length,
      segmentCount: this.segments.length,
    };
  }

  _isProgramDone() {
    return (
      this.fetchIndex >= this.program.length &&
      this.decoded.length === 0 &&
      this.rob.length === 0
    );
  }

  isFinished() {
    return this.halted || this._isProgramDone();
  }

  /**
   * 运行一个周期，返回该周期快照；若已结束则返回 null。
   */
  step() {
    if (this.isFinished()) return null;
    this.cycle += 1;
    this._startCycleData();
    this._fetchStage();
    this._commitStage();
    if (!this.halted) this._executeStage();
    if (!this.halted) this._issueStage();
    this.maxRobOccupancy = Math.max(this.maxRobOccupancy, this.rob.length);
    this.maxStationUse = Math.max(this.maxStationUse, this.stations.filter((s) => s.tag !== null).length);
    const snapshot = this._makeSnapshot('cycle');
    this.timeline.push(snapshot);
    this.eventLog.push(...this.cycleEvents);
    this.lastCycle = snapshot;
    return snapshot;
  }

  runToEnd(maxCycles = 500) {
    this.didReachLimit = false;
    while (!this.isFinished()) {
      if (this.cycle >= maxCycles) {
        this.didReachLimit = true;
        break;
      }
      if (!this.step()) break;
    }
    return this.summary();
  }

  _fetchStage() {
    const room = this.config.fetchQueueSize - this.decoded.length;
    if (room <= 0) {
      if (this.fetchIndex < this.program.length) {
        this._recordStall('fetch', 'queue-full', '取指/译码队列已满，前端暂停取指');
      }
      return;
    }
    const width = this.config.issueWidth;
    for (let i = 0; i < width && i < room && this.fetchIndex < this.program.length; i += 1) {
      const inst = this.program[this.fetchIndex];
      this.decoded.push(inst);
      this.cycleData.fetch.push({ index: inst.index, pc: inst.pcLabel, text: inst.text });
      this.fetchIndex += 1;
    }
  }

  _commitStage() {
    let committedThisCycle = 0;
    while (committedThisCycle < this.config.commitWidth) {
      const head = this.rob[0];
      if (!head) break;
      if (head.state !== 'done') {
        const full = this.rob.length >= this.config.robSize;
        this._recordStall(
          'commit',
          full ? 'head-not-done-rob-full' : 'head-not-done',
          `队首 ${fmtTag(head.tag)}（${head.op.text}）尚未执行完成，按 ROB 顺序暂停提交${full ? '；ROB 已满' : ''}`,
        );
        break;
      }
      committedThisCycle += 1;
      this._commitEntry(head);
      if (this.halted) break;
    }
  }

  _commitEntry(head) {
    // 只有 done 的队首会进入这里；提交即从 ROB 弹出，并更新架构状态。
    this.rob.shift();
    const commitInfo = {
      tag: fmtTag(head.tag),
      tagNumber: head.tag,
      index: head.index,
      pc: head.pc,
      text: head.op.text,
      kind: 'normal',
      detail: '顺序提交',
      wrote: null,
    };
    this.cycleData.commits.push(commitInfo);
    this.commitHistory.push({
      tag: head.tag,
      index: head.index,
      pc: head.pc,
      text: head.op.text,
      mnemonic: head.op.mnemonic,
      value: head.value ?? null,
      issueCycle: head.issueCycle,
      startCycle: head.startCycle,
      doneCycle: head.doneCycle,
      cycle: this.cycle,
    });

    if (head.op.mnemonic === 'BRANCH') {
      const result = head.result;
      commitInfo.kind = 'branch';
      if (!result || result.exok === false) {
        commitInfo.detail = '分支目标无效，按异常处理';
        this._raiseFault(head, 'BRANCH 目标无效（解析期本应拦截）');
        return;
      }
      if (result.mispredict) {
        this.branchMispredicts += 1;
        commitInfo.kind = 'branch-mispredict';
        commitInfo.detail = `分支提交：实际跳转 ${result.targetLabel}，预测不跳转错误 → 回退并丢弃年轻指令`;
        this.cycleEvents.push({
          type: 'branch-redirect',
          tag: fmtTag(head.tag),
          detail: `分支 ${fmtTag(head.tag)} 成为队首提交：实际跳到 ${result.targetLabel}(#${result.targetIndex})，预测的后续路径错误`,
        });
        this._flushYounger('分支走错路径：丢弃所有年轻指令', {
          redirectIndex: result.targetIndex,
          redirectLabel: result.targetLabel,
        });
      } else {
        commitInfo.detail = '分支提交：预测不跳转与实际方向一致';
      }
      return;
    }

    if (head.op.mnemonic === 'TRAP') {
      commitInfo.kind = 'trap';
      commitInfo.detail = 'TRAP 到达 ROB 队首并提交：报告精确异常';
      this._raiseFault(head, 'TRAP 在 ROB 队首提交时报告精确异常');
      return;
    }

    if (head.dest) {
      const previousMapping = mappingText(this.trueRegs[head.dest]);
      this.arch[head.dest] = head.value;
      const currentMapping = this.trueRegs[head.dest];
      if (currentMapping.kind === 'rob' && currentMapping.tag === head.tag) {
        this.trueRegs[head.dest] = { kind: 'arch', reg: head.dest, value: head.value };
      } else {
        this.cycleEvents.push({
          type: 'rename-preserved',
          tag: fmtTag(head.tag),
          detail: `提交写回 ${head.dest}=${head.value}，但重命名表中 ${head.dest} 仍指向更年轻的 ${mappingText(currentMapping)}；旧结果不覆盖新映射`,
        });
      }
      commitInfo.wrote = { reg: head.dest, value: head.value };
      this.cycleEvents.push({
        type: 'commit-write',
        tag: fmtTag(head.tag),
        detail: `提交 ${fmtTag(head.tag)}：架构寄存器 ${head.dest}=${head.value} 生效（先前映射 ${previousMapping}）`,
      });
    }
  }

  _raiseFault(head, message) {
    const young = this.rob.slice();
    const committedBefore = this.commitHistory.slice(0, -1).map((h) => h.index);
    this.fault = {
      tag: head.tag,
      label: fmtTag(head.tag),
      index: head.index,
      pc: head.pc,
      text: head.op.text,
      cycle: this.cycle,
      message,
      committedBefore,
      squashedTags: young.map((entry) => fmtTag(entry.tag)),
    };
    this.trapReported = head.op.mnemonic === 'TRAP';
    this.cycleEvents.push({
      type: 'trap-reported',
      tag: fmtTag(head.tag),
      detail: `TRAP ${fmtTag(head.tag)} 已成为 ROB 队首并提交：报告精确异常；其后的 ${young.length} 条年轻投机指令全部丢弃`,
    });
    // 精确异常不让 PC 继续执行 TRAP 之后的指令：重定向到 TRAP 自身的地址，
    // 状态标记 halted，后续 step() 不再推进。这样 halted 快照的 PC 是“出错指令”而不是 +1。
    this._flushYounger('精确异常：TRAP 提交后清空其后全部投机指令', {
      redirectIndex: head.index,
      redirectLabel: head.pc,
      exception: true,
    });
    this.halted = true;
    this.fetchIndex = head.index;
    this.decoded = [];
    this.cycleEvents.push({
      type: 'halt',
      tag: fmtTag(head.tag),
      detail: `停机：PC 停在出错指令 ${head.pc}(#${head.index})，不再继续执行`,
    });
  }

  _flushYounger(reason, options = {}) {
    const victims = [];
    for (const entry of this.rob) {
      victims.push({
        tag: entry.tag,
        index: entry.index,
        pc: entry.pc,
        op: entry.op,
        dest: entry.dest,
        state: entry.state,
        stateText: this._entryStateText(entry),
        value: entry.value,
        trapArmed: entry.trapArmed,
        reason,
      });
    }
    const before = this._mappingStrings();
    // 释放所有保留站；错误路径上的指令一并消失。
    for (const station of this.stations) {
      station.tag = null;
      station.refs = [];
    }
    this.rob = [];
    this.decoded = [];
    if (victims.length) this.squashCount += victims.length;
    // 恢复重命名表：每个寄存器回到“最近一次已提交写者”的值。
    for (const reg of REGISTER_NAMES) {
      this.trueRegs[reg] = { kind: 'arch', reg, value: this.arch[reg] };
    }
    const after = this._mappingStrings();
    const changedMappings = [];
    for (const reg of REGISTER_NAMES) {
      if (before[reg] !== after[reg]) changedMappings.push(`${reg}: ${before[reg]} → ${after[reg]}`);
    }
    const squash = {
      reason,
      victims: victims.map((v) => this._serializeSquash(v)),
      redirect: options.redirectIndex === undefined ? null : {
        index: options.redirectIndex,
        label: options.redirectLabel ?? this._pcShort(options.redirectIndex),
      },
      exception: Boolean(options.exception),
      mappingChanges: changedMappings,
    };
    this.cycleData.squashes.push(squash);
    if (options.redirectIndex !== undefined) {
      this.fetchIndex = Math.min(options.redirectIndex, this.program.length);
      this.cycleData.fetchRedirect = { index: options.redirectIndex, label: this._pcShort(options.redirectIndex) };
    }
    for (const victim of victims) {
      if (victim.trapArmed) {
        this.cycleEvents.push({
          type: 'trap-discarded',
          tag: fmtTag(victim.tag),
          detail: `年轻 TRAP ${fmtTag(victim.tag)} 已执行完成并挂起异常，但尚未成为队首就被丢弃：该异常不报告`,
        });
      }
    }
    this.cycleEvents.push({
      type: 'flush',
      detail: `${reason}：丢弃 ${victims.length} 条（${victims.map((v) => fmtTag(v.tag)).join(' ') || '无'}）；重命名表恢复为已提交值${changedMappings.length ? `（${changedMappings.join('；')}）` : ''}`,
    });
  }

  _refreshRefs(entry) {
    for (const ref of entry.refs) {
      if (ref.kind !== 'rob' || ref.ready) continue;
      const producer = this._findRob(ref.tag);
      if (producer && producer.state === 'done' && producer.value !== undefined) {
        ref.ready = true;
        ref.value = producer.value;
      }
    }
  }

  _executeStage() {
    // 1) 启动所有操作数已就绪、且已经在保留站中的指令。
    for (const station of this.stations) {
      if (station.tag === null) continue;
      const entry = this._findRob(station.tag);
      if (!entry || entry.state !== 'pending') continue;
      this._refreshRefs(entry);
      if (entry.refs.every((ref) => ref.ready)) {
        entry.state = 'busy';
        entry.remaining = this.config.latencies[entry.op.mnemonic];
        entry.startCycle = this.cycle;
        this.cycleData.executeStart.push({
          tag: fmtTag(entry.tag),
          station: station.name,
          index: entry.index,
          pc: entry.pc,
          text: entry.op.text,
          latency: entry.remaining,
        });
      }
    }
    // 2) 推进执行，完成的指令在周期末写回并唤醒消费者。
    for (const entry of this.rob) {
      if (entry.state !== 'busy') continue;
      entry.remaining -= 1;
      if (entry.remaining <= 0) this._completeEntry(entry);
    }
  }

  _completeEntry(entry) {
    const station = this._stationFor(entry.tag);
    entry.state = 'done';
    entry.doneCycle = this.cycle;
    entry.remaining = 0;
    const completion = {
      tag: fmtTag(entry.tag),
      tagNumber: entry.tag,
      index: entry.index,
      pc: entry.pc,
      text: entry.op.text,
      station: station?.name ?? null,
      kind: 'value',
      value: null,
      reg: entry.dest,
      woken: [],
      detail: '',
      branch: null,
    };

    if (entry.op.mnemonic === 'TRAP') {
      entry.trapArmed = true;
      completion.kind = 'trap';
      completion.detail = 'TRAP 执行完成：异常挂起，等待成为 ROB 队首后提交报告';
      this.cycleEvents.push({
        type: 'trap-armed',
        tag: fmtTag(entry.tag),
        detail: `TRAP ${fmtTag(entry.tag)} 执行完成：异常只挂起，未报告；必须等它成为 ROB 队首并提交`,
      });
    } else if (entry.op.mnemonic === 'BRANCH') {
      const cond = entry.refs[0];
      const taken = Boolean(cond.value);
      const targetIndex = entry.op.target.index;
      const fallthrough = entry.index + 1;
      const correct = !taken || targetIndex === fallthrough;
      entry.result = {
        taken,
        targetIndex,
        targetLabel: entry.op.target.label ?? `#${targetIndex}`,
        fallthrough,
        prediction: '不跳转',
        correct,
        mispredict: taken && !correct,
        exok: targetIndex <= this.program.length,
      };
      completion.kind = 'branch';
      completion.branch = { ...entry.result };
      completion.detail = entry.result.mispredict
        ? `分支条件成立，实际跳到 ${entry.result.targetLabel}(#${targetIndex})；预测不跳转错误，等待成为队首后回退`
        : `分支判定完成：${taken ? '跳转' : '不跳转'}，与预测一致`;
    } else {
      let value;
      if (entry.op.mnemonic === 'MOVI') value = entry.op.imm;
      else if (entry.op.mnemonic === 'ADD') value = entry.refs[0].value + entry.refs[1].value;
      else if (entry.op.mnemonic === 'MUL') value = entry.refs[0].value * entry.refs[1].value;
      entry.value = value;
      completion.value = value;
      const woken = this._wakeConsumers(entry.tag, value);
      completion.woken = woken;
      completion.detail = woken.length
        ? `写回 ${fmtTag(entry.tag)}：${entry.dest}=${value}，按标签唤醒 ${woken.map((w) => `${w.station}.${w.operand}(等待${w.consumer})`).join('、')}`
        : `写回 ${fmtTag(entry.tag)}：${entry.dest}=${value}；没有标签相同的等待消费者被唤醒`;
      if (woken.length) this.cycleEvents.push({ type: 'wakeup', tag: fmtTag(entry.tag), detail: completion.detail });
    }

    if (station) {
      station.tag = null;
      station.refs = [];
    }
    this.cycleData.completions.push(completion);
  }

  _wakeConsumers(writerTag, value) {
    const woken = [];
    for (const station of this.stations) {
      if (station.tag === null) continue;
      for (const ref of station.refs) {
        if (ref.kind === 'rob' && ref.tag === writerTag && !ref.ready) {
          ref.ready = true;
          ref.value = value;
          woken.push({
            station: station.name,
            consumer: fmtTag(station.tag),
            operand: ref.name,
            tag: fmtTag(writerTag),
            value,
          });
        }
      }
    }
    return woken;
  }

  _resolveOperand(operand, name) {
    if (operand.kind === 'imm') return makeImmRef(name, operand.value);
    const mapping = this.trueRegs[operand.reg];
    if (mapping.kind === 'arch') {
      return { name, kind: 'arch', reg: operand.reg, ready: true, value: mapping.value, tag: null };
    }
    const producer = this._findRob(mapping.tag);
    if (!producer) {
      // 理论上映射到已提交写者时已经在提交时换回 arch；这里做防御性回退。
      return { name, kind: 'arch', reg: operand.reg, ready: true, value: this.arch[operand.reg], tag: null };
    }
    const ready = producer.state === 'done' && producer.value !== undefined;
    return {
      name,
      kind: 'rob',
      reg: operand.reg,
      tag: mapping.tag,
      ready,
      value: ready ? producer.value : null,
    };
  }

  _issueStage() {
    let issued = 0;
    while (issued < this.config.issueWidth) {
      if (this.decoded.length === 0) break;
      if (this.rob.length >= this.config.robSize) {
        this._recordStall('issue', 'rob-full', `ROB 已满 ${this.rob.length}/${this.config.robSize}，暂停发射`);
        break;
      }
      const freeStation = this.stations.find((s) => s.tag === null);
      if (!freeStation) {
        this._recordStall('issue', 'stations-full', `保留站 ${this.config.stationCount}/${this.config.stationCount} 全忙，暂停发射`);
        break;
      }
      const inst = this.decoded.shift();
      const tag = this.nextTag;
      this.nextTag += 1;
      const refNames = [];
      if (inst.mnemonic === 'ADD' || inst.mnemonic === 'MUL') refNames.push('srcA', 'srcB');
      else if (inst.mnemonic === 'BRANCH') refNames.push('cond');
      const refs = inst.operands.map((operand, i) => this._resolveOperand(operand, refNames[i] ?? `op${i}`));
      const previousMapping = inst.dest ? mappingText(this.trueRegs[inst.dest]) : null;
      const entry = {
        tag,
        index: inst.index,
        pc: inst.pcLabel,
        op: inst,
        dest: inst.dest,
        destMapping: inst.dest ? `${inst.dest}@${fmtTag(tag)}` : null,
        refs,
        state: 'pending',
        remaining: 0,
        issueCycle: this.cycle,
        startCycle: null,
        doneCycle: null,
        value: null,
        result: null,
        trapArmed: false,
      };
      this.rob.push(entry);
      freeStation.tag = tag;
      freeStation.refs = refs;
      if (inst.dest) this.trueRegs[inst.dest] = { kind: 'rob', tag, reg: inst.dest };
      this.cycleData.issue.push({
        tag: fmtTag(tag),
        tagNumber: tag,
        index: inst.index,
        pc: inst.pcLabel,
        text: inst.text,
        station: freeStation.name,
        renamed: inst.dest ? `${inst.dest}: ${previousMapping} → ${fmtTag(tag)}` : null,
        sources: refs.map(serializeRef),
      });
      if (inst.dest) {
        this.cycleEvents.push({
          type: 'rename',
          tag: fmtTag(tag),
          detail: `发射 ${inst.text} 到 ${freeStation.name}：重命名 ${inst.dest} ${previousMapping} → ${fmtTag(tag)}`,
        });
      } else {
        this.cycleEvents.push({
          type: 'issue',
          tag: fmtTag(tag),
          detail: `发射 ${inst.text} 到 ${freeStation.name}`,
        });
      }
      issued += 1;
    }
  }

  summary() {
    const armedDiscarded = [];
    for (const snap of this.timeline) {
      for (const squash of snap.squashes) {
        for (const victim of squash.victims) {
          if (victim.trapArmed) armedDiscarded.push({ tag: victim.tag, index: victim.index, pc: victim.pc, cycle: snap.cycle });
        }
      }
    }
    return {
      cycleCount: this.cycle,
      programLength: this.program.length,
      config: {
        issueWidth: this.config.issueWidth,
        commitWidth: this.config.commitWidth,
        robSize: this.config.robSize,
        stationCount: this.config.stationCount,
        fetchQueueSize: this.config.fetchQueueSize,
        latencies: { ...this.config.latencies },
        initialRegisters: { ...this.config.initialRegisters },
      },
      trapReported: this.trapReported,
      trapReport: this.fault ? this._report() : null,
      finalArch: { ...this.arch },
      finalRename: this._mappingStrings(),
      committedProgramIndices: this.commitHistory.map((h) => h.index),
      committedTags: this.commitHistory.map((h) => fmtTag(h.tag)),
      commitHistory: this.commitHistory.map((h) => ({ ...h })),
      maxRobOccupancy: this.maxRobOccupancy,
      maxStationUse: this.maxStationUse,
      robCapacity: this.config.robSize,
      squashedCount: this.squashCount,
      discardedArmedTraps: armedDiscarded,
      branchMispredicts: this.branchMispredicts,
      finished: this.isFinished(),
      cycleLimitReached: this.didReachLimit,
      traceDigest: digestTimeline(this.timeline),
    };
  }
}

function validateRecord(record) {
  const errors = [];
  if (!record || typeof record !== 'object') return ['记录必须是一个对象'];
  if (record.kind !== 'ooo-lab-record') errors.push('缺少 kind=ooo-lab-record');
  if (record.version !== 1) errors.push(`不支持的记录版本 ${record.version}`);
  if (!Array.isArray(record.program) && typeof record.program !== 'string') errors.push('program 必须是字符串或数组');
  if (!record.config || typeof record.config !== 'object') errors.push('缺少 config');
  if (!Array.isArray(record.timeline)) errors.push('缺少 timeline 周期快照');
  if (typeof record.traceDigest !== 'string') errors.push('缺少 traceDigest');
  if (record.segments !== undefined && !Array.isArray(record.segments)) errors.push('segments 必须是数组');
  return errors;
}

function exportRecord(machine, meta = {}) {
  const summary = machine.summary();
  return {
    kind: 'ooo-lab-record',
    version: 1,
    title: meta.title ?? '',
    note: meta.note ?? '',
    savedAtCycle: machine.cycle,
    program: machine.programSource,
    segments: machine.segments.map((seg) => ({
      atCycle: seg.atCycle,
      source: seg.source,
      keepArchitecturalState: seg.keepArch !== false,
      reason: seg.reason ?? '',
    })),
    config: summary.config,
    summary,
    cycleCount: machine.cycle,
    traceDigest: digestTimeline(machine.timeline),
    timeline: machine.timeline,
  };
}

/**
 * 按记录重新执行。记录里保存了换段（暂停后改程序）的时刻与内容，重跑时在
 * 相同周期应用相同的换段动作，再逐周期与保存的时间线比对。
 * options.step：可选回调，便于界面逐帧播放重跑过程。
 */
function replayRecord(record, options = {}) {
  const errors = validateRecord(record);
  if (errors.length) return { ok: false, errors };
  const segments = record.segments?.length
    ? record.segments
    : [{ atCycle: 0, source: record.program, keepArchitecturalState: true, reason: '' }];
  const targetCycle = Number.isInteger(record.savedAtCycle) ? record.savedAtCycle : null;
  let machine;
  try {
    machine = new Machine(segments[0].source, record.config);
    let segmentIndex = 1;
    const applyReplacements = () => {
      while (segmentIndex < segments.length && segments[segmentIndex].atCycle <= machine.cycle) {
        const seg = segments[segmentIndex];
        machine.replaceProgram(seg.source, seg.reason || `第 ${segmentIndex + 1} 段程序`, {
          keepArchitecturalState: seg.keepArchitecturalState !== false,
        });
        segmentIndex += 1;
      }
    };
    while (!machine.isFinished()) {
      if (targetCycle !== null && machine.cycle >= targetCycle) break;
      const snapshot = machine.step();
      if (!snapshot) break;
      applyReplacements();
      if (options.step) options.step(snapshot);
      if (machine.cycle >= 5000) break;
    }
    applyReplacements();
  } catch (error) {
    return { ok: false, errors: [error.message] };
  }
  const digest = digestTimeline(machine.timeline);
  const saved = Array.isArray(record.timeline) ? record.timeline : [];
  const savedDigest = digestTimeline(saved);
  const firstDifference = (() => {
    const limit = Math.min(saved.length, machine.timeline.length);
    for (let i = 0; i < limit; i += 1) {
      if (JSON.stringify(saved[i]) !== JSON.stringify(machine.timeline[i])) {
        return { index: i, cycle: saved[i]?.cycle ?? null, saved: saved[i], replayed: machine.timeline[i] };
      }
    }
    if (saved.length !== machine.timeline.length) {
      return {
        index: Math.min(saved.length, machine.timeline.length),
        cycle: null,
        savedLength: saved.length,
        replayedLength: machine.timeline.length,
      };
    }
    return null;
  })();
  return {
    ok: true,
    machine,
    digest,
    expectedDigest: record.traceDigest,
    savedDigest,
    savedDigestValid: savedDigest === record.traceDigest,
    identical: firstDifference === null && savedDigest === record.traceDigest,
    cycleDiff: machine.timeline.length - saved.length,
    firstDifference,
    savedSummary: record.summary ?? null,
    cycleCount: machine.cycle,
    targetCycle,
  };
}


export {
  REGISTER_NAMES,
  DEFAULT_CONFIG,
  normalizeConfig,
  parseProgram,
  Machine,
  digestTimeline,
  exportRecord,
  replayRecord,
  validateRecord,
};
