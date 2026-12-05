/*!
 * 动作绑定表 + 重绑捕获会话。
 * 绑定是 actionId -> Set<sourceId> 的多对多关系（同一动作可绑多个来源）。
 * RebindSession 只负责“等待下一次按下沿并捕获来源”，不直接改状态；
 * 输入主循环在捕获后调用 BindingMap.rebind(...) 完成更换，
 * 因此重绑期间旧按钮的松开仍会照常经过持有登记表收尾。
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) module.exports = factory();
  else { root.TS = root.TS || {}; root.TS.BindingMap = factory(); }
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
  'use strict';

  class BindingMap {
    constructor() {
      /** actionId -> Set<sourceId>（保持插入顺序） */
      this.bindings = new Map();
      this._listeners = new Set();
    }

    onEvent(fn) {
      this._listeners.add(fn);
      return () => this._listeners.delete(fn);
    }

    emit(event) {
      for (const fn of Array.from(this._listeners)) {
        try { fn(event); } catch (_) { /* ignore */ }
      }
    }

    _set(actionId) {
      let set = this.bindings.get(actionId);
      if (!set) { set = new Set(); this.bindings.set(actionId, set); }
      return set;
    }

    /** 添加一个来源绑定（已存在则幂等）。 */
    bind(actionId, sourceId) {
      if (!actionId || !sourceId) return { changed: false };
      const set = this._set(actionId);
      const changed = !set.has(sourceId);
      set.add(sourceId);
      if (changed) this.emit({ type: 'bind', actionId, sourceId });
      return { changed };
    }

    unbind(actionId, sourceId) {
      const set = this.bindings.get(actionId);
      if (!set || !set.has(sourceId)) return { changed: false };
      set.delete(sourceId);
      if (set.size === 0) this.bindings.delete(actionId);
      this.emit({ type: 'unbind', actionId, sourceId });
      return { changed: true };
    }

    unbindAction(actionId) {
      const set = this.bindings.get(actionId);
      if (!set) return [];
      const removed = Array.from(set);
      this.bindings.delete(actionId);
      for (const sourceId of removed) this.emit({ type: 'unbind', actionId, sourceId });
      return removed;
    }

    /** 移除某个来源在所有动作上的绑定（如键盘来源注销）。 */
    unbindSource(sourceId) {
      const removed = [];
      for (const [actionId, set] of Array.from(this.bindings.entries())) {
        if (set.has(sourceId)) {
          set.delete(sourceId);
          removed.push({ actionId, sourceId });
          this.emit({ type: 'unbind', actionId, sourceId });
          if (set.size === 0) this.bindings.delete(actionId);
        }
      }
      return removed;
    }

    /**
     * 按命名空间前缀移除绑定（设备代次断开时调用）。
     * 例如断开 pad1:g1 会话时清掉 "pad1:..."，但保留 keyboard: / virtual:。
     */
    unbindSourcePrefix(prefix) {
      const removed = [];
      for (const [actionId, set] of Array.from(this.bindings.entries())) {
        for (const sourceId of Array.from(set)) {
          if (sourceId === prefix || sourceId.startsWith(prefix + ':')) {
            set.delete(sourceId);
            removed.push({ actionId, sourceId });
            this.emit({ type: 'unbind', actionId, sourceId });
          }
        }
        if (set.size === 0) this.bindings.delete(actionId);
      }
      return removed;
    }

    actionsForSource(sourceId) {
      const out = [];
      for (const [actionId, set] of this.bindings) {
        if (set.has(sourceId)) out.push(actionId);
      }
      return out;
    }

    sourcesForAction(actionId) {
      const set = this.bindings.get(actionId);
      return set ? Array.from(set) : [];
    }

    has(actionId, sourceId) {
      return !!this.bindings.get(actionId)?.has(sourceId);
    }

    /** 精确替换：oldSourceId -> newSourceId（绑定更换测试的最小语义）。 */
    replaceExact(actionId, oldSourceId, newSourceId) {
      this.unbind(actionId, oldSourceId);
      this.bind(actionId, newSourceId);
      this.emit({ type: 'replace', actionId, oldSourceId, newSourceId });
      return { actionId, oldSourceId, newSourceId };
    }

    /**
     * 重绑捕获后的更换：
     *  - oldSourceId：若指定，先精确移除旧来源；
     *  - replacePrefix：若指定（通常是被捕获手柄的代次命名空间），
     *    移除该动作下同一设备代次的全部来源，再加入新来源；
     *  - 其它来源（键盘、虚拟面板、其它手柄代次）保留 —— 多来源同按不受影响。
     */
    rebind(actionId, newSourceId, options) {
      options = options || {};
      const removed = [];
      if (options.oldSourceId) {
        const r = this.unbind(actionId, options.oldSourceId);
        if (r.changed) removed.push(options.oldSourceId);
      }
      if (options.replacePrefix) {
        for (const item of this.unbindSourcePrefixForAction(actionId, options.replacePrefix)) {
          removed.push(item.sourceId);
        }
      }
      this.bind(actionId, newSourceId);
      this.emit({ type: 'rebind', actionId, newSourceId, removed });
      return { actionId, newSourceId, removed };
    }

    unbindSourcePrefixForAction(actionId, prefix) {
      const set = this.bindings.get(actionId);
      if (!set) return [];
      const removed = [];
      for (const sourceId of Array.from(set)) {
        if (sourceId === prefix || sourceId.startsWith(prefix + ':')) {
          set.delete(sourceId);
          removed.push({ actionId, sourceId });
          this.emit({ type: 'unbind', actionId, sourceId });
        }
      }
      if (set.size === 0) this.bindings.delete(actionId);
      return removed;
    }

    /** 用默认布局整体覆盖（“恢复默认绑定”）。 */
    resetWith(defaults) {
      this.bindings.clear();
      for (const [actionId, sources] of Object.entries(defaults || {})) {
        for (const sourceId of Array.isArray(sources) ? sources : [sources]) {
          this.bind(actionId, sourceId);
        }
      }
      this.emit({ type: 'reset' });
      return this.snapshot();
    }

    snapshot() {
      const out = {};
      for (const [actionId, set] of this.bindings) out[actionId] = Array.from(set);
      return out;
    }

    toJSON() { return this.snapshot(); }

    loadJSON(json) {
      const data = typeof json === 'string' ? JSON.parse(json) : json;
      this.bindings.clear();
      for (const [actionId, sources] of Object.entries(data || {})) {
        for (const sourceId of Array.isArray(sources) ? sources : [sources]) {
          this.bind(actionId, sourceId);
        }
      }
      return this.snapshot();
    }
  }

  /**
   * 重绑捕获会话。状态：idle -> capturing -> captured / cancelled。
   * 输入图每帧把来源边沿（press/release）喂给 handleEdge；
   * 它只在按下沿捕获一次，绝不吞掉 release 边沿（release 仍由管线对账收尾）。
   */
  class RebindSession {
    constructor(options) {
      options = options || {};
      this._now = typeof options.now === 'function' ? options.now : () => Date.now();
      this.active = false;
      this.actionId = null;
      this.startedAt = 0;
      this.captured = null;
      this.cancelled = null;
      this.opts = {};
      this.seq = 0;
    }

    begin(actionId, opts) {
      this.seq += 1;
      this.active = true;
      this.actionId = actionId;
      this.startedAt = this._now();
      this.captured = null;
      this.cancelled = null;
      this.opts = opts || {};
      return this.descriptor();
    }

    /**
     * 喂入一条来源边沿：{ type:'press'|'release', sourceId, kind, ... }。
     * 返回 { status:'captured', sourceId } / { status:'ignored', reason } / null（未在捕获）。
     */
    handleEdge(edge) {
      if (!this.active || !edge) return null;
      if (edge.type !== 'press') return { status: 'ignored', reason: 'not-press-edge' };
      if (Array.isArray(this.opts.acceptKinds) && this.opts.acceptKinds.length > 0) {
        if (!this.opts.acceptKinds.includes(edge.kind)) {
          return { status: 'ignored', reason: 'kind-not-accepted', kind: edge.kind };
        }
      }
      this.captured = { sourceId: edge.sourceId, kind: edge.kind || null, at: this._now() };
      this.active = false;
      return { status: 'captured', actionId: this.actionId, sourceId: edge.sourceId, kind: edge.kind || null };
    }

    cancel(reason) {
      if (!this.active) return null;
      this.active = false;
      this.cancelled = reason || 'cancelled';
      return this.descriptor();
    }

    descriptor() {
      return {
        seq: this.seq,
        active: this.active,
        actionId: this.actionId,
        startedAt: this.startedAt,
        captured: this.captured,
        cancelled: this.cancelled
      };
    }
  }

  return { BindingMap, RebindSession };
});
