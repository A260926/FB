/*!
 * 多来源持有登记表（动作灯“计数/引用”语义）。
 * 一个动作可被任意多个来源同时持有（键盘 + 手柄 + 虚拟面板 + 派生方向）；
 * 只有最后一个来源释放时动作才真正熄灭。每个 (sourceId, actionId) 是一条独立持有。
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) module.exports = factory();
  else { root.TS = root.TS || {}; root.TS.HoldRegistry = factory(); }
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
  'use strict';

  class HoldRegistry {
    constructor(options) {
      options = options || {};
      this._now = typeof options.now === 'function' ? options.now : () => Date.now();
      /** actionId -> Map<sourceId, claim> */
      this.claims = new Map();
      /** sourceId -> Set<actionId> 反向索引，用于设备断开时整代清理 */
      this.sourceActions = new Map();
      this._listeners = new Set();
    }

    onEvent(fn) {
      this._listeners.add(fn);
      return () => this._listeners.delete(fn);
    }

    emit(event) {
      for (const fn of Array.from(this._listeners)) {
        try { fn(event); } catch (_) { /* 监听器异常不影响输入主循环 */ }
      }
    }

    _addReverse(sourceId, actionId) {
      let set = this.sourceActions.get(sourceId);
      if (!set) { set = new Set(); this.sourceActions.set(sourceId, set); }
      set.add(actionId);
    }

    _removeReverse(sourceId, actionId) {
      const set = this.sourceActions.get(sourceId);
      if (!set) return;
      set.delete(actionId);
      if (set.size === 0) this.sourceActions.delete(sourceId);
    }

    /**
     * 登记一条持有。重复 press 同一 (source,action) 幂等。
     * 返回 { changed, activated }：activated 表示该动作从无持有变为激活。
     */
    press(sourceId, actionId, meta) {
      if (!sourceId || !actionId) return { changed: false, activated: false };
      let map = this.claims.get(actionId);
      if (!map) { map = new Map(); this.claims.set(actionId, map); }
      if (map.has(sourceId)) {
        const claim = map.get(sourceId);
        if (meta) claim.meta = Object.assign(claim.meta || {}, meta);
        return { changed: false, activated: false };
      }
      map.set(sourceId, { at: this._now(), meta: meta || null });
      this._addReverse(sourceId, actionId);
      const activated = map.size === 1;
      this.emit({
        type: 'press', sourceId, actionId, activated,
        sources: Array.from(map.keys())
      });
      return { changed: true, activated };
    }

    /** 释放一条持有；释放未知条目为 no-op。返回 { changed, deactivated }。 */
    release(sourceId, actionId) {
      if (!sourceId || !actionId) return { changed: false, deactivated: false };
      const map = this.claims.get(actionId);
      if (!map || !map.has(sourceId)) return { changed: false, deactivated: false };
      map.delete(sourceId);
      this._removeReverse(sourceId, actionId);
      const deactivated = map.size === 0;
      if (deactivated) this.claims.delete(actionId);
      this.emit({
        type: 'release', sourceId, actionId, deactivated,
        sources: map.size ? Array.from(map.keys()) : []
      });
      return { changed: true, deactivated };
    }

    /** 释放某个来源持有的全部动作（设备断开 / 键盘失焦）。 */
    releaseSource(sourceId) {
      const actions = Array.from(this.sourceActions.get(sourceId) || []);
      const result = [];
      for (const actionId of actions) {
        const r = this.release(sourceId, actionId);
        result.push({ actionId, changed: r.changed, deactivated: r.deactivated });
      }
      return result;
    }

    /**
     * 按命名空间前缀整代清理，例如断开 pad1（第一代）或 pad1#g2（第二代）。
     * 只匹配 "prefix" 或 "prefix:..."，不会误伤 pad1 与 pad1#g2 之间。
     */
    releaseSourcePrefix(prefix) {
      const ids = Array.from(this.sourceActions.keys())
        .filter((id) => id === prefix || id.startsWith(prefix + ':'));
      const result = [];
      for (const id of ids) result.push(...this.releaseSource(id));
      return result;
    }

    isHeld(actionId) {
      const map = this.claims.get(actionId);
      return !!map && map.size > 0;
    }

    sourceCount(actionId) {
      const map = this.claims.get(actionId);
      return map ? map.size : 0;
    }

    sourcesOf(actionId) {
      const map = this.claims.get(actionId);
      return map ? Array.from(map.keys()) : [];
    }

    /** 当前所有激活动作 -> 来源 ID 列表。 */
    activeActions() {
      const out = new Map();
      for (const [actionId, map] of this.claims) {
        if (map.size > 0) out.set(actionId, Array.from(map.keys()));
      }
      return out;
    }

    /** 纯数据快照（可 JSON 序列化），供 UI / 记录 / 测试断言。 */
    snapshot() {
      const out = {};
      for (const [actionId, map] of this.claims) out[actionId] = Array.from(map.keys());
      return out;
    }

    /**
     * 以“本帧期望持有集合”做对账（状态差量驱动，天然容忍丢事件与重绑换绑）。
     * desired: Map<actionId, Set<sourceId>> 或普通对象 { actionId: [sourceId...] }。
     * 返回 { activated:[], deactivated:[], pressed:[], released:[] }。
     */
    reconcile(desired) {
      const wanted = new Map();
      if (desired instanceof Map) {
        for (const [actionId, sources] of desired) {
          wanted.set(actionId, sources instanceof Set ? sources : new Set(sources));
        }
      } else if (desired && typeof desired === 'object') {
        for (const [actionId, sources] of Object.entries(desired)) {
          wanted.set(actionId, new Set(Array.isArray(sources) ? sources : [sources]));
        }
      }

      const diff = { activated: [], deactivated: [], pressed: [], released: [] };
      const wantedPairs = new Set();

      for (const [actionId, sources] of wanted) {
        for (const sourceId of sources) {
          wantedPairs.add(actionId + '\u0000' + sourceId);
          const r = this.press(sourceId, actionId);
          if (r.changed) {
            diff.pressed.push({ actionId, sourceId });
            if (r.activated) diff.activated.push(actionId);
          }
        }
      }

      for (const [actionId, map] of Array.from(this.claims.entries())) {
        for (const sourceId of Array.from(map.keys())) {
          if (!wantedPairs.has(actionId + '\u0000' + sourceId)) {
            const r = this.release(sourceId, actionId);
            if (r.changed) {
              diff.released.push({ actionId, sourceId });
              if (r.deactivated) diff.deactivated.push(actionId);
            }
          }
        }
      }
      return diff;
    }

    clear() {
      this.claims.clear();
      this.sourceActions.clear();
    }
  }

  return { HoldRegistry };
});
