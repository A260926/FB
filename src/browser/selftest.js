/*!
 * 页面内自检：运行 tests/core-cases.js 的同一套用例并渲染结果。
 */
(function () {
  'use strict';
  const TS = window.TS || (window.TS = {});
  const { el, $ } = TS.Dom;

  class SelfTestUI {
    constructor() {
      this.listEl = $('#selftestList');
      this.summaryEl = $('#selftestSummary');
      this.btn = $('#runSelfTestBtn');
      this.btn.addEventListener('click', () => this.run());
    }

    run() {
      this.summaryEl.textContent = '运行中…';
      this.summaryEl.className = 'selftest-summary';
      // 延迟一帧让“运行中”绘制
      setTimeout(() => {
        const report = TS.CoreCases.runCoreTests();
        this.summaryEl.textContent = `通过 ${report.passed}/${report.total}` + (report.failed ? ` · 失败 ${report.failed}` : ' · 全部通过');
        this.summaryEl.className = 'selftest-summary ' + (report.failed ? 'bad' : 'ok');
        this.listEl.innerHTML = '';
        for (const r of report.results) {
          const li = el('li', { class: 'st-case ' + (r.ok ? 'pass' : 'fail') }, [
            el('div', { class: 'st-title' }, [
              el('span', { class: 'st-mark' }, r.ok ? '✔' : '✖'),
              el('span', null, r.name),
              el('span', { class: 'st-ms' }, r.ms + 'ms')
            ]),
            r.ok ? null : el('p', { class: 'st-error' }, r.error + (r.stack ? '\n' + r.stack : ''))
          ]);
          this.listEl.appendChild(li);
        }
        return report;
      }, 20);
    }
  }

  TS.SelfTestUI = { SelfTestUI };
})();
