/*!
 * bus.js — 教员台 ↔ 受试页 的轻量同步总线
 *
 * 优先使用 BroadcastChannel（同浏览器跨标签即时消息）；
 * 同时把快照/命令写入 localStorage 并监听 storage 事件作为兜底
 * （部分 file:// 环境下 BroadcastChannel 行为不一致时仍可工作）。
 * 所有消息都是本演示自己的会话 JSON，不涉及任何外部服务。
 */
(function (root, factory) {
  'use strict';
  var api = factory();
  if (typeof module === 'object' && module.exports) module.exports = api;
  if (root) {
    root.PsychDemo = root.PsychDemo || {};
    root.PsychDemo.Bus = api;          // 模块命名空间（含 DemoBus 类与 KEYS）
    root.PsychDemo.DemoBus = api.DemoBus;
    root.PsychDemo.BUS_KEYS = api.KEYS;
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
  'use strict';

  var CHANNEL = 'adaptive-staircase-demo-v1';
  var KEYS = {
    CONFIG: 'psychdemo:config:v1',        // 教员台 → 受试页 的启动配置
    SNAPSHOT: 'psychdemo:snapshot:v1',    // 受试页 → 教员台 的最新会话快照
    COMMAND: 'psychdemo:command:v1',      // 教员台 → 受试页 命令（开始/暂停/继续/重置/载入）
    AUTOSAVE: 'psychdemo:autosave:v1'     // 受试页自动保存
  };

  function safeParse(text) {
    try { return JSON.parse(text); } catch (e) { return null; }
  }

  function DemoBus(options) {
    options = options || {};
    this.channelName = options.channel || CHANNEL;
    this._listeners = new Set();
    this._bc = null;
    this._storageHandler = null;

    if (typeof BroadcastChannel !== 'undefined') {
      try {
        this._bc = new BroadcastChannel(this.channelName);
        var self = this;
        this._bc.onmessage = function (ev) { self._dispatch(ev.data); };
      } catch (e) { this._bc = null; }
    }

    if (typeof window !== 'undefined' && window.addEventListener) {
      var self2 = this;
      this._storageHandler = function (ev) {
        if (!ev || !ev.key || !ev.newValue) return;
        if (ev.key === KEYS.SNAPSHOT || ev.key === KEYS.COMMAND || ev.key === KEYS.CONFIG) {
          var msg = safeParse(ev.newValue);
          if (msg) self2._dispatch(msg);
        }
      };
      window.addEventListener('storage', this._storageHandler);
    }
  }

  DemoBus.prototype.on = function (fn) {
    this._listeners.add(fn);
    var self = this;
    return function () { self._listeners.delete(fn); };
  };

  DemoBus.prototype._dispatch = function (msg) {
    if (!msg || typeof msg !== 'object') return;
    this._listeners.forEach(function (fn) { try { fn(msg); } catch (e) { /* 订阅者异常不影响总线 */ } });
  };

  /** 发送消息；persistKey 存在时同时写入 localStorage（供 storage 事件/轮询读取）。 */
  DemoBus.prototype.post = function (msg, persistKey) {
    msg = msg || {};
    msg._busAt = Date.now();
    if (this._bc) { try { this._bc.postMessage(msg); } catch (e) { /* ignore */ } }
    if (persistKey && typeof localStorage !== 'undefined') {
      try { localStorage.setItem(persistKey, JSON.stringify(msg)); } catch (e) { /* 配额/隐私模式 */ }
    }
    return msg;
  };

  DemoBus.prototype.close = function () {
    if (this._bc) { try { this._bc.close(); } catch (e) { /* ignore */ } }
    if (this._storageHandler && typeof window !== 'undefined' && window.removeEventListener) {
      window.removeEventListener('storage', this._storageHandler);
    }
    this._listeners.clear();
  };

  /** 直接读取 localStorage 中的最新快照（教员台轮询兜底）。 */
  DemoBus.readSnapshot = function () {
    if (typeof localStorage === 'undefined') return null;
    return safeParse(localStorage.getItem(KEYS.SNAPSHOT));
  };
  DemoBus.readConfig = function () {
    if (typeof localStorage === 'undefined') return null;
    return safeParse(localStorage.getItem(KEYS.CONFIG));
  };
  DemoBus.readAutosave = function () {
    if (typeof localStorage === 'undefined') return null;
    return safeParse(localStorage.getItem(KEYS.AUTOSAVE));
  };

  return { DemoBus: DemoBus, KEYS: KEYS, safeParse: safeParse };
});
