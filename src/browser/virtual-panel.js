/*!
 * 完全离线的虚拟设备面板：
 *  - P1 虚拟摇杆（Pointer Events 拖拽，输出 [-1,1] 原始轴，Y 向下为正）
 *  - P1 十字方向按钮（按住）
 *  - P2 四个动作按钮（按住）
 * 所有控件产出与真实手柄同构的快照，sourceId 与 Actions.DEFAULT_VIRTUAL_BINDINGS 对齐，
 * 因而和真实 Gamepad、键盘走同一条输入图与持有合并链路。
 */
(function () {
  'use strict';
  const TS = window.TS || (window.TS = {});
  const { $, $$ } = TS.Dom;

  class VirtualPanel {
    constructor() {
      this.stick = { x: 0, y: 0, active: false };
      this.dpad = { dirUp: false, dirDown: false, dirLeft: false, dirRight: false };
      this.actions = { actionA: false, actionB: false, actionC: false, actionD: false };
      this._stickEl = $('#vStick');
      this._knobEl = $('#vStickKnob');
      this._bindStick();
      this._bindHoldButtons($$('#vDpad .v-dbtn'), (btn) => {
        const dir = btn.dataset.vdir;
        this.dpad[dir] = true;
        btn.classList.add('held');
        return () => { this.dpad[dir] = false; btn.classList.remove('held'); };
      });
      this._bindHoldButtons($$('#vButtons .v-abtn'), (btn) => {
        const action = btn.dataset.vaction;
        this.actions[action] = true;
        btn.classList.add('held');
        return () => { this.actions[action] = false; btn.classList.remove('held'); };
      });
    }

    _bindStick() {
      const el = this._stickEl;
      if (!el) return;
      let pointerId = null;

      const update = (e) => {
        const rect = el.getBoundingClientRect();
        const cx = rect.left + rect.width / 2;
        const cy = rect.top + rect.height / 2;
        const travel = rect.width / 2 - this._knobEl.offsetWidth / 2 - 6;
        let dx = (e.clientX - cx) / travel;
        let dy = (e.clientY - cy) / travel;
        const r = Math.hypot(dx, dy);
        if (r > 1) { dx /= r; dy /= r; }
        this.stick.x = dx;
        this.stick.y = dy;
        this._knobEl.style.transform = `translate(${dx * travel}px, ${dy * travel}px)`;
      };

      el.addEventListener('pointerdown', (e) => {
        pointerId = e.pointerId;
        el.setPointerCapture(pointerId);
        this.stick.active = true;
        update(e);
        e.preventDefault();
      });
      el.addEventListener('pointermove', (e) => {
        if (pointerId === e.pointerId) update(e);
      });
      const release = (e) => {
        if (pointerId !== null && e.pointerId !== undefined && e.pointerId !== pointerId) return;
        pointerId = null;
        this.stick.active = false;
        this.stick.x = 0;
        this.stick.y = 0;
        this._knobEl.style.transform = 'translate(0px, 0px)';
      };
      el.addEventListener('pointerup', release);
      el.addEventListener('pointercancel', release);
      // 键盘可达：聚焦后方向键微调（与全局键盘映射互补，这里只移动摇杆视觉）
      el.addEventListener('keydown', (e) => {
        const step = 0.25;
        if (e.key === 'ArrowLeft') this.setStick(Math.max(-1, this.stick.x - step), this.stick.y);
        else if (e.key === 'ArrowRight') this.setStick(Math.min(1, this.stick.x + step), this.stick.y);
        else if (e.key === 'ArrowUp') this.setStick(this.stick.x, Math.max(-1, this.stick.y - step));
        else if (e.key === 'ArrowDown') this.setStick(this.stick.x, Math.min(1, this.stick.y + step));
        else return;
        e.preventDefault();
      });
      el.addEventListener('keyup', (e) => {
        if (e.key.startsWith('Arrow')) this.setStick(0, 0);
      });
    }

    /** 自动化/测试直接设置摇杆向量（Y 向下为正）。 */
    setStick(x, y) {
      this.stick.x = TS.Dom.clamp(Number(x) || 0, -1, 1);
      this.stick.y = TS.Dom.clamp(Number(y) || 0, -1, 1);
      if (this._knobEl) {
        const rect = this._stickEl.getBoundingClientRect();
        const travel = rect.width / 2 - this._knobEl.offsetWidth / 2 - 6;
        this._knobEl.style.transform = `translate(${this.stick.x * travel}px, ${this.stick.y * travel}px)`;
      }
    }

    /**
     * 为按住型按钮绑定指针/键盘按住语义。
     * start(btn) 返回 release 函数。
     */
    _bindHoldButtons(buttons, start) {
      for (const btn of buttons) {
        let releaseFn = null;
        const press = (e) => {
          if (releaseFn) return;
          releaseFn = start(btn);
          if (e && e.pointerId != null) {
            try { btn.setPointerCapture(e.pointerId); } catch (_) { /* noop */ }
          }
          if (e) e.preventDefault();
        };
        const release = () => {
          if (releaseFn) { releaseFn(); releaseFn = null; }
        };
        btn.addEventListener('pointerdown', press);
        btn.addEventListener('pointerup', release);
        btn.addEventListener('pointercancel', release);
        btn.addEventListener('lostpointercapture', release);
        btn.addEventListener('contextmenu', (e) => e.preventDefault());
        // 键盘（Enter/Space）按住语义
        btn.addEventListener('keydown', (e) => {
          if (e.key === ' ' || e.key === 'Enter') { press(e); e.preventDefault(); }
        });
        btn.addEventListener('keyup', (e) => {
          if (e.key === ' ' || e.key === 'Enter') { release(); e.preventDefault(); }
        });
        btn.addEventListener('blur', release);
      }
    }

    snapshot() {
      const dpadButtons = [];
      for (const [dir, held] of Object.entries(this.dpad)) {
        dpadButtons.push({ sourceId: `virtual:p1-dpad-${dir.slice(3).toLowerCase()}`, pressed: held });
      }
      const actionButtons = [];
      for (const [action, held] of Object.entries(this.actions)) {
        actionButtons.push({ sourceId: `virtual:p2-${action}`, pressed: held });
      }
      return {
        id: 'virtual-panel',
        kind: 'virtual',
        label: '离线虚拟面板',
        sticks: [{ stick: 0, sourcePrefix: 'virtual:p1-stick0', xRaw: this.stick.x, yRaw: this.stick.y }],
        buttons: [...dpadButtons, ...actionButtons]
      };
    }
  }

  TS.VirtualPanel = { VirtualPanel };
})();
