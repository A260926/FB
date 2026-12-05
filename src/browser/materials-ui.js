/*!
 * 训练材料页：渲染四份材料卡（偏心摇杆 / 多来源同按 / 槽位复用 / 重绑收尾）。
 * “运行验证”在全新 Station 上同步执行脚本与断言；
 * “播放材料”创建隔离 Station，由 app 主循环按真实时间应用脚本步骤并驱动全部视图，
 * 播完后用同一脚本的 verify 在播放实例上给出结果。
 */
(function () {
  'use strict';
  const TS = window.TS || (window.TS = {});
  const { el, $, toast } = TS.Dom;
  const Scenarios = TS.Scenarios;

  /** 定时材料播放器：按脚本 t(ms) 应用步骤，并记录 checkpoint 供 verify。 */
  class ScenarioPlayer {
    constructor(scenario, station) {
      this.scenario = scenario;
      this.station = station;
      this.ctx = { sessions: {}, points: {}, checkpoints: [] };
      this.steps = scenario.script.slice().sort((a, b) => (a.t || 0) - (b.t || 0));
      this.applied = 0;
      this.start = null;
      this.finished = false;
      this.result = null;
    }

    update(nowMs) {
      if (this.finished) return;
      if (this.start == null) this.start = nowMs;
      const elapsed = nowMs - this.start;
      while (this.applied < this.steps.length && (this.steps[this.applied].t || 0) <= elapsed) {
        const step = this.steps[this.applied];
        Scenarios.applyStep(this.station, step, this.ctx);
        const frame = this.station.tick(step.t || 0);
        const record = { t: step.t || 0, step, frame, active: this.station.holds.snapshot(), devices: this.station.devices.list().map((s) => ({ slot: s.slot, namespace: s.namespace, generation: s.generation })) };
        this.ctx.checkpoints.push(record);
        if (step.checkpoint) this.ctx.points[step.checkpoint] = record;
        this.applied++;
      }
      if (elapsed >= this.scenario.durationMs + 250) this.finish();
    }

    finish() {
      if (this.finished) return;
      this.finished = true;
      try {
        const results = this.scenario.verify(this.station, this.ctx) || [];
        this.result = {
          id: this.scenario.id,
          results,
          passed: results.filter((r) => r.ok).length,
          failed: results.filter((r) => !r.ok).length,
          allOk: results.length > 0 && results.every((r) => r.ok)
        };
      } catch (err) {
        this.result = { id: this.scenario.id, results: [{ name: '验证异常', ok: false, detail: String(err) }], passed: 0, failed: 1, allOk: false };
      }
      if (this.onFinish) this.onFinish(this.result);
    }
  }

  class MaterialsUI {
    constructor(container, app) {
      this.container = container;
      this.app = app;
      this.cards = new Map();
      this._render();
      this._loadFixturePreview();
    }

    _render() {
      this.container.innerHTML = '';
      for (const sc of Scenarios.SCENARIOS) {
        const verifyBox = el('div', { class: 'mc-verify hidden' });
        const status = el('span', { class: 'mc-status' });
        const playBtn = el('button', {
          class: 'btn btn-primary',
          onclick: () => this.play(sc)
        }, '▶ 播放材料');
        const verifyBtn = el('button', {
          class: 'btn',
          onclick: () => this.verify(sc, verifyBox, status)
        }, '✓ 运行验证');
        const card = el('article', { class: 'card material-card', dataset: { id: sc.id } }, [
          el('div', { style: { display: 'flex', gap: '12px', alignItems: 'center' } }, [
            el('div', { class: 'mc-icon' }, sc.icon),
            el('div', { style: { minWidth: 0 } }, [
              el('h2', null, [sc.title, el('span', { class: 'tag tag-blue' }, sc.tag)]),
              el('div', { class: 'mc-playing', dataset: { playing: '1' } })
            ])
          ]),
          el('p', { class: 'mc-summary' }, sc.summary),
          el('ul', { class: 'mc-observe' }, sc.observe.map((o) => el('li', null, o))),
          el('details', { style: { fontSize: '0.76rem', color: 'var(--muted)' } }, [
            el('summary', { style: { cursor: 'pointer' } }, '查看公开输入约定 fixtures/sample.json'),
            el('pre', { class: 'fixture-pre', style: { fontFamily: 'var(--mono)', background: '#0a1120', border: '1px solid var(--border-soft)', borderRadius: '8px', padding: '10px', overflowX: 'auto', marginTop: '6px' } },
              JSON.stringify(Scenarios.FIXTURE_SAMPLE, null, 2))
          ]),
          el('div', { class: 'mc-actions' }, [playBtn, verifyBtn, status]),
          verifyBox
        ]);
        this.container.appendChild(card);
        this.cards.set(sc.id, { card, playBtn, verifyBox, status, playingLabel: card.querySelector('[data-playing]') });
      }
    }

    async _loadFixturePreview() {
      try {
        const res = await fetch('fixtures/sample.json', { cache: 'no-store' });
        if (!res.ok) return;
        const text = await res.text();
        for (const refs of this.cards.values()) {
          const pre = refs.card.querySelector('.fixture-pre');
          if (pre) pre.textContent = JSON.stringify(JSON.parse(text), null, 2);
        }
      } catch (_) { /* file:// 或离线直开时使用内嵌常量 */ }
    }

    play(sc) {
      const refs = this.cards.get(sc.id);
      if (refs) {
        refs.playingLabel.textContent = '● 正在播放…';
        refs.status.textContent = '';
        refs.status.className = 'mc-status';
        refs.verifyBox.classList.add('hidden');
      }
      this.app.startMaterial(sc, (result) => this._showResult(sc.id, result, true));
      toast(`开始播放材料：${sc.title}（在“训练台”查看）`, 'ok');
    }

    verify(sc, box, status) {
      status.textContent = '验证中…';
      status.className = 'mc-status';
      // 让浏览器先绘制一帧状态
      setTimeout(() => {
        const result = Scenarios.runScenarioVerification(sc);
        this._renderChecks(box, result.results);
        box.classList.remove('hidden');
        status.textContent = result.allOk ? `✓ ${result.passed}/${result.results.length} 全部通过` : `✗ ${result.failed} 条失败`;
        status.className = 'mc-status ' + (result.allOk ? 'ok' : 'bad');
      }, 30);
    }

    showPlaybackResult(id, result) {
      this._showResult(id, result, true);
    }

    _showResult(id, result, fromPlayback) {
      const refs = this.cards.get(id);
      if (!refs) return;
      refs.playingLabel.textContent = '';
      this._renderChecks(refs.verifyBox, result.results);
      refs.verifyBox.classList.remove('hidden');
      refs.status.textContent = result.allOk ? `✓ 播放验证 ${result.passed}/${result.results.length}` : `✗ 播放验证 ${result.failed} 失败`;
      refs.status.className = 'mc-status ' + (result.allOk ? 'ok' : 'bad');
      if (fromPlayback) {
        toast(result.allOk ? `材料「${this._title(id)}」播放结束：全部断言通过` : `材料「${this._title(id)}」有断言失败，见材料卡`, result.allOk ? 'ok' : 'err');
      }
    }

    _title(id) { return (Scenarios.SCENARIOS.find((s) => s.id === id) || {}).title || id; }

    _renderChecks(box, results) {
      box.innerHTML = '';
      for (const r of results) {
        const row = el('div', { class: 'mc-check ' + (r.ok ? 'pass' : 'fail') }, [
          el('span', { class: 'mc-mark' }, r.ok ? '✓' : '✗'),
          el('div', null, [el('span', null, r.name), r.detail ? el('span', { class: 'mc-detail' }, r.detail) : null])
        ]);
        box.appendChild(row);
      }
    }
  }

  TS.MaterialsUI = { MaterialsUI, ScenarioPlayer };
})();
