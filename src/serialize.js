// 工程的精确保存与重开。
// 元件参数以物理单位的 JS Number 直接进入 JSON（JSON.stringify 保留完整十进制精度，
// 不做单位换算或舍入），因此重新打开后可在原参数上继续拖动修改。

import { validateProject } from './domain.js';

export const FORMAT = 'smith-lab-project';
export const VERSION = 1;

let idCounter = 0;
export const uid = (prefix = 'id') =>
  `${prefix}_${Date.now().toString(36)}_${(idCounter++).toString(36)}_${Math.random().toString(36).slice(2, 8)}`;

export const createNetwork = (name, color, elements = []) => ({
  id: uid('net'),
  name,
  color,
  elements,
});

export const createProject = ({
  referenceOhms = 50,
  frequencyHz = 1e9,
  load = { kind: 'finite', re: 100, im: 0 },
} = {}) => {
  const net = createNetwork('网络 A', '#e0533d');
  return {
    format: FORMAT,
    version: VERSION,
    referenceOhms,
    frequencyHz,
    load,
    networks: [net],
    activeNetworkId: net.id,
    compareMode: false,
    selection: { networkId: net.id, nodeIndex: 0 },
  };
};

// 序列化为字符串（下载/存储用）。
export const serializeProject = (project) => JSON.stringify(project, null, 2);

// 解析并校验；非法输入抛出带中文说明的 Error。
export const parseProject = (text) => {
  let data;
  try {
    data = JSON.parse(text);
  } catch {
    throw new Error('文件不是合法 JSON，无法打开工程。');
  }
  if (data.format !== FORMAT) throw new Error('文件格式不是本应用的工程（smith-lab-project）。');
  const errors = validateProject(data);
  if (errors.length) throw new Error('工程内容校验失败：' + errors.join('；'));

  // 补齐可能缺失的展示字段（向前兼容），元件数值一律原样保留。
  data.version = VERSION;
  data.compareMode = Boolean(data.compareMode);
  if (!data.networks.length) throw new Error('工程至少需要一个网络。');
  for (const net of data.networks) {
    net.id = net.id || uid('net');
    net.name = net.name || '未命名网络';
    net.color = net.color || '#e0533d';
    for (const el of net.elements) el.id = el.id || uid('el');
  }
  if (!data.networks.some((n) => n.id === data.activeNetworkId)) {
    data.activeNetworkId = data.networks[0].id;
  }
  if (!data.selection || data.selection.networkId !== data.activeNetworkId) {
    data.selection = { networkId: data.activeNetworkId, nodeIndex: 0 };
  }
  return data;
};

// localStorage 自动保存（浏览器环境；Node 下静默禁用）。
const STORE_KEY = 'smith-lab-project-autosave';

export const saveAuto = (project) => {
  try {
    localStorage.setItem(STORE_KEY, serializeProject(project));
    return true;
  } catch {
    return false;
  }
};

export const loadAuto = () => {
  try {
    const text = localStorage.getItem(STORE_KEY);
    return text ? parseProject(text) : null;
  } catch {
    return null;
  }
};

export const clearAuto = () => {
  try {
    localStorage.removeItem(STORE_KEY);
  } catch {
    /* 忽略 */
  }
};

export const downloadProject = (project) => {
  const blob = new Blob([serializeProject(project)], { type: 'application/json' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = `smith-lab-${new Date().toISOString().slice(0, 19).replace(/[:T]/g, '-')}.json`;
  a.click();
  URL.revokeObjectURL(url);
};
