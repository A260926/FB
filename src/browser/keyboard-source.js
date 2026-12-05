/*!
 * 键盘来源：把物理按键归一为 sources 约定的 sourceId（keyboard:<键名>），
 * 产出管线快照。窗口失焦时清空全部按住状态，避免“卡键”导致动作不灭。
 */
(function () {
  'use strict';
  const TS = window.TS || (window.TS = {});
  const { Sources } = TS;

  const FORM_TAGS = new Set(['INPUT', 'TEXTAREA', 'SELECT']);

  class KeyboardFeed {
    constructor() {
      /** 当前按住的 sourceId 集合 */
      this.held = new Set();
      this._onKeyDown = this._onKeyDown.bind(this);
      this._onKeyUp = this._onKeyUp.bind(this);
      this._onBlur = this._onBlur.bind(this);
      this._attached = false;
    }

    attach() {
      if (this._attached) return;
      window.addEventListener('keydown', this._onKeyDown, true);
      window.addEventListener('keyup', this._onKeyUp, true);
      window.addEventListener('blur', this._onBlur);
      document.addEventListener('visibilitychange', this._onBlur);
      this._attached = true;
    }

    _isFormTarget(e) {
      const t = e.target;
      if (!t || !(t instanceof Element)) return false;
      if (FORM_TAGS.has(t.tagName)) return true;
      if (t.isContentEditable) return true;
      return false;
    }

    _onKeyDown(e) {
      if (this._isFormTarget(e)) return;
      const sourceId = Sources.keyboardSource(e.key, e.code);
      // 方向键 / 空格在页面内有滚动默认行为，训练时拦截
      if (e.code && /^Arrow(Up|Down|Left|Right)$/.test(e.code)) e.preventDefault();
      this.held.add(sourceId);
    }

    _onKeyUp(e) {
      if (this._isFormTarget(e)) return;
      const sourceId = Sources.keyboardSource(e.key, e.code);
      this.held.delete(sourceId);
    }

    _onBlur() {
      this.held.clear();
    }

    /** 测试/自动化直接注入。 */
    setKey(sourceId, held) {
      if (held) this.held.add(sourceId);
      else this.held.delete(sourceId);
    }

    snapshot() {
      return {
        id: 'keyboard',
        kind: 'keyboard',
        label: '键盘',
        sources: Array.from(this.held).map((sourceId) => ({ sourceId, held: true, kind: 'keyboard' }))
      };
    }
  }

  TS.KeyboardFeed = { KeyboardFeed };
})();
