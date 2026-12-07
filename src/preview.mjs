/**
 * 预览侧状态机（浏览器与测试共用）。
 *
 * 一次装配尝试只会整体替换或整体保留上一次成功结果：
 * - 成功：用新结果替换旧结果，记录其源稿版本；
 * - 失败：保留旧结果与其源稿版本，另记失败尝试的版本与错误。
 * 这样绝不会把新源稿的段落拼进旧预览。
 */

import {canPreviewAssembly} from './core.mjs';

export const PREVIEW_STATUS = Object.freeze({
  IDLE: 'idle',
  STALE: 'stale',
  OK: 'ok',
  WARN: 'warn',
  FAILED: 'failed',
});

export const EXPORT_BLOCK_REASON = Object.freeze({
  NONE: 'none',
  NO_SUCCESSFUL_PREVIEW: 'NO_SUCCESSFUL_PREVIEW',
  STALE: 'STALE',
  VERSION_MISMATCH: 'VERSION_MISMATCH',
  ASSEMBLY_FAILED: 'ASSEMBLY_FAILED',
  UNRESOLVED_REFERENCES: 'UNRESOLVED_REFERENCES',
});

export function createPreviewSide(variantIndex = 0) {
  return {
    variantIndex,
    status: PREVIEW_STATUS.IDLE,
    result: null,
    /** 当前展示的结果来自哪个源稿版本。 */
    resultVersion: null,
    /** 最近一次装配尝试的版本（成功或失败）。 */
    attemptedVersion: null,
    failure: null,
    stale: false,
  };
}

export function evaluatePreviewStatus(result) {
  if (!canPreviewAssembly(result)) return PREVIEW_STATUS.FAILED;
  const hasUnresolved = result.references.some((reference) => reference.resolvedTarget === null);
  return hasUnresolved ? PREVIEW_STATUS.WARN : PREVIEW_STATUS.OK;
}

/**
 * 应用一次装配尝试。失败时 result/resultVersion 保持原值。
 */
export function applyPreviewAttempt(side, {variantIndex, result, sourceVersion}) {
  const base = {
    ...side,
    variantIndex: variantIndex === undefined ? side.variantIndex : variantIndex,
    stale: false,
  };
  const status = evaluatePreviewStatus(result);

  if (status === PREVIEW_STATUS.FAILED) {
    return {
      ...base,
      status: PREVIEW_STATUS.FAILED,
      attemptedVersion: sourceVersion,
      failure: {
        sourceVersion,
        errors: result.errors || [],
        at: Date.now(),
      },
      // 关键：保留旧结果，绝不合并。
      result: side.result,
      resultVersion: side.resultVersion,
    };
  }

  return {
    ...base,
    status,
    result,
    resultVersion: sourceVersion,
    attemptedVersion: sourceVersion,
    failure: null,
  };
}

/**
 * 源稿或选项被编辑后调用：保留旧内容，但标记为待重新装配。
 */
export function markPreviewStale(side) {
  if (!side || side.status === PREVIEW_STATUS.IDLE) {
    return side ? {...side, stale: true} : side;
  }
  const nextStatus =
    side.status === PREVIEW_STATUS.OK || side.status === PREVIEW_STATUS.WARN
      ? PREVIEW_STATUS.STALE
      : side.status;
  return {...side, status: nextStatus, stale: true};
}

export function previewHasResult(side) {
  return Boolean(side && side.result);
}

export function exportBlocker(side, currentSourceVersion) {
  if (!side || !side.result) return EXPORT_BLOCK_REASON.NO_SUCCESSFUL_PREVIEW;
  if (side.stale) return EXPORT_BLOCK_REASON.STALE;
  if (side.status === PREVIEW_STATUS.STALE) return EXPORT_BLOCK_REASON.STALE;
  if (side.status === PREVIEW_STATUS.FAILED) {
    // 保留的旧预览自身成功，但版本已不是当前源稿 → 版本不符。
    return side.resultVersion !== currentSourceVersion
      ? EXPORT_BLOCK_REASON.VERSION_MISMATCH
      : EXPORT_BLOCK_REASON.ASSEMBLY_FAILED;
  }
  if (side.resultVersion !== currentSourceVersion) {
    return EXPORT_BLOCK_REASON.VERSION_MISMATCH;
  }
  if (!canPreviewAssembly(side.result)) return EXPORT_BLOCK_REASON.ASSEMBLY_FAILED;
  if (side.result.references.some((reference) => reference.resolvedTarget === null)) {
    return EXPORT_BLOCK_REASON.UNRESOLVED_REFERENCES;
  }
  if (side.status !== PREVIEW_STATUS.OK && side.status !== PREVIEW_STATUS.WARN) {
    return EXPORT_BLOCK_REASON.NO_SUCCESSFUL_PREVIEW;
  }
  return EXPORT_BLOCK_REASON.NONE;
}

export function canExportPreview(side, currentSourceVersion) {
  return exportBlocker(side, currentSourceVersion) === EXPORT_BLOCK_REASON.NONE;
}

/**
 * 反查：哪些引用指向该章。
 * - resolved：解析到该章的引用（含经 fallback 进来的）；
 * - direct：直接声明 target 为该章、但最终解析到别处的引用。
 */
export function findBackReferences(result, chapterId) {
  if (!result) return {resolved: [], direct: []};
  const resolved = result.references.filter(
    (reference) => reference.resolvedTarget === chapterId
  );
  const direct = result.references.filter(
    (reference) =>
      reference.target === chapterId && reference.resolvedTarget !== chapterId
  );
  return {resolved, direct};
}
