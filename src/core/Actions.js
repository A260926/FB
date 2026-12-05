/*!
 * 动作目录与默认布局。
 * 两个训练台：
 *   p1 方向指示：dirUp / dirDown / dirLeft / dirRight（摇杆派生方向 + 十字键 + 键盘/WASD + 虚拟方向）
 *   p2 动作灯： actionA..actionD（手柄按钮 0..3 + 键盘 K/L/J/; + 虚拟动作按钮）
 * 公开材料 fixtures/sample.json 的 actionA = [keyboard:k, pad1:b0] 正是动作灯 A 的默认双来源。
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) {
    module.exports = factory(require('./sources.js'));
  } else {
    root.TS = root.TS || {};
    root.TS.Actions = factory(root.TS.Sources);
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function (Sources) {
  'use strict';

  const ACTION_DEFS = [
    { id: 'dirUp', group: 'direction', station: 'p1', label: '方向 · 上', short: '上', color: '#38bdf8', keyHint: '↑ / W' },
    { id: 'dirDown', group: 'direction', station: 'p1', label: '方向 · 下', short: '下', color: '#38bdf8', keyHint: '↓ / S' },
    { id: 'dirLeft', group: 'direction', station: 'p1', label: '方向 · 左', short: '左', color: '#38bdf8', keyHint: '← / A' },
    { id: 'dirRight', group: 'direction', station: 'p1', label: '方向 · 右', short: '右', color: '#38bdf8', keyHint: '→ / D' },
    { id: 'actionA', group: 'light', station: 'p2', label: '动作灯 A · 绿灯', short: 'A', color: '#34d399', keyHint: 'K' },
    { id: 'actionB', group: 'light', station: 'p2', label: '动作灯 B · 黄灯', short: 'B', color: '#fbbf24', keyHint: 'L' },
    { id: 'actionC', group: 'light', station: 'p2', label: '动作灯 C · 蓝灯', short: 'C', color: '#60a5fa', keyHint: 'J' },
    { id: 'actionD', group: 'light', station: 'p2', label: '动作灯 D · 红灯', short: 'D', color: '#f87171', keyHint: ';' }
  ];

  const ACTION_MAP = new Map(ACTION_DEFS.map((a) => [a.id, a]));
  const DIRECTION_ACTIONS = ACTION_DEFS.filter((a) => a.group === 'direction').map((a) => a.id);
  const LIGHT_ACTIONS = ACTION_DEFS.filter((a) => a.group === 'light').map((a) => a.id);

  /** 键盘默认来源（键名遵循 sources.normalizeKeyName 约定）。 */
  const DEFAULT_KEYBOARD_BINDINGS = {
    dirUp: ['keyboard:arrowup', 'keyboard:w'],
    dirDown: ['keyboard:arrowdown', 'keyboard:s'],
    dirLeft: ['keyboard:arrowleft', 'keyboard:a'],
    dirRight: ['keyboard:arrowright', 'keyboard:d'],
    actionA: ['keyboard:k'],
    actionB: ['keyboard:l'],
    actionC: ['keyboard:j'],
    actionD: ['keyboard:;']
  };

  /** 离线虚拟面板默认来源。 */
  const DEFAULT_VIRTUAL_BINDINGS = {
    dirUp: ['virtual:p1-dpad-up', 'virtual:p1-stick0:dir:up'],
    dirDown: ['virtual:p1-dpad-down', 'virtual:p1-stick0:dir:down'],
    dirLeft: ['virtual:p1-dpad-left', 'virtual:p1-stick0:dir:left'],
    dirRight: ['virtual:p1-dpad-right', 'virtual:p1-stick0:dir:right'],
    actionA: ['virtual:p2-actionA'],
    actionB: ['virtual:p2-actionB'],
    actionC: ['virtual:p2-actionC'],
    actionD: ['virtual:p2-actionD']
  };

  const DPAD_BUTTONS = { 12: 'Up', 13: 'Down', 14: 'Left', 15: 'Right' };
  const LIGHT_BUTTONS = ['actionA', 'actionB', 'actionC', 'actionD'];
  const DIR_KEYS = ['Up', 'Down', 'Left', 'Right'];

  /**
   * 为一个已连接的手柄会话生成该站台的默认绑定（来源全部带本代次命名空间）。
   * @param {DeviceSession} session DeviceManager 创建的会话
   * @param {number} directionStick P1 使用哪根摇杆（0=左摇杆 axes0/1，1=右摇杆 axes2/3）
   * @returns {Object<string,string[]>} actionId -> sourceIds（仅该会话的来源）
   */
  function defaultPadBindings(session, directionStick) {
    const ns = session.namespace || Sources.padNamespace(session);
    const out = {};
    if (session.station === 'p1') {
      const stick = directionStick || 0;
      for (const dir of DIR_KEYS) {
        const actionId = 'dir' + dir;
        out[actionId] = [Sources.padStickDirSource(ns, stick, dir.toLowerCase())];
      }
      for (const [index, dir] of Object.entries(DPAD_BUTTONS)) {
        const actionId = 'dir' + dir;
        out[actionId].push(Sources.padButtonSource(ns, Number(index)));
      }
    } else if (session.station === 'p2') {
      LIGHT_BUTTONS.forEach((actionId, i) => {
        out[actionId] = [Sources.padButtonSource(ns, i)];
      });
    }
    return out;
  }

  /** 静态来源（键盘 + 虚拟面板）的默认布局，供 BindingMap.resetWith 使用。 */
  function staticDefaultBindings() {
    const out = {};
    for (const id of ACTION_DEFS.map((a) => a.id)) {
      out[id] = [
        ...(DEFAULT_KEYBOARD_BINDINGS[id] || []),
        ...(DEFAULT_VIRTUAL_BINDINGS[id] || [])
      ];
    }
    return out;
  }

  return {
    ACTION_DEFS, ACTION_MAP, DIRECTION_ACTIONS, LIGHT_ACTIONS,
    DEFAULT_KEYBOARD_BINDINGS, DEFAULT_VIRTUAL_BINDINGS,
    DPAD_BUTTONS, LIGHT_BUTTONS, DIR_KEYS,
    defaultPadBindings, staticDefaultBindings
  };
});
