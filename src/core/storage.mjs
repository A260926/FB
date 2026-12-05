// 本地存储：所有笔画（含原始观测与对齐样本）与设置保存在 localStorage。
// 任何读写失败（隐私模式、配额、沙箱）都降级为内存模式，不影响书写。

const STORAGE_KEY = 'bifeng-practice:v1';

export function loadPersisted() {
  try {
    const raw = globalThis.localStorage?.getItem(STORAGE_KEY);
    if (!raw) return null;
    const data = JSON.parse(raw);
    if (!data || typeof data !== 'object' || data.version !== 1) return null;
    return data;
  } catch {
    return null;
  }
}

export function persistState(state) {
  try {
    globalThis.localStorage?.setItem(
      STORAGE_KEY,
      JSON.stringify({ version: 1, savedAt: new Date().toISOString(), ...state }),
    );
    return true;
  } catch {
    return false;
  }
}

export function wipePersisted() {
  try {
    globalThis.localStorage?.removeItem(STORAGE_KEY);
  } catch {
    /* ignore */
  }
}
