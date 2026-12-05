// 本机持久化与 JSON 导出/导入。localStorage 不可用（如 Node 测试）时静默降级。

import { STORAGE_KEY, STATE_APP, Studio } from './studio.js';

export function storageAvailable() {
  try {
    return typeof globalThis.localStorage !== 'undefined' && globalThis.localStorage !== null;
  } catch {
    return false;
  }
}

export function saveStudio(studio) {
  const data = studio.serialize();
  if (storageAvailable()) {
    globalThis.localStorage.setItem(STORAGE_KEY, JSON.stringify(data));
  }
  return data;
}

export function loadSavedData() {
  if (!storageAvailable()) return null;
  try {
    const raw = globalThis.localStorage.getItem(STORAGE_KEY);
    return raw ? JSON.parse(raw) : null;
  } catch {
    return null;
  }
}

export function clearSaved() {
  if (storageAvailable()) {
    try { globalThis.localStorage.removeItem(STORAGE_KEY); } catch { /* ignore */ }
  }
}

export function restoreStudio() {
  const data = loadSavedData();
  if (!data) return null;
  return Studio.fromJSON(data);
}

// 浏览器端导出为 JSON 文件（保存图 + 全部运行版本）。
export function exportStudioFile(studio) {
  const data = studio.serialize();
  const blob = new Blob([JSON.stringify(data, null, 2)], { type: 'application/json' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  const stamp = new Date().toISOString().replace(/[:.]/g, '-').slice(0, 19);
  a.href = url;
  a.download = `autodiff-studio-${stamp}.json`;
  document.body.appendChild(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 4000);
}

export function importStudioText(text) {
  const data = JSON.parse(text);
  if (data?.app !== STATE_APP) {
    throw new Error('文件不是自动微分教学台的导出记录');
  }
  return Studio.fromJSON(data);
}
