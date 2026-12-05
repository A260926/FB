/*! 浏览器端自检运行器：在应用内“逻辑自检”弹窗与 selfcheck.html 中复用 scenarios.js。 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) module.exports = factory();
  else root.StereoSelfTest = factory();
})(typeof self !== 'undefined' ? self : (typeof globalThis !== 'undefined' ? globalThis : this), function () {
  'use strict';

  function runAll(Core, Scenarios) {
    const scenarios = Scenarios.createScenarios(Core);
    const results = [];
    for (const sc of scenarios) {
      const t0 = (typeof performance !== 'undefined' && performance.now) ? performance.now() : Date.now();
      try {
        sc.fn();
        const t1 = (typeof performance !== 'undefined' && performance.now) ? performance.now() : Date.now();
        results.push({ name: sc.name, ok: true, ms: Math.round(t1 - t0), error: null });
      } catch (e) {
        results.push({ name: sc.name, ok: false, ms: 0, error: String(e && e.message ? e.message : e) });
      }
    }
    const passed = results.filter((r) => r.ok).length;
    return { results, passed, failed: results.length - passed, total: results.length };
  }

  function renderInto(container, report) {
    container.innerHTML = '';
    const summary = document.createElement('div');
    summary.className = 'selftest-summary ' + (report.failed === 0 ? 'ok' : 'bad');
    summary.textContent = (report.failed === 0
      ? '✅ 全部 ' + report.total + ' 组逻辑测试通过（旋转不变 / 交换反转 / 远端分层 / 失去手性 / 撤销身份恢复 / 保存重走）'
      : '❌ ' + report.failed + ' / ' + report.total + ' 组失败');
    container.appendChild(summary);
    const list = document.createElement('ul');
    list.className = 'selftest-list';
    for (const r of report.results) {
      const li = document.createElement('li');
      li.className = r.ok ? 'st-ok' : 'st-bad';
      const head = document.createElement('div');
      head.className = 'st-head';
      head.textContent = (r.ok ? 'PASS  ' : 'FAIL  ') + r.name + (r.ok ? '  (' + r.ms + 'ms)' : '');
      li.appendChild(head);
      if (!r.ok) {
        const pre = document.createElement('pre');
        pre.className = 'st-error';
        pre.textContent = r.error;
        li.appendChild(pre);
      }
      list.appendChild(li);
    }
    container.appendChild(list);
  }

  return { runAll, renderInto };
});
