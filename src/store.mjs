// 本地工作台状态：内容标签、纸张模板/纸张实例、内容批次、打印实例谱系、打印记录、校准配置。
// 仅使用 Node 内置模块；JSON 文件原子替换写入，单用户本地工具，所有变更方法在事件循环内同步完成。

import { existsSync, mkdirSync, readFileSync, renameSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { randomUUID } from 'node:crypto';
import { normalizeUsedSlots, slotCount, validateCalibration } from './core.mjs';

const REPO_ROOT = dirname(dirname(fileURLToPath(import.meta.url)));
export const DEFAULT_FIXTURE = join(REPO_ROOT, 'fixtures', 'labels.json');
export const DEFAULT_DATA_FILE = join(REPO_ROOT, 'data', 'workbench.json');

export class DomainError extends Error {
  constructor(status, code, message, extra = {}) {
    super(message);
    this.name = 'DomainError';
    this.status = status;
    this.code = code;
    this.extra = extra;
  }
}

const nowIso = () => new Date().toISOString();
const shortId = (prefix) => `${prefix}-${randomUUID().replaceAll('-', '').slice(0, 10)}`;

function templateFromSheet(sheet) {
  return {
    id: sheet.id,
    width: sheet.width,
    height: sheet.height,
    rows: sheet.rows,
    cols: sheet.cols,
    originX: sheet.originX,
    originY: sheet.originY,
    slotWidth: sheet.slotWidth,
    slotHeight: sheet.slotHeight,
    gapX: sheet.gapX,
    gapY: sheet.gapY,
  };
}

export class WorkbenchStore {
  constructor({ dataFile = DEFAULT_DATA_FILE, fixtureFile = DEFAULT_FIXTURE } = {}) {
    this.dataFile = dataFile;
    this.fixtureFile = fixtureFile;
    this.state = this.#load();
  }

  #load() {
    if (existsSync(this.dataFile)) {
      try {
        const parsed = JSON.parse(readFileSync(this.dataFile, 'utf8'));
        if (parsed && parsed.version === 1 && parsed.sheets && parsed.labels) return parsed;
      } catch {
        // 损坏的状态文件不应阻止启动：备份后重新播种。
        const backup = `${this.dataFile}.corrupt-${Date.now()}`;
        try { writeFileSync(backup, readFileSync(this.dataFile)); } catch { /* ignore */ }
      }
    }
    return this.#seed();
  }

  #seed() {
    const fx = JSON.parse(readFileSync(this.fixtureFile, 'utf8'));
    const tpl = templateFromSheet(fx.sheet);
    const sheet = {
      ...tpl,
      templateId: tpl.id,
      usedSlots: normalizeUsedSlots(fx.sheet.usedSlots),
      note: 'fixture 初始纸张（含已撕掉槽位）',
      createdAt: nowIso(),
      seeded: true,
    };
    // 播种时用 fixture 自带校准解一次，得到“上次有效配置”。
    const seededCal = validateCalibration({
      sheet: tpl,
      calibration: fx.calibration,
      printable: fx.printable,
    });
    if (!seededCal.ok) throw new Error(`fixture 校准无效，无法播种: ${seededCal.errors.map((e) => e.code).join(',')}`);

    const state = {
      version: 1,
      createdAt: nowIso(),
      printable: fx.printable || { x: 0, y: 0, width: tpl.width, height: tpl.height },
      templates: { [tpl.id]: tpl },
      labels: Object.fromEntries((fx.labels || []).map((l) => [l.id, { id: l.id, text: l.text, origin: 'fixture' }])),
      sheets: { [sheet.id]: sheet },
      calibrations: {
        [tpl.id]: {
          templateId: tpl.id,
          status: 'valid',
          source: 'fixture',
          logical: fx.calibration.logical.map((p) => [...p]),
          measured: fx.calibration.measured.map((p) => [...p]),
          matrix: seededCal.matrix,
          updatedAt: nowIso(),
        },
      },
      batches: {},
      instances: {},
      records: [],
      confirmTokens: {},
    };
    this.#persist(state);
    return state;
  }

  #persist(state = this.state) {
    mkdirSync(dirname(this.dataFile), { recursive: true });
    const tmp = `${this.dataFile}.tmp-${process.pid}`;
    writeFileSync(tmp, JSON.stringify(state, null, 2), 'utf8');
    renameSync(tmp, this.dataFile);
  }

  save() { this.#persist(); }

  snapshot() { return structuredClone(this.state); }

  requireSheet(sheetId) {
    const sheet = this.state.sheets[sheetId];
    if (!sheet) throw new DomainError(404, 'SHEET_NOT_FOUND', `纸张实例不存在: ${sheetId}`);
    return sheet;
  }

  requireTemplate(templateId) {
    const tpl = this.state.templates[templateId];
    if (!tpl) throw new DomainError(404, 'TEMPLATE_NOT_FOUND', `纸张模板不存在: ${templateId}`);
    return tpl;
  }

  // ---- 纸张实例（同模板可有多张，usedSlots 各自独立） ----
  addSheet({ templateId, note } = {}) {
    const tpl = this.requireTemplate(templateId || Object.keys(this.state.templates)[0]);
    const sheet = {
      ...tpl,
      id: shortId('sheet'),
      templateId: tpl.id,
      usedSlots: [], // 新纸没有任何已撕/已用槽位
      note: note || `同模板新纸张 ${new Date().toLocaleString('zh-CN')}`,
      createdAt: nowIso(),
      seeded: false,
    };
    this.state.sheets[sheet.id] = sheet;
    this.save();
    return sheet;
  }

  setSlotUsed(sheetId, slotIndex, used) {
    const sheet = this.requireSheet(sheetId);
    const idx = Number(slotIndex);
    const total = slotCount(sheet);
    if (!Number.isInteger(idx) || idx < 0 || idx >= total) {
      throw new DomainError(400, 'SLOT_OUT_OF_RANGE', `槽位编号必须在 0..${total - 1} 之间`);
    }
    const set = new Set(sheet.usedSlots);
    if (used) set.add(idx); else set.delete(idx);
    sheet.usedSlots = normalizeUsedSlots([...set]);
    sheet.updatedAt = nowIso();
    this.save();
    return sheet;
  }

  // ---- 校准（按模板保存“上次有效配置”；失败不动旧配置） ----
  submitCalibrationForSheet(sheetId, { logical, measured }) {
    const sheet = this.requireSheet(sheetId);
    return this.submitCalibration(sheet.templateId, { logical, measured });
  }

  submitCalibration(templateId, { logical, measured }) {
    const tpl = this.requireTemplate(templateId);
    const result = validateCalibration({ sheet: tpl, calibration: { logical, measured }, printable: this.state.printable });
    if (!result.ok) {
      // 明确拒绝：保留上一次有效配置（state.calibrations 不写入）。
      throw new DomainError(422, 'CALIBRATION_REJECTED', result.errors[0]?.message || '校准被拒绝', {
        ok: false,
        errors: result.errors,
        exceededSlots: result.exceededSlots,
        lastValid: this.state.calibrations[templateId] ? { matrix: this.state.calibrations[templateId].matrix } : null,
      });
    }
    const config = {
      templateId,
      status: 'valid',
      source: 'manual',
      logical: logical.map((p) => [Number(p[0]), Number(p[1])]),
      measured: measured.map((p) => [Number(p[0]), Number(p[1])]),
      matrix: result.matrix,
      determinant: result.determinant,
      updatedAt: nowIso(),
    };
    this.state.calibrations[templateId] = config;
    this.save();
    return config;
  }

  matrixForSheet(sheet) {
    const cal = this.state.calibrations[sheet.templateId];
    return cal?.matrix || [1, 0, 0, 1, 0, 0];
  }

  // 某张纸上所有尚未完成打印的实例占用的槽位（跨草稿批次，防止撞槽）。
  #pendingOccupancy(sheetId, excludeBatchId = null) {
    const occupied = new Map(); // slotIndex -> instanceId
    for (const inst of Object.values(this.state.instances)) {
      if (inst.sheetId !== sheetId) continue;
      if (inst.status === 'printed' || inst.status === 'removed') continue;
      if (excludeBatchId && inst.batchId === excludeBatchId) continue;
      occupied.set(inst.slotIndex, inst.id);
    }
    return occupied;
  }

  // ---- 内容批次 ----
  createBatch(sheetId, { kind = 'normal', originPrintInstanceId = null } = {}) {
    const sheet = this.requireSheet(sheetId);
    // 同一张纸的普通排版默认复用唯一的开放普通草稿，保证刷新后可继续未确认排版；
    // 重印批次有独立谱系，不参与复用。
    if (kind === 'normal') {
      const open = Object.values(this.state.batches).find(
        (b) => b.sheetId === sheet.id && b.status === 'draft' && (b.kind || 'normal') === 'normal'
      );
      if (open) return { batch: open, reused: true };
    }
    const batch = {
      id: shortId('batch'),
      sheetId: sheet.id,
      templateId: sheet.templateId,
      status: 'draft', // draft -> confirmed
      kind, // normal | reprint
      originPrintInstanceId, // 重印批次关联的原 printInstanceId
      assignments: [], // [{ labelId, slotIndex, instanceId }]
      createdAt: nowIso(),
      updatedAt: nowIso(),
      confirmedAt: null,
    };
    this.state.batches[batch.id] = batch;
    this.save();
    return { batch, reused: false };
  }

  // 保存草稿排版：对账 printInstanceId（未打印实例可换槽位且 id 稳定）。
  saveLayout(batchId, assignments) {
    const batch = this.state.batches[batchId];
    if (!batch) throw new DomainError(404, 'BATCH_NOT_FOUND', `批次不存在: ${batchId}`);
    if (batch.status !== 'draft') {
      throw new DomainError(409, 'BATCH_CONFIRMED_LOCKED', '该批次已确认完成打印，实例内容与槽位不能原地修改；如需再印请使用重印');
    }
    if (!Array.isArray(assignments)) throw new DomainError(400, 'BAD_REQUEST', 'assignments 必须是数组');

    const sheet = this.requireSheet(batch.sheetId);
    const total = slotCount(sheet);
    const used = new Set(sheet.usedSlots);
    const otherOccupancy = this.#pendingOccupancy(sheet.id, batch.id);

    const desired = [];
    const seenSlots = new Set();
    for (const raw of assignments) {
      const labelId = raw?.labelId;
      const slotIndex = Number(raw?.slotIndex);
      if (!this.state.labels[labelId]) {
        throw new DomainError(400, 'LABEL_NOT_FOUND', `内容标签不存在: ${labelId}`);
      }
      if (!Number.isInteger(slotIndex) || slotIndex < 0 || slotIndex >= total) {
        throw new DomainError(400, 'SLOT_OUT_OF_RANGE', `标签 ${labelId} 的槽位 ${raw?.slotIndex} 超出 0..${total - 1}`);
      }
      if (used.has(slotIndex)) {
        throw new DomainError(422, 'SLOT_MASKED', `槽位 ${slotIndex} 已撕掉/已用（纸张 ${sheet.id} 的 usedSlots），不能排版到这里`, { slotIndex });
      }
      if (seenSlots.has(slotIndex)) {
        throw new DomainError(422, 'SLOT_DUPLICATE', `槽位 ${slotIndex} 在本次排版中被重复选择`, { slotIndex });
      }
      const occupant = otherOccupancy.get(slotIndex);
      if (occupant) {
        throw new DomainError(422, 'SLOT_OCCUPIED', `槽位 ${slotIndex} 正被另一未确认排版实例 ${occupant} 占用`, { slotIndex, occupant });
      }
      seenSlots.add(slotIndex);
      desired.push({ labelId, slotIndex });
    }

    // 对账：本批次现有活动实例按 labelId 索引。
    const existingByLabel = new Map();
    for (const inst of Object.values(this.state.instances)) {
      if (inst.batchId === batch.id && inst.status !== 'removed') {
        existingByLabel.set(inst.labelId, inst);
      }
    }

    const nextAssignments = [];
    const keepInstanceIds = new Set();
    for (const d of desired) {
      const existing = existingByLabel.get(d.labelId);
      let inst;
      if (existing) {
        // 尚未完成打印：允许换槽位，printInstanceId 保持不变。
        existing.slotIndex = d.slotIndex;
        existing.updatedAt = nowIso();
        inst = existing;
      } else {
        inst = {
          id: shortId('pi'),
          labelId: d.labelId, // 稳定样品 labelId，重印也不变
          sheetId: sheet.id,
          batchId: batch.id,
          slotIndex: d.slotIndex,
          status: 'pending', // pending -> printed
          lineage: {
            kind: batch.kind === 'reprint' ? 'reprint' : 'original',
            rootLabelId: d.labelId,
            reprintOf: batch.originPrintInstanceId || null,
            originPrintInstanceId: batch.originPrintInstanceId || null,
            generation: batch.kind === 'reprint'
              ? ((this.state.instances[batch.originPrintInstanceId]?.lineage?.generation ?? 0) + 1)
              : 0,
          },
          createdAt: nowIso(),
          updatedAt: nowIso(),
          confirmedAt: null,
        };
        this.state.instances[inst.id] = inst;
      }
      keepInstanceIds.add(inst.id);
      nextAssignments.push({ labelId: d.labelId, slotIndex: d.slotIndex, instanceId: inst.id });
    }

    // 被移出本次排版的标签：删除其未完成实例（尚未产生打印记录，不影响谱系）。
    for (const inst of existingByLabel.values()) {
      if (!keepInstanceIds.has(inst.id)) {
        delete this.state.instances[inst.id];
      }
    }

    batch.assignments = nextAssignments;
    batch.updatedAt = nowIso();
    this.save();
    return this.batchView(batch);
  }

  // 显式用户确认“已经印到这张纸”——唯一把实例记为完成、写打印记录、消耗槽位的入口。
  // 幂等：批次已确认或相同 clientConfirmId 重发，都返回同一结果且不重复消耗槽位。
  confirmBatch(batchId, clientConfirmId = null) {
    const batch = this.state.batches[batchId];
    if (!batch) throw new DomainError(404, 'BATCH_NOT_FOUND', `批次不存在: ${batchId}`);

    if (clientConfirmId && this.state.confirmTokens[clientConfirmId]) {
      const token = this.state.confirmTokens[clientConfirmId];
      if (token.batchId !== batchId) {
        throw new DomainError(409, 'CONFIRM_TOKEN_MISMATCH', '确认令牌属于另一个批次');
      }
      return { ...token.result, idempotent: true, tokenReplay: true };
    }

    if (batch.status === 'confirmed') {
      const records = this.state.records.filter((r) => r.batchId === batch.id);
      return {
        batch: structuredClone(batch),
        records: structuredClone(records),
        sheet: this.requireSheet(batch.sheetId),
        alreadyConfirmed: true,
        idempotent: true,
      };
    }

    const activeInstances = batch.assignments
      .map((a) => this.state.instances[a.instanceId])
      .filter((i) => i && i.status === 'pending');
    if (activeInstances.length === 0) {
      throw new DomainError(400, 'EMPTY_BATCH', '批次没有可确认的排版标签');
    }

    const sheet = this.requireSheet(batch.sheetId);
    const consumed = [];
    const newRecords = [];
    const confirmedAt = nowIso();

    for (const inst of activeInstances) {
      inst.status = 'printed';
      inst.confirmedAt = confirmedAt;
      inst.updatedAt = confirmedAt;
      if (!sheet.usedSlots.includes(inst.slotIndex)) {
        sheet.usedSlots.push(inst.slotIndex);
        consumed.push(inst.slotIndex);
      }
      const record = {
        id: shortId('rec'),
        batchId: batch.id,
        sheetId: sheet.id,
        printInstanceId: inst.id,
        labelId: inst.labelId, // 重印仍关联同一稳定 labelId，不算新样品
        slotIndex: inst.slotIndex,
        lineage: { ...inst.lineage },
        confirmedAt,
      };
      this.state.records.push(record);
      newRecords.push(record);
    }

    sheet.usedSlots = normalizeUsedSlots(sheet.usedSlots);
    sheet.updatedAt = confirmedAt;
    batch.status = 'confirmed';
    batch.confirmedAt = confirmedAt;
    batch.updatedAt = confirmedAt;

    const result = {
      batch: structuredClone(batch),
      records: structuredClone(newRecords),
      sheet: structuredClone(sheet),
      consumedSlots: sheet.usedSlots.filter((s) => consumed.includes(s)),
      alreadyConfirmed: false,
      idempotent: false,
    };
    if (clientConfirmId) {
      this.state.confirmTokens[clientConfirmId] = { batchId: batch.id, at: confirmedAt, result: structuredClone(result) };
    }
    this.save();
    return result;
  }

  // 重印：关联原 labelId 与原 printInstanceId，新建批次 + 新打印实例 + 新空槽；
  // 不修改原实例、不清除原纸 usedSlots（新槽位在确认时才消耗）。
  createReprint({ originPrintInstanceId, sheetId = null, slotIndex = null } = {}) {
    const origin = this.state.instances[originPrintInstanceId];
    if (!origin) throw new DomainError(404, 'ORIGIN_INSTANCE_NOT_FOUND', `原打印实例不存在: ${originPrintInstanceId}`);
    if (origin.status !== 'printed') {
      throw new DomainError(409, 'ORIGIN_NOT_PRINTED', '只有已经确认完成打印的实例才能发起重印；未确认排版请直接换槽位');
    }
    const targetSheet = this.requireSheet(sheetId || origin.sheetId);
    const total = slotCount(targetSheet);
    const used = new Set(targetSheet.usedSlots);
    const occupied = this.#pendingOccupancy(targetSheet.id);

    let slot;
    if (slotIndex !== null && slotIndex !== undefined) {
      slot = Number(slotIndex);
      if (!Number.isInteger(slot) || slot < 0 || slot >= total) {
        throw new DomainError(400, 'SLOT_OUT_OF_RANGE', `重印槽位 ${slotIndex} 超出 0..${total - 1}`);
      }
      if (used.has(slot)) throw new DomainError(422, 'SLOT_MASKED', `重印目标槽位 ${slot} 已在纸张 ${targetSheet.id} 的 usedSlots 中`);
      if (occupied.has(slot)) throw new DomainError(422, 'SLOT_OCCUPIED', `重印目标槽位 ${slot} 已被未确认排版占用`);
    } else {
      slot = 0;
      while (slot < total && (used.has(slot) || occupied.has(slot))) slot++;
      if (slot >= total) throw new DomainError(422, 'NO_FREE_SLOT', `纸张 ${targetSheet.id} 没有空槽可用于重印`);
    }

    const { batch } = this.createBatch(targetSheet.id, { kind: 'reprint', originPrintInstanceId: origin.id });
    // createBatch 对 reprint 总是新建；但保险起见若返回了复用的普通草稿则改为直接挂载。
    const inst = {
      id: shortId('pi'),
      labelId: origin.labelId,
      sheetId: targetSheet.id,
      batchId: batch.id,
      slotIndex: slot,
      status: 'pending',
      lineage: {
        kind: 'reprint',
        rootLabelId: origin.labelId,
        reprintOf: origin.id,
        originPrintInstanceId: origin.id,
        generation: (origin.lineage?.generation ?? 0) + 1,
        originSheetId: origin.sheetId,
        originSlotIndex: origin.slotIndex,
      },
      createdAt: nowIso(),
      updatedAt: nowIso(),
      confirmedAt: null,
    };
    this.state.instances[inst.id] = inst;
    batch.assignments = [{ labelId: inst.labelId, slotIndex: inst.slotIndex, instanceId: inst.id }];
    batch.updatedAt = nowIso();
    this.save();
    return { batch: structuredClone(batch), view: this.batchView(batch), instance: structuredClone(inst), origin: structuredClone(origin) };
  }

  batchView(batch) {
    const instances = batch.assignments
      .map((a) => this.state.instances[a.instanceId])
      .filter(Boolean)
      .map((i) => structuredClone(i));
    const sheet = this.state.sheets[batch.sheetId];
    const matrix = this.matrixForSheet(sheet);
    const items = batch.assignments.map((a) => ({
      labelId: a.labelId,
      text: this.state.labels[a.labelId]?.text ?? a.labelId,
      slotIndex: a.slotIndex,
      instanceId: a.instanceId,
    }));
    return {
      batch: structuredClone(batch),
      instances,
      items,
      sheet: structuredClone(sheet),
      matrix,
    };
  }

  printDocData(batchId) {
    const view = this.batchView(this.state.batches[batchId]);
    if (!view) throw new DomainError(404, 'BATCH_NOT_FOUND', `批次不存在: ${batchId}`);
    return view;
  }

  // 标签谱系视图：按稳定 labelId 聚合所有打印实例/记录。
  labelHistory(labelId) {
    if (!this.state.labels[labelId]) throw new DomainError(404, 'LABEL_NOT_FOUND', `标签不存在: ${labelId}`);
    const instances = Object.values(this.state.instances)
      .filter((i) => i.labelId === labelId)
      .sort((a, b) => a.createdAt.localeCompare(b.createdAt));
    return { label: this.state.labels[labelId], instances: structuredClone(instances) };
  }
}
