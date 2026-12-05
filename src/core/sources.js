/*!
 * 来源标识约定（与 fixtures/sample.json 的公开约定兼容）：
 *   keyboard:<键名>            例如 keyboard:k、keyboard:arrowup、keyboard:;
 *   pad<槽位1基>:b<按钮号>     第一代连接沿用材料约定，例如 pad1:b0（Gamepad index 0）
 *   pad<槽位1基>#g<代次>:b<n>  同一槽位被新设备复用时的连接代次隔离标识，例如 pad1#g2:b0
 *   pad<...>:stick<杆号>:dir:<up|down|left|right>  摇杆经死区/方向分类后产生的派生来源
 *   virtual:<控件id>           离线虚拟面板
 * 所有核心状态（持有计数、绑定、清理）都以这些字符串为键，便于测试与自动化驱动。
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) module.exports = factory();
  else { root.TS = root.TS || {}; root.TS.Sources = factory(); }
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
  'use strict';

  /**
   * 把 KeyboardEvent.key / code 归一为稳定的键名。
   * 优先使用 code（不受键盘布局影响）：KeyK -> k，Digit1 -> 1，ArrowUp -> arrowup；
   * 其余回退到 key 的小写形式（如 ';'、' ' -> space）。
   */
  function normalizeKeyName(key, code) {
    if (code) {
      if (/^Key[A-Z]$/.test(code)) return code.slice(3).toLowerCase();
      const digit = /^Digit([0-9])$/.exec(code);
      if (digit) return digit[1];
      const arrow = /^Arrow(Up|Down|Left|Right)$/.exec(code);
      if (arrow) return 'arrow' + arrow[1].toLowerCase();
      if (code === 'Space') return 'space';
      if (code === 'Semicolon') return ';';
      if (code === 'Quote') return "'";
      if (code === 'Comma') return ',';
      if (code === 'Period') return '.';
      if (code === 'Slash') return '/';
      if (code === 'Enter') return 'enter';
      if (code === 'Escape') return 'escape';
    }
    if (typeof key === 'string' && key.length > 0) {
      if (key === ' ') return 'space';
      return key.toLowerCase();
    }
    return 'unknown';
  }

  function keyboardSource(key, code) {
    return 'keyboard:' + normalizeKeyName(key, code);
  }

  /** 设备会话的来源命名空间：第一代保持 pad1 形式，后续代次显式带 #gN。 */
  function padNamespace(sessionOrSlot, generation) {
    let slot, gen;
    if (sessionOrSlot && typeof sessionOrSlot === 'object') {
      slot = Number(sessionOrSlot.slot) || 0;
      gen = Number(sessionOrSlot.generation) || 1;
    } else {
      slot = Number(sessionOrSlot) || 0;
      gen = Number(generation) || 1;
    }
    const label = 'pad' + (slot + 1);
    return gen <= 1 ? label : label + '#g' + gen;
  }

  function padButtonSource(namespaceOrSession, buttonIndex) {
    const ns = typeof namespaceOrSession === 'string' ? namespaceOrSession : padNamespace(namespaceOrSession);
    return ns + ':b' + buttonIndex;
  }

  function padAxisSource(namespaceOrSession, axisIndex) {
    const ns = typeof namespaceOrSession === 'string' ? namespaceOrSession : padNamespace(namespaceOrSession);
    return ns + ':a' + axisIndex;
  }

  function padStickDirSource(namespaceOrSession, stickIndex, dir) {
    const ns = typeof namespaceOrSession === 'string' ? namespaceOrSession : padNamespace(namespaceOrSession);
    return ns + ':stick' + stickIndex + ':dir:' + dir;
  }

  function virtualSource(controlId) {
    return 'virtual:' + controlId;
  }

  const PAD_RE = /^pad(\d+)(?:#g(\d+))?:(b(\d+)|a(\d+)|stick(\d+):dir:(up|down|left|right))$/;

  /** 解析任意来源 ID，返回结构化描述；无法识别时 family='other'。 */
  function parseSourceId(id) {
    const s = String(id == null ? '' : id);
    if (s.startsWith('keyboard:')) {
      return { family: 'keyboard', key: s.slice('keyboard:'.length), sourceId: s };
    }
    if (s.startsWith('virtual:')) {
      return { family: 'virtual', control: s.slice('virtual:'.length), sourceId: s };
    }
    const m = PAD_RE.exec(s);
    if (m) {
      const slotOneBased = Number(m[1]);
      const generation = m[2] ? Number(m[2]) : 1;
      const namespace = 'pad' + slotOneBased + (m[2] ? '#g' + generation : '');
      const out = {
        family: 'pad', slot: slotOneBased - 1, slotOneBased, generation, namespace, sourceId: s
      };
      if (m[4] !== undefined) { out.kind = 'button'; out.index = Number(m[4]); }
      else if (m[5] !== undefined) { out.kind = 'axis'; out.index = Number(m[5]); }
      else if (m[6] !== undefined) { out.kind = 'stickDir'; out.stick = Number(m[6]); out.dir = m[7]; }
      return out;
    }
    return { family: 'other', sourceId: s };
  }

  const KEY_LABELS = {
    arrowup: '↑', arrowdown: '↓', arrowleft: '←', arrowright: '→',
    space: '空格', enter: 'Enter', escape: 'Esc', ';': ';', "'": "'",
    ',': ',', '.': '.', '/': '/'
  };

  /** 把来源 ID 转成教员/学员可读的短标签。 */
  function describeSource(id) {
    const p = parseSourceId(id);
    if (p.family === 'keyboard') {
      const k = p.key;
      return '键盘 ' + (KEY_LABELS[k] || (k.length === 1 ? k.toUpperCase() : k));
    }
    if (p.family === 'virtual') {
      return '虚拟面板 · ' + p.control.replace(/^p[12]-/, '').replace(/-/g, ' ');
    }
    if (p.family === 'pad') {
      const gen = p.generation > 1 ? `（第${p.generation}代）` : '';
      const pad = `手柄${p.slotOneBased}${gen}`;
      if (p.kind === 'button') return `${pad} · 按钮${p.index}`;
      if (p.kind === 'axis') return `${pad} · 轴${p.index}`;
      if (p.kind === 'stickDir') return `${pad} · 摇杆${p.stick + 1}方向 ${p.dir}`;
      return pad;
    }
    return String(id);
  }

  return {
    normalizeKeyName, keyboardSource, padNamespace, padButtonSource, padAxisSource,
    padStickDirSource, virtualSource, parseSourceId, describeSource, KEY_LABELS
  };
});
