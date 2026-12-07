/**
 * 浏览器端双预览与引用导航状态。
 *
 * 每个预览侧独立维护“上一次成功结果 + 其源稿版本”。
 * 任何一侧重新装配失败都只影响该侧状态，另一侧不受影响。
 */

import {
  createPreviewSide,
  applyPreviewAttempt,
  markPreviewStale,
  previewHasResult,
  exportBlocker,
  findBackReferences,
  PREVIEW_STATUS,
  EXPORT_BLOCK_REASON,
} from '../src/preview.mjs';

export const SIDE_LABELS = ['A', 'B'];

export function createWorkbenchState(sourceVersion = 1) {
  return {
    sourceVersion,
    sides: [createPreviewSide(0), createPreviewSide(1)],
    selectedChapterId: null,
    selectedSide: 0,
  };
}

export function markAllStale(state) {
  return {
    ...state,
    sides: state.sides.map((side) => markPreviewStale(side)),
  };
}

export function applyAssembly(state, sideIndex, attempt) {
  return {
    ...state,
    sides: state.sides.map((side, index) =>
      index === sideIndex ? applyPreviewAttempt(side, attempt) : side
    ),
  };
}

export function sideSummary(side) {
  if (!previewHasResult(side)) {
    switch (side.status) {
      case PREVIEW_STATUS.FAILED:
        return `装配失败（源稿 v${side.failure ? side.failure.sourceVersion : '?'}），尚无可用预览`;
      default:
        return '尚未装配';
    }
  }
  const versionTag = `源稿 v${side.resultVersion}`;
  if (side.status === PREVIEW_STATUS.STALE) {
    return `待重新装配 · 当前显示 ${versionTag} 的上一次成功预览`;
  }
  if (side.status === PREVIEW_STATUS.FAILED) {
    return `重新装配失败（尝试版本 v${side.failure ? side.failure.sourceVersion : '?'}）· 仍显示 ${versionTag} 的上一次成功预览`;
  }
  const unresolved = side.result.references.filter(
    (reference) => reference.resolvedTarget === null
  ).length;
  if (unresolved > 0) {
    return `已装配 · ${versionTag} · ${unresolved} 处未解析引用（不能导出）`;
  }
  return `已装配 · ${versionTag}`;
}

export function exportSideBlock(state, sideIndex) {
  const side = state.sides[sideIndex];
  const blocker = exportBlocker(side, state.sourceVersion);
  return {
    blocker,
    allowed: blocker === EXPORT_BLOCK_REASON.NONE,
    message: exportBlockerMessage(blocker, side),
  };
}

export function exportBlockerMessage(blocker, side) {
  switch (blocker) {
    case EXPORT_BLOCK_REASON.NO_SUCCESSFUL_PREVIEW:
      return '该侧没有成功预览，不能导出。';
    case EXPORT_BLOCK_REASON.STALE:
      return '源稿已修改，请先重新装配该侧。';
    case EXPORT_BLOCK_REASON.VERSION_MISMATCH:
      return side && side.resultVersion !== null
        ? `预览来自源稿 v${side.resultVersion}，不是当前源稿版本。请重新装配。`
        : '预览版本与当前源稿不一致。请重新装配。';
    case EXPORT_BLOCK_REASON.ASSEMBLY_FAILED:
      return '该侧装配失败且无对应当前源稿的成功结果，不能导出。';
    case EXPORT_BLOCK_REASON.UNRESOLVED_REFERENCES:
      return '存在未解析引用，导出已阻止。请查看各侧错误列表中的隐藏条件说明。';
    default:
      return null;
  }
}

/**
 * 反查：返回某侧结果中指向某章的引用，含“直接声明但被 fallback 解析到别处”的记录。
 */
export function backReferencesFor(state, sideIndex, chapterId) {
  const side = state.sides[sideIndex];
  if (!side.result) return {resolved: [], direct: []};
  return findBackReferences(side.result, chapterId);
}

/**
 * 由 ref 节点解析结果生成可点击目标；未解析时返回 null。
 */
export function referenceNavigation(reference) {
  if (!reference || !reference.resolvedTarget) return null;
  return {
    chapterId: reference.resolvedTarget,
    number: reference.resolvedNumber,
    title: reference.resolvedTitle,
    anchor: `chapter-${reference.resolvedTarget}`,
  };
}
