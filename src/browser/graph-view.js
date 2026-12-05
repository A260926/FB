/*!
 * 输入图视图：把管线各阶段渲染为可见节点，每帧刷新中间值，
 * 让“原始输入 → 最终动作”的每一步（校准、轴变换、径向死区、方向分类、
 * 绑定解析、多来源持有、动作输出）都可观察。
 */
(function () {
  'use strict';
  const TS = window.TS || (window.TS = {});
  const { el } = TS.Dom;
  const { ACTION_DEFS } = TS.Actions;
  const math = TS.math;

  function pickStick(frame, directionStick) {
    if (!frame || !frame.sticks || !frame.sticks.length) return null;
    let best = null;
    let bestScore = -Infinity;
    for (const s of frame.sticks) {
      let score = (s.magnitude || 0) * 10;
      if (s.stickIndex === directionStick) score += 2;
      if (String(s.prefix || '').includes('virtual:p1-stick0')) score += 1;
      if (score > bestScore) { bestScore = score; best = s; }
    }
    return best;
  }

  const f2 = (v) => (Math.abs(v) < 0.005 ? '0.00' : Number(v).toFixed(2));

  class GraphView {
    constructor(container) {
      this.container = container;
      this.vals = new Map();
      this.actionChips = new Map();
      this._build();
    }

    _val(key, cls) {
      const node = el('span', { class: 'gval ' + (cls || ''), dataset: { k: key } }, '—');
      this.vals.set(key, node);
      return node;
    }

    _node(index, title, ...children) {
      return el('div', { class: 'gnode' }, [
        el('div', { class: 'gn-title' }, [el('span', { class: 'gn-idx' }, String(index)), title]),
        el('div', { class: 'gn-body' }, children)
      ]);
    }

    _build() {
      this.container.innerHTML = '';

      this.container.appendChild(this._node(1, '原始采样（轴/按钮）',
        this._val('rawAxes'), this._val('rawSources', 'muted')));

      this.container.appendChild(this._node(2, '逐轴校准归一化',
        this._val('normAxes'), this._val('calibState', 'muted')));

      this.container.appendChild(this._node(3, '轴交换 / 反向',
        this._val('axisFlags', 'muted'), this._val('transformed')));

      this.container.appendChild(this._node(4, '二维径向死区',
        this._val('dz'), this._val('radius'), this._val('magnitude', 'good')));

      this.container.appendChild(this._node(5, '方向分类（八方位）',
        this._val('sector', 'good'), this._val('dirBits')));

      this.container.appendChild(this._node(6, '来源 → 绑定解析',
        this._val('heldCount'), this._val('bindCount', 'muted')));

      const mergeBody = el('div', { class: 'gn-body' });
      for (const def of ACTION_DEFS) {
        const chip = el('span', { class: 'gval muted', dataset: { action: def.id }, style: { borderColor: def.color + '55' } },
          `${def.short} · 0`);
        this.actionChips.set(def.id, chip);
        mergeBody.appendChild(chip);
      }
      this.container.appendChild(this._node(7, '多来源持有对账（计数）', mergeBody));

      const finalBody = el('div', { class: 'gn-body' });
      for (const def of ACTION_DEFS) {
        const chip = el('span', { class: 'gval muted', dataset: { final: def.id } }, `○ ${def.short}`);
        chip.style.setProperty('--lc', def.color);
        this.actionChips.set('final:' + def.id, chip);
        finalBody.appendChild(chip);
      }
      this.container.appendChild(this._node(8, '最终动作（灯 / 方向指示）', finalBody));
    }

    _set(key, text, cls) {
      const node = this.vals.get(key);
      if (!node) return;
      if (node.textContent !== text) node.textContent = text;
      if (cls) { node.className = 'gval ' + cls; }
    }

    update(station, frame) {
      const opts = station.options;
      const s = pickStick(frame, opts.directionStick || 0);

      if (s) {
        const eccentric = Math.abs(s.xRaw) > 1.001 || Math.abs(s.yRaw) > 1.001;
        this._set('rawAxes', `X=${f2(s.xRaw)} Y=${f2(s.yRaw)}${eccentric ? ' ⚠超标准量程' : ''}`, eccentric ? 'warn' : '');
        this._set('normAxes', `nX=${f2(s.normX)} nY=${f2(s.normY)}`);
        const calReady = !!(s.calibratedX || s.calibratedY);
        this._set('calibState', calReady
          ? `已逐轴校准（X:${s.calibratedX ? '✓' : '—'} Y:${s.calibratedY ? '✓' : '—'}）`
          : '未校准（标准 [-1,1]）', calReady ? 'good' : 'muted');
        this._set('axisFlags', `交换XY:${opts.swapXY ? '开' : '关'} 反X:${opts.invertX ? '开' : '关'} 反Y:${opts.invertY ? '开' : '关'}`, 'muted');
        this._set('transformed', `T=(${f2(s.transformedX)}, ${f2(s.transformedY)})`);
        this._set('dz', `dz=${s.deadzone.toFixed(2)}`);
        this._set('radius', `r=${s.radiusAfterNormalize.toFixed(2)}`);
        this._set('magnitude', `|v|=${f2(s.magnitude)} ${s.active ? '●输出' : '○死区'}`, s.active ? 'good' : 'muted');
        this._set('sector', `${math.SECTOR_LABEL[s.sector] || s.sector} ${s.angleDeg}°`);
        this._set('dirBits', `上${s.up ? 1 : 0} 下${s.down ? 1 : 0} 左${s.left ? 1 : 0} 右${s.right ? 1 : 0}`, s.active ? 'good' : 'muted');
      } else {
        for (const k of ['rawAxes', 'normAxes', 'transformed', 'dz', 'radius', 'magnitude', 'sector', 'dirBits']) {
          this._set(k, k === 'dz' ? `dz=${(opts.deadzone || 0.18).toFixed(2)}` : '—', 'muted');
        }
        this._set('calibState', '无摇杆数据', 'muted');
        this._set('axisFlags', `交换XY:${opts.swapXY ? '开' : '关'} 反X:${opts.invertX ? '开' : '关'} 反Y:${opts.invertY ? '开' : '关'}`, 'muted');
      }

      const heldCount = (frame.heldSources || []).filter((x) => x.held).length;
      this._set('heldCount', `按住来源 ${heldCount} 个`);
      let bindCount = 0;
      for (const set of station.bindings.bindings.values()) bindCount += set.size;
      this._set('bindCount', `绑定规则 ${bindCount} 条`);

      for (const def of ACTION_DEFS) {
        const sources = station.actionSources(def.id);
        const mergeChip = this.actionChips.get(def.id);
        if (mergeChip) {
          mergeChip.textContent = `${def.short} · ${sources.length}`;
          mergeChip.className = 'gval ' + (sources.length ? 'good' : 'muted');
          mergeChip.title = sources.join('\n') || '无持有';
        }
        const finalChip = this.actionChips.get('final:' + def.id);
        if (finalChip) {
          const on = sources.length > 0;
          finalChip.textContent = `${on ? '●' : '○'} ${def.short}`;
          finalChip.className = 'gval ' + (on ? 'good' : 'muted');
          finalChip.style.boxShadow = on ? `0 0 10px ${def.color}88` : 'none';
          finalChip.style.borderColor = on ? def.color : '';
        }
      }
    }
  }

  TS.GraphView = { GraphView, pickStick };
})();
