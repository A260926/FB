/*!
 * 离线布光练习台 —— 页面交互（原生 JavaScript，无框架、无外部请求）
 * 依赖 js/model.js 提供的 window.LightBench（Node 下亦可用 require）。
 */
(function () {
  'use strict';

  var B = window.LightBench;
  if (!B) {
    document.addEventListener('DOMContentLoaded', function () {
      document.body.insertAdjacentHTML('beforeend',
        '<p style="padding:2rem;text-align:center;color:#b00020">模型模块 js/model.js 未能加载，请确认文件与 index.html 在同一目录结构中。</p>');
    });
    return;
  }

  /* ---------------- 小工具 ---------------- */
  function clone(o) { return JSON.parse(JSON.stringify(o)); }
  function $(id) { return document.getElementById(id); }
  function esc(s) {
    return String(s == null ? '' : s).replace(/[&<>"']/g, function (c) {
      return { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c];
    });
  }
  function clamp01(v) { return Math.max(0, Math.min(1, v)); }
  function pct(x) { return (x * 100).toFixed(1) + '%'; }

  var CHANNEL_META = {
    shutterS: { row: 'ambient', tag: 'tag-ambient', color: 'var(--amb)' },
    apertureA: { row: 'both', tag: 'tag-both', color: 'var(--comp)' },
    isoI: { row: 'both', tag: 'tag-both', color: 'var(--comp)' },
    ndD: { row: 'both', tag: 'tag-both', color: 'var(--comp)' },
    flashP: { row: 'flash', tag: 'tag-flash', color: 'var(--fla)' }
  };
  function ruleClass(key) {
    if (key === 'shutterS') return 'r-amb';
    if (key === 'flashP') return 'r-fla';
    return 'r-both';
  }
  function emptyLocks() {
    return { shutterS: false, apertureA: false, isoI: false, ndD: false, flashP: false };
  }

  /* ---------------- 运行状态 ---------------- */
  var meter = clone(B.BACKLIT_PORTRAIT.meter);
  var state = clone(B.BACKLIT_PORTRAIT.state);
  var locks = emptyLocks();
  var before = clone(state);                 // 『前』对照基准，初始 = 逆光预设
  var targetMode = 'before';                  // 'before' | 'manual'
  var manualTargetD3 = 3;                     // 手动目标合成档坐标 D3（D = log2 C）
  var leverChoice = 'auto';                  // 'auto' 或某个未锁定 key

  var rowRefs = {};
  var teacherRefs = {};

  /* ================================================================
   * 教师测光控件
   * ================================================================ */
  function makeSelect(items, current) {
    var sel = document.createElement('select');
    items.forEach(function (it) {
      var opt = document.createElement('option');
      opt.value = String(it.value);
      opt.textContent = it.label;
      if (Number(it.value) === Number(current)) opt.selected = true;
      sel.appendChild(opt);
    });
    return sel;
  }

  function shutterItems(maxS) {
    var arr = [];
    for (var s = B.SHUTTER_MIN; s <= maxS; s++) arr.push({ value: s, label: B.shutterLabel(s) });
    return arr;
  }
  function apertureItems() {
    var arr = [];
    for (var a = B.APERTURE_MIN; a <= B.APERTURE_MAX; a++) arr.push({ value: a, label: B.apertureLabel(a) });
    return arr;
  }
  function isoItems() {
    var arr = [];
    for (var i = B.ISO_MIN; i <= B.ISO_MAX; i++) arr.push({ value: i, label: B.isoLabel(i) });
    return arr;
  }

  function buildTeacherControls() {
    var ambBox = $('ambient-ref-controls');
    ambBox.innerHTML = '';
    teacherRefs.ambShutter = addRefField(ambBox, '环境光测光快门',
      makeSelect(shutterItems(24), meter.ambient.shutterS), 'amb-shutter');
    teacherRefs.ambAperture = addRefField(ambBox, '环境光测光光圈',
      makeSelect(apertureItems(), meter.ambient.apertureA), 'amb-aperture');
    teacherRefs.ambIso = addRefField(ambBox, '测光基准 ISO',
      makeSelect(isoItems(), meter.ambient.isoI), 'amb-iso');

    var flaBox = $('flash-ref-controls');
    flaBox.innerHTML = '';
    teacherRefs.flaAperture = addRefField(flaBox, '闪光测光光圈（全功率）',
      makeSelect(apertureItems(), meter.flash.apertureA), 'fla-aperture');
    teacherRefs.flaIso = addRefField(flaBox, '闪光测光基准 ISO',
      makeSelect(isoItems(), meter.flash.isoI), 'fla-iso');
    var staticField = document.createElement('div');
    staticField.className = 'ref-field';
    staticField.innerHTML = '<label>闪光功率基准</label><div class="ref-static">1/1 全功率（固定）</div>';
    flaBox.appendChild(staticField);

    var syncSel = $('sync-select');
    syncSel.innerHTML = '';
    B.SYNC_OPTIONS.forEach(function (o) {
      var opt = document.createElement('option');
      opt.value = String(o.s);
      opt.textContent = o.label;
      if (o.s === meter.syncS) opt.selected = true;
      syncSel.appendChild(opt);
    });
    teacherRefs.sync = syncSel;

    teacherRefs.ambShutter.addEventListener('change', function () {
      meter.ambient.shutterS = Number(this.value); renderAll();
    });
    teacherRefs.ambAperture.addEventListener('change', function () {
      meter.ambient.apertureA = Number(this.value); renderAll();
    });
    teacherRefs.ambIso.addEventListener('change', function () {
      meter.ambient.isoI = Number(this.value); renderAll();
    });
    teacherRefs.flaAperture.addEventListener('change', function () {
      meter.flash.apertureA = Number(this.value); renderAll();
    });
    teacherRefs.flaIso.addEventListener('change', function () {
      meter.flash.isoI = Number(this.value); renderAll();
    });
    teacherRefs.sync.addEventListener('change', function () {
      meter.syncS = Number(this.value);
      state = B.clampState(state, meter);   // 同步上限收紧时强制钳制快门
      syncTeacherControls();
      renderAll();
    });
  }

  function addRefField(box, labelText, selectEl, id) {
    var field = document.createElement('div');
    field.className = 'ref-field';
    var lab = document.createElement('label');
    lab.textContent = labelText;
    selectEl.id = id;
    field.appendChild(lab);
    field.appendChild(selectEl);
    box.appendChild(field);
    return selectEl;
  }

  function syncTeacherControls() {
    teacherRefs.ambShutter.value = String(meter.ambient.shutterS);
    teacherRefs.ambAperture.value = String(meter.ambient.apertureA);
    teacherRefs.ambIso.value = String(meter.ambient.isoI);
    teacherRefs.flaAperture.value = String(meter.flash.apertureA);
    teacherRefs.flaIso.value = String(meter.flash.isoI);
    teacherRefs.sync.value = String(meter.syncS);
    var chip = document.querySelector('.chip-blue');
    if (chip) chip.textContent = '快门 ≤ 同步 ' + B.shutterLabel(meter.syncS) + '';
  }

  function renderTeacherSummary() {
    $('ambient-meter-summary').innerHTML =
      '老师环境光测光推荐：<b>' + esc(B.shutterLabel(meter.ambient.shutterS)) + ' · ' +
      esc(B.apertureLabel(meter.ambient.apertureA)) + '</b>，测光基准 <b>' +
      esc(B.isoLabel(meter.ambient.isoI)) + '</b>。学员设定与该基准一致时，<b>ΔA = 0.00 档</b>。';
    $('flash-meter-summary').innerHTML =
      '老师闪光测光：功率基准 <b>1/1</b>、<b>' + esc(B.isoLabel(meter.flash.isoI)) +
      '</b>、无减光镜时，闪光测光表读数 <b>' + esc(B.apertureLabel(meter.flash.apertureA)) +
      '</b>。学员设定与该基准一致时 <b>ΔF = 0.00 档</b>；快门速度在同步范围内不影响闪光。';
  }

  /* ================================================================
   * ② 学员滑杆行
   * ================================================================ */
  function buildParamRows() {
    var wrap = $('param-rows');
    wrap.innerHTML = '';
    B.PARAM_KEYS.forEach(function (key) {
      var meta = B.KEY_META[key];
      var cm = CHANNEL_META[key];
      var row = document.createElement('div');
      row.className = 'param-row';
      row.dataset.key = key;
      row.dataset.channel = cm.row;
      row.innerHTML =
        '<div class="param-head">' +
          '<div class="param-title">' +
            '<span class="param-name">' + esc(meta.name) + '</span>' +
            '<span class="chan-tag ' + cm.tag + '">' + esc(meta.effect) + '</span>' +
          '</div>' +
          '<button class="lock-btn" type="button" aria-pressed="false" ' +
            'title="锁定后滑杆禁用，自动补偿不会改动该参数">🔓 锁定</button>' +
        '</div>' +
        '<div class="param-control">' +
          '<input class="slider" type="range" step="1" aria-label="' + esc(meta.name) + '">' +
          '<div class="param-value">' +
            '<span class="value-text"></span>' +
            '<span class="value-sub"></span>' +
          '</div>' +
        '</div>' +
        '<div class="param-scale"><span class="scale-min"></span><span class="scale-max"></span></div>';
      wrap.appendChild(row);

      var input = row.querySelector('.slider');
      input.style.setProperty('--track-color', cm.color);
      var lockBtn = row.querySelector('.lock-btn');
      var refs = {
        row: row,
        input: input,
        valueText: row.querySelector('.value-text'),
        valueSub: row.querySelector('.value-sub'),
        lockBtn: lockBtn,
        scaleMin: row.querySelector('.scale-min'),
        scaleMax: row.querySelector('.scale-max')
      };
      rowRefs[key] = refs;

      input.addEventListener('input', function () {
        if (locks[key]) return;
        var range = B.rangeOf(key, meter);
        state[key] = B.clampInt(this.value, range[0], range[1]);
        clearResult();
        renderAll();
      });
      lockBtn.addEventListener('click', function () {
        locks[key] = !locks[key];
        if (leverChoice === key && locks[key]) leverChoice = 'auto';
        clearResult();
        renderAll();
      });
    });
  }

  function refreshParamRow(key) {
    var r = rowRefs[key];
    var meta = B.KEY_META[key];
    var range = B.rangeOf(key, meter);
    var lo = range[0], hi = range[1];
    if (state[key] < lo || state[key] > hi) state[key] = B.clampState(state, meter)[key];

    r.input.min = String(lo);
    r.input.max = String(hi);
    r.input.value = String(state[key]);
    var fill = ((state[key] - lo) / (hi - lo)) * 100;
    r.input.style.setProperty('--fill', fill.toFixed(2) + '%');
    r.input.setAttribute('aria-valuetext', meta.label(state[key]));

    r.valueText.textContent = meta.label(state[key]);
    r.valueSub.textContent = '整数坐标 ' + key + '=' + state[key] + ' · 每格 1/3 档';

    r.scaleMin.textContent = meta.label(lo);
    r.scaleMax.textContent = key === 'shutterS'
      ? '同步上限 ' + B.shutterLabel(hi)
      : meta.label(hi);

    var locked = !!locks[key];
    r.row.classList.toggle('is-locked', locked);
    r.input.disabled = locked;
    r.lockBtn.setAttribute('aria-pressed', String(locked));
    r.lockBtn.textContent = locked ? '🔒 已锁定' : '🔓 锁定';
    r.lockBtn.title = locked ? '已锁定：滑杆禁用，自动补偿不会改动它（点击解锁）'
                            : '锁定该参数：自动补偿不得改动它';
  }

  /* ================================================================
   * ③ 分量卡片 / 合成读数 / SVG 示意图
   * ================================================================ */
  function verdictText(d3, label) {
    var lin = B.pow2Third(d3);
    if (d3 === 0) {
      return '相对老师' + label + '测光值为 0 档：当前设置恰好按测光基准曝光（L=' + lin.toFixed(3) + '）。';
    }
    var dir = d3 > 0 ? '偏亮（过曝方向）' : '偏暗（欠曝方向）';
    return '相对老师' + label + '测光值 ' + B.formatThirdStops(d3) +
      '，线性倍率 L=' + lin.toFixed(3) + '，该分量' + dir + '。';
  }

  function renderComponents(ev) {
    $('comp-cards').innerHTML =
      '<article class="comp-card amb">' +
        '<h3><span class="dot dot-amb"></span>环境光分量 A' +
          '<span class="chan-tag-inline">快门 · 光圈 · ISO · ND</span></h3>' +
        '<div class="big-stop">' + B.formatStops(ev.ambientStops) + '</div>' +
        '<div class="comp-line">线性亮度 L<sub>A</sub> = <b>' + ev.ambientLinear.toFixed(3) + '</b>' +
          '（档差坐标 dA3=' + ev.dA3 + '）</div>' +
        '<div class="share-track"><span class="share-fill amb" style="width:' + (ev.ambientShare * 100).toFixed(2) + '%"></span></div>' +
        '<div class="comp-share">占合成线性和 <b>' + pct(ev.ambientShare) + '</b></div>' +
        '<p class="comp-explain">' + esc(verdictText(ev.dA3, '环境光')) + '</p>' +
      '</article>' +
      '<div class="comp-op" aria-hidden="true">＋</div>' +
      '<article class="comp-card fla">' +
        '<h3><span class="dot dot-fla"></span>闪光分量 F' +
          '<span class="chan-tag-inline">光圈 · ISO · ND · 功率</span></h3>' +
        '<div class="big-stop">' + B.formatStops(ev.flashStops) + '</div>' +
        '<div class="comp-line">线性亮度 L<sub>F</sub> = <b>' + ev.flashLinear.toFixed(3) + '</b>' +
          '（档差坐标 dF3=' + ev.dF3 + '）</div>' +
        '<div class="share-track"><span class="share-fill fla" style="width:' + (ev.flashShare * 100).toFixed(2) + '%"></span></div>' +
        '<div class="comp-share">占合成线性和 <b>' + pct(ev.flashShare) + '</b></div>' +
        '<p class="comp-explain">' + esc(verdictText(ev.dF3, '闪光')) + '</p>' +
      '</article>';

    $('cv-eq').textContent =
      'C = L_A + L_F = ' + ev.ambientLinear.toFixed(3) + ' + ' + ev.flashLinear.toFixed(3) +
      ' = ' + ev.combinedLinear.toFixed(3) + '  →  Δ合成 = log₂ C = ' +
      ev.combinedStops.toFixed(2) + ' 档';
    $('cv-c-stop').textContent = B.formatStops(ev.combinedStops);

    var note;
    var sa = ev.ambientShare;
    if (Math.abs(sa - 0.5) < 0.06) {
      note = '两路大致等亮：各自在线性域为 1 时相加 C=2，合成比单路测光基准亮 1.00 档——注意是线性相加，不是档数相加。';
    } else if (sa >= 0.7) {
      note = '合成以环境光为主（占 ' + pct(sa) + '）：快门等环境光变量决定整体基调，闪光主要承担正面补光。';
    } else if (sa <= 0.3) {
      note = '合成以闪光为主（占 ' + pct(1 - sa) + '）：闪光功率 / 光圈 / ISO / ND 决定主体亮度，环境光只塑造背景与轮廓。';
    } else {
      note = '两路共同构成合成亮度（环境占 ' + pct(sa) + '、闪光占 ' + pct(1 - sa) + '）：调节任一路都会改变总和与比例。';
    }
    $('cv-c-note').textContent = note;

    $('stack-a').style.width = (ev.ambientShare * 100).toFixed(2) + '%';
    $('stack-f').style.width = (ev.flashShare * 100).toFixed(2) + '%';
    $('stack-a-pct').textContent = pct(ev.ambientShare);
    $('stack-f-pct').textContent = pct(ev.flashShare);
  }

  function renderScene(ev) {
    var da = ev.ambientStops, df = ev.flashStops;
    var ambVis = clamp01((da + 3) / 6);           // -3 档->0，0->0.5，+3->1
    var flaVis = clamp01((df + 2) / 5);           // -2 档->0，0->0.4，+3->1

    setOpacity('ambient-veil-dark', clamp01(-da / 4) * 0.52);
    setOpacity('ambient-veil-light', clamp01(da / 4) * 0.28);
    setOpacity('sun-group', 0.3 + 0.7 * ambVis);
    setOpacity('flash-subject', 0.12 + 0.78 * flaVis);
    setOpacity('flash-glow', 0.05 + 0.4 * flaVis);
    setOpacity('flash-icon', 0.38 + 0.62 * flaVis);

    $('scene-a-value').textContent = 'ΔA ' + B.formatStops(da);
    $('scene-f-value').textContent = 'ΔF ' + B.formatStops(df);
  }
  function setOpacity(id, v) {
    var node = $(id);
    if (node) node.setAttribute('opacity', v.toFixed(3));
  }

  /* ================================================================
   * ④ 前后对照
   * ================================================================ */
  function compareBarRow(tag, ev, cls) {
    return '<div class="cmp-bar-row">' +
      '<span class="cmp-bar-tag ' + cls + '">' + tag + '</span>' +
      '<div class="cmp-stack">' +
        '<div class="seg-amb" style="width:' + (ev.ambientShare * 100).toFixed(2) + '%" ' +
          'title="环境光 L_A=' + ev.ambientLinear.toFixed(3) + '"></div>' +
        '<div class="seg-fla" style="width:' + (ev.flashShare * 100).toFixed(2) + '%" ' +
          'title="闪光 L_F=' + ev.flashLinear.toFixed(3) + '"></div>' +
      '</div>' +
      '<span class="cmp-bar-c">C=' + ev.combinedLinear.toFixed(3) + ' · ' +
        B.formatStops(ev.combinedStops) + '</span>' +
    '</div>';
  }

  function paramCompareRow(key) {
    var meta = B.KEY_META[key];
    var b = before[key], c = state[key];
    var changed = b !== c;
    var delta;
    if (!changed) {
      delta = '<span class="cell-delta delta-flat">未变</span>';
    } else {
      var diff = c - b;
      delta = '<span class="cell-delta" style="color:var(--comp)">' +
        (diff > 0 ? '+' : '') + diff + ' 格（' + B.formatThirdStops(diff) + '坐标）</span>';
    }
    return '<tr>' +
      '<td>' + esc(meta.name) + '<span class="tag-rule ' + ruleClass(key) + '">' + esc(meta.effect) + '</span></td>' +
      '<td class="cell-before">' + esc(meta.label(b)) + '</td>' +
      '<td class="cell-after">' + esc(meta.label(c)) + (locks[key] ? ' 🔒' : '') + '</td>' +
      '<td>' + delta + '</td>' +
    '</tr>';
  }

  function metricRow(name, bText, cText, changeText, changeClass) {
    return '<tr>' +
      '<td>' + name + '</td>' +
      '<td class="cell-before">' + bText + '</td>' +
      '<td class="cell-after">' + cText + '</td>' +
      '<td class="cell-delta ' + (changeClass || '') + '">' + changeText + '</td>' +
    '</tr>';
  }

  function renderCompare(evNow, evBefore) {
    $('before-meta').textContent =
      '『前』基准参数：' + B.shutterLabel(before.shutterS) + ' · ' + B.apertureLabel(before.apertureA) +
      ' · ' + B.isoLabel(before.isoI) + ' · ND ' + (before.ndD / 3).toFixed(before.ndD % 3 === 0 ? 0 : 1) +
      ' 档 · 闪光 ' + B.flashLabel(before.flashP).split('（')[0];

    $('compare-bars').innerHTML =
      compareBarRow('『前』', evBefore, 'is-before') + compareBarRow('当前', evNow, '');

    var rows = ['<tr class="row-group"><td colspan="4">参数设定对照（滑杆 1 格 = 1/3 档；🔒 为锁定项）</td></tr>'];
    B.PARAM_KEYS.forEach(function (k) { rows.push(paramCompareRow(k)); });

    rows.push('<tr class="row-group"><td colspan="4">亮度分量与合成（整数坐标 → 线性 → 线性相加 → 档差）</td></tr>');

    var dAChange = evNow.dA3 - evBefore.dA3;
    var dFChange = evNow.dF3 - evBefore.dF3;
    rows.push(metricRow(
      '环境光分量 ΔA / L_A',
      B.formatThirdStops(evBefore.dA3) + ' <small>(' + evBefore.ambientLinear.toFixed(3) + ')</small>',
      B.formatThirdStops(evNow.dA3) + ' <small>(' + evNow.ambientLinear.toFixed(3) + ')</small>',
      dAChange === 0 ? '未变' : B.formatThirdStops(dAChange),
      dAChange > 0 ? 'delta-up' : dAChange < 0 ? 'delta-down' : 'delta-flat'
    ));
    rows.push(metricRow(
      '闪光分量 ΔF / L_F',
      B.formatThirdStops(evBefore.dF3) + ' <small>(' + evBefore.flashLinear.toFixed(3) + ')</small>',
      B.formatThirdStops(evNow.dF3) + ' <small>(' + evNow.flashLinear.toFixed(3) + ')</small>',
      dFChange === 0 ? '未变' : B.formatThirdStops(dFChange),
      dFChange > 0 ? 'delta-up' : dFChange < 0 ? 'delta-down' : 'delta-flat'
    ));
    rows.push(metricRow(
      '合成线性 C = L_A + L_F',
      evBefore.combinedLinear.toFixed(3),
      evNow.combinedLinear.toFixed(3),
      'ΔC=' + (evNow.combinedLinear - evBefore.combinedLinear).toFixed(3),
      Math.abs(evNow.combinedLinear - evBefore.combinedLinear) < 1e-12 ? 'delta-flat' : ''
    ));
    var dC = evNow.combinedStops - evBefore.combinedStops;
    rows.push(metricRow(
      '合成档差 Δ合成 = log₂ C',
      B.formatStops(evBefore.combinedStops),
      B.formatStops(evNow.combinedStops),
      Math.abs(dC) < 1e-9 ? '未变' : B.formatStops(dC),
      dC > 1e-9 ? 'delta-up' : dC < -1e-9 ? 'delta-down' : 'delta-flat'
    ));
    rows.push(metricRow(
      '当前相对『前』的合成变化',
      '—',
      B.formatStops(B.stopDelta(evNow.combinedLinear, evBefore.combinedLinear)),
      '线性比值 ' + (evNow.combinedLinear / evBefore.combinedLinear).toFixed(3) + '×',
      ''
    ));
    $('compare-body').innerHTML = rows.join('');
  }

  /* ================================================================
   * ⑤ 锁定说明 + 补偿规划 / 执行
   * ================================================================ */
  function currentTargetLinear() {
    if (targetMode === 'manual') return B.pow2Third(manualTargetD3);
    return B.evaluate(before, meter).combinedLinear;
  }

  function renderFreedom() {
    var sum = B.freedomSummary(locks);
    var html = '<div class="freedom-row"><span class="freedom-label">已锁定</span><div class="freedom-chips">';
    if (sum.locked.length === 0) {
      html += '<span class="freedom-empty">无锁定项 —— 五个参数都是可用于补偿的自由量</span>';
    } else {
      sum.locked.forEach(function (f) {
        html += '<span class="f-chip locked"><span class="lock-ico">🔒</span><span>' + esc(f.name) +
          '</span><span class="f-eff">' + esc(f.effect) + ' · 补偿不改动</span></span>';
      });
    }
    html += '</div></div><div class="freedom-row"><span class="freedom-label">自由量</span><div class="freedom-chips">';
    sum.free.forEach(function (f) {
      html += '<span class="f-chip free"><span>' + esc(f.name) + '</span><span class="f-eff">' + esc(f.effect) + '</span></span>';
    });
    html += '</div></div>';
    $('freedom-list').innerHTML = html;
  }

  function renderLeverSelect() {
    var sel = $('lever-select');
    if (leverChoice !== 'auto' && locks[leverChoice]) leverChoice = 'auto';
    var html = '<option value="auto">自动：在所有自由量中选合成残差最小者</option>';
    B.PARAM_KEYS.forEach(function (key) {
      if (locks[key]) return;
      var meta = B.KEY_META[key];
      html += '<option value="' + key + '">' + esc(meta.name) + '（' + esc(meta.effect) + '）</option>';
    });
    sel.innerHTML = html;
    sel.value = leverChoice;
  }

  function syncTargetControls() {
    var radios = document.querySelectorAll('input[name="target-mode"]');
    radios.forEach(function (r) { r.checked = (r.value === targetMode); });
    var range = $('target-range');
    range.value = String(manualTargetD3);
    updateTargetValue();
  }

  function updateTargetValue() {
    if (targetMode === 'manual') {
      $('target-value').textContent = 'D*=' + B.formatStops(manualTargetD3 / 3) +
        ' · C*=' + B.pow2Third(manualTargetD3).toFixed(3);
    } else {
      var c = B.evaluate(before, meter).combinedLinear;
      $('target-value').textContent = '目标 = 『前』合成 C*=' + c.toFixed(3);
    }
  }

  function renderCompensation() {
    renderFreedom();
    renderLeverSelect();
    syncTargetControls();

    var targetC = currentTargetLinear();
    var plan = B.planCompensation({
      state: state, meter: meter, lever: leverChoice,
      targetLinear: targetC, locks: locks
    });
    var pv = $('comp-preview');
    if (!plan.ok) {
      pv.innerHTML = '<span class="pv-near">补偿规划不可用：' + esc(plan.reason) +
        '（请至少保留一个未锁定参数，或改选其他杠杆）。</span>';
      return;
    }
    var meta = B.KEY_META[plan.lever];
    var moveText = plan.movedSteps === 0
      ? '当前网格位置已最接近目标（无需移动）'
      : '从 <b>' + esc(meta.label(plan.from)) + '</b> 调到 <b>' + esc(meta.label(plan.to)) +
        '</b>（' + plan.movedSteps + ' 格）';
    pv.innerHTML =
      '补偿预览：杠杆 <b>' + esc(plan.leverName) + '</b>（' + esc(meta.effect) + '）—— ' + moveText +
      '；合成 C：' + plan.before.combinedLinear.toFixed(3) + ' → <b>' +
      plan.after.combinedLinear.toFixed(3) + '</b>，目标 C*=' + targetC.toFixed(3) +
      '；残差 <span class="pv-resid ' + (plan.exact ? 'pv-ok' : 'pv-near') + '">' +
      B.formatStops(plan.residualStops) + '</span> ' +
      (plan.exact ? '（1/3 档网格精确命中）' : '（1/3 档网格就近取值，不伪造精确）');
  }

  function showResultBox(kind, title, bodyHtml) {
    $('comp-result').innerHTML =
      '<div class="result-box ' + kind + '"><h4>' + title + '</h4>' + bodyHtml + '</div>';
  }
  function clearResult() { $('comp-result').innerHTML = ''; }

  function showCompResult(plan, extraHtml) {
    var meta = B.KEY_META[plan.lever];
    var lockedNames = plan.lockedKeys.map(function (k) { return B.KEY_META[k].name; });
    var freeText = plan.freeKeys.map(function (k) {
      return B.KEY_META[k].name + '（' + B.KEY_META[k].effect + '）';
    }).join('；');
    var title = plan.exact
      ? '✅ 自动补偿已执行 · 精确命中目标网格'
      : '✅ 自动补偿已执行 · 1/3 档网格就近补偿';
    var body =
      '<ul>' +
        '<li>改动杠杆：<b>' + esc(plan.leverName) + '</b>（' + esc(meta.effect) + '）：' +
          esc(meta.label(plan.from)) + ' → <b>' + esc(meta.label(plan.to)) + '</b></li>' +
        '<li>合成亮度：C ' + plan.before.combinedLinear.toFixed(3) + ' → <b>' +
          plan.after.combinedLinear.toFixed(3) + '</b>；目标 C*=' + plan.targetLinear.toFixed(3) +
          '；残差 <span class="mono">' + B.formatStops(plan.residualStops) + '</span></li>' +
        '<li>补偿后分量：环境光 ' + B.formatThirdStops(plan.after.dA3) +
          '（L_A=' + plan.after.ambientLinear.toFixed(3) + '，占 ' + pct(plan.after.ambientShare) +
          '）；闪光 ' + B.formatThirdStops(plan.after.dF3) +
          '（L_F=' + plan.after.flashLinear.toFixed(3) + '，占 ' + pct(plan.after.flashShare) + '）</li>' +
        '<li>锁定项：' + (lockedNames.length ? '<b>' + esc(lockedNames.join('、')) +
          '</b> 保持原值，未被补偿改动' : '当前无锁定项') +
        '；仍可使用的自由量：' + esc(freeText || '无') + '</li>' +
      '</ul>' + (extraHtml || '');
    showResultBox('ok', title, body);
  }

  function runCompensation(demoKind) {
    var targetC = currentTargetLinear();
    var plan = B.planCompensation({
      state: state, meter: meter, lever: leverChoice,
      targetLinear: targetC, locks: locks
    });
    if (!plan.ok) {
      showResultBox('error', '补偿无法执行',
        '<p>' + esc(plan.reason) + '。请解锁至少一个参数，或把补偿杠杆改选为自由量。</p>');
      return null;
    }
    state = plan.nextState;
    renderAll();
    var extra = '';
    if (demoKind === 'lock') {
      extra = '<p style="margin-top:8px"><b>演示要点：</b>光圈已锁定为 ' +
        esc(B.apertureLabel(state.apertureA)) +
        '，补偿只动用了未锁定的闪光功率；锁定的光圈全程未变。用闪光补合成会改变两路比例' +
        '（补偿后环境占 ' + pct(plan.after.ambientShare) + '、闪光占 ' + pct(plan.after.flashShare) +
        '）；若改选 ISO 作杠杆，则两路同比例变化、比例不变。</p>';
    }
    showCompResult(plan, extra);
    return plan;
  }

  /* ================================================================
   * ⑥ 预设表
   * ================================================================ */
  function renderPreset() {
    $('preset-body').innerHTML = B.BACKLIT_PORTRAIT.table.map(function (r) {
      return '<tr><td>' + esc(r.name) + '</td><td>' + esc(r.value) + '</td><td>' + esc(r.note) + '</td></tr>';
    }).join('');
    $('preset-story-text').textContent = B.BACKLIT_PORTRAIT.story;
  }

  function loadPreset() {
    meter = clone(B.BACKLIT_PORTRAIT.meter);
    state = clone(B.BACKLIT_PORTRAIT.state);
    locks = emptyLocks();
    before = clone(state);
    targetMode = 'before';
    manualTargetD3 = 3;
    leverChoice = 'auto';
    syncTeacherControls();
    renderAll();
  }

  /* ================================================================
   * ⑦ 自检
   * ================================================================ */
  function runSelfCheck() {
    var results = B.runSelfTests();
    var passed = results.filter(function (r) { return r.pass; }).length;
    var summary = $('selfcheck-summary');
    summary.textContent = '内置自检 ' + passed + '/' + results.length + ' 通过';
    summary.className = 'selfcheck-summary ' + (passed === results.length ? 'pass' : 'fail');
    $('selfcheck-list').innerHTML = results.map(function (r) {
      return '<li class="' + (r.pass ? 'ok' : 'bad') + '">' +
        '<span class="mark">' + (r.pass ? '✓' : '✕') + '</span>' +
        '<span>' + esc(r.name) + '</span>' +
        (r.pass ? '' : '<em>' + esc(r.detail) + '</em>') +
      '</li>';
    }).join('');
    if (passed !== results.length) console.error('LightBench self-check failures:', results.filter(function (r) { return !r.pass; }));
    return passed === results.length;
  }

  /* ================================================================
   * 总渲染
   * ================================================================ */
  function renderAll() {
    B.PARAM_KEYS.forEach(refreshParamRow);
    renderTeacherSummary();
    var evNow = B.evaluate(state, meter);
    var evBefore = B.evaluate(before, meter);
    renderComponents(evNow);
    renderScene(evNow);
    renderCompare(evNow, evBefore);
    renderCompensation();
  }

  /* ================================================================
   * 事件绑定
   * ================================================================ */
  function bindEvents() {
    $('btn-preset').addEventListener('click', function () {
      loadPreset();
      showResultBox('info', '已载入逆光人像合成参数',
        '<p>老师测光（环境 1/60″·f/5.6·ISO100；闪光全功率 f/8）与学员参数（1/60″·f/5.6·ISO100·ND0·闪光 1/2）已同时就位，' +
        '『前』对照基准重置为该预设。此时两路 Δ 均为 0，合成 C=2.000（+1.00 档）。</p>');
    $('preset-card').scrollIntoView({ behavior: 'smooth', block: 'start' });
  });
    $('btn-preset-card').addEventListener('click', function () {
      loadPreset();
      showResultBox('info', '已载入逆光人像合成参数',
        '<p>参数与『前』对照基准均已重置为逆光人像范例；可直接使用演示①②③或手动拖杆。</p>');
      $('params-card').scrollIntoView({ behavior: 'smooth', block: 'start' });
    });
    $('btn-reset-meter').addEventListener('click', function () {
      meter = clone(B.DEFAULT_METER);
      state = B.clampState(state, meter);
      syncTeacherControls();
      clearResult();
      renderAll();
    });

    $('btn-snapshot').addEventListener('click', function () {
      before = clone(state);
      targetMode = 'before';
      var radios = document.querySelectorAll('input[name="target-mode"]');
      radios.forEach(function (r) { r.checked = (r.value === 'before'); });
      clearResult();
      renderAll();
      showResultBox('info', '已记录新的『前』对照基准',
        '<p>当前五档参数与两路计算结果已固定为对照基准；继续调节后，第④区表格与条形图会显示前后差异，补偿目标也切换为该基准的合成亮度。</p>');
    });
    $('btn-restore-before').addEventListener('click', function () {
      state = clone(before);
      clearResult();
      renderAll();
      showResultBox('info', '已恢复『前』参数',
        '<p>五个滑杆已回到对照基准坐标；因为计算只依赖整数坐标，恢复后所有读数与记录时逐位一致。</p>');
    });

    $('lever-select').addEventListener('change', function () {
      leverChoice = this.value;
      renderCompensation();
    });
    document.querySelectorAll('input[name="target-mode"]').forEach(function (radio) {
      radio.addEventListener('change', function () {
        targetMode = this.value;
        renderCompensation();
      });
    });
    $('target-range').addEventListener('input', function () {
      manualTargetD3 = Number(this.value);
      targetMode = 'manual';
      var radios = document.querySelectorAll('input[name="target-mode"]');
      radios.forEach(function (r) { r.checked = (r.value === 'manual'); });
      renderCompensation();
    });
    $('btn-compensate').addEventListener('click', function () { runCompensation(null); });

    $('btn-selfcheck').addEventListener('click', runSelfCheck);

    /* 一键课堂演示 */
    $('demo-equal').addEventListener('click', function () {
      loadPreset();
      showResultBox('info', '演示① 两路等亮合成',
        '<p>逆光人像预设下：环境光 ΔA=0.00 档（L<sub>A</sub>=1.000），闪光 ΔF=0.00 档（L<sub>F</sub>=1.000）。' +
        '两条分量在<b>线性域相加</b>得 C=2.000，再转档差 Δ合成=log₂2=<b>+1.00 档</b>——等亮两路的合成比单路基准亮 1 档。</p>');
      $('scene-card').scrollIntoView({ behavior: 'smooth', block: 'center' });
    });

    $('demo-shutter').addEventListener('click', function () {
      loadPreset();
      state.shutterS = state.shutterS + 3;   // 18 -> 21：快 1 档，且 <= 同步上限 23
      renderAll();
      var ev = B.evaluate(state, meter);
      showResultBox('info', '演示② 快门加快 1 档（只动环境光）',
        '<p>快门 1/60″ → 1/125″（坐标 s 18→21，未超过 1/200″ 同步上限）。' +
        '环境光 ΔA：0 → <b>' + B.formatThirdStops(ev.dA3) + '</b>，L<sub>A</sub> 1.000 → <b>' +
        ev.ambientLinear.toFixed(3) + '</b>；闪光 ΔF 保持 <b>' + B.formatThirdStops(ev.dF3) +
        '</b>，L<sub>F</sub>=' + ev.flashLinear.toFixed(3) + ' 不变。' +
        '合成 C：2.000 → <b>' + ev.combinedLinear.toFixed(3) + '</b>，与 <code>fixtures/sample.json</code> 的公开参考值 1.5 一致。</p>');
      $('scene-card').scrollIntoView({ behavior: 'smooth', block: 'center' });
    });

    $('demo-lock').addEventListener('click', function () {
      loadPreset();
      state.shutterS = state.shutterS + 3;   // 演示② 的快门变化
      locks.apertureA = true;                // 锁定光圈
      leverChoice = 'flashP';                // 用未锁定的闪光功率补偿
      targetMode = 'before';
      syncTargetControls();
      renderAll();
      runCompensation('lock');
    });
  }

  /* ---------------- 对外调试 / 自动化钩子 ---------------- */
  window.LightBenchApp = {
    B: B,
    getState: function () { return clone(state); },
    getMeter: function () { return clone(meter); },
    getLocks: function () { return clone(locks); },
    getBefore: function () { return clone(before); },
    evaluate: function () { return B.evaluate(state, meter); },
    setKey: function (key, value) {
      if (locks[key]) return false;
      var range = B.rangeOf(key, meter);
      state[key] = B.clampInt(value, range[0], range[1]);
      renderAll();
      return true;
    },
    toggleLock: function (key) { locks[key] = !locks[key]; renderAll(); return locks[key]; },
    loadPreset: loadPreset,
    plan: function (opts) {
      return B.planCompensation(Object.assign({ state: state, meter: meter, locks: locks, targetLinear: currentTargetLinear() }, opts || {}));
    },
    compensate: function (lever) {
      leverChoice = lever || 'auto';
      return runCompensation(null);
    },
    runSelfCheck: runSelfCheck
  };

  /* ---------------- 启动 ---------------- */
  function init() {
    buildTeacherControls();
    buildParamRows();
    renderPreset();
    bindEvents();
    syncTeacherControls();
    syncTargetControls();
    runSelfCheck();
    renderAll();
    if (window.console && console.info) {
      console.info('%c离线布光练习台已加载 · LightBench model ready · 自检见页面第⑦区或 node test/model.test.js',
        'color:#6d5efc;font-weight:bold');
    }
  }

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', init);
  } else {
    init();
  }
})();
