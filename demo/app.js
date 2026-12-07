/*
 * Demo wiring for the Hammer Manager suspend()/resume() feature.
 * Loaded as a classic script after demo/hammer.bundle.js; relies on the
 * global `Hammer` produced by the concatenated production sources.
 */
(function () {
    'use strict';

    function $(id) { return document.getElementById(id); }

    var banner = $('errorBanner');
    if (!window.Hammer || !window.Hammer.Manager ||
        typeof window.Hammer.Manager.prototype.suspend !== 'function') {
        banner.style.display = 'block';
        return;
    }

    var H = window.Hammer;
    var pad = $('pad');
    var card = $('card');
    var cardIcon = $('cardIcon');
    var cardHint = $('cardHint');
    var pressRing = $('pressRing');
    var logEl = $('log');

    var statusPill = $('statusPill');
    var statusText = $('statusText');
    var statPan = $('statPan');
    var statPinch = $('statPinch');
    var statTap = $('statTap');
    var statDbl = $('statDbl');
    var statPress = $('statPress');
    var statGroup = $('statGroup');

    var overlay = $('overlay');
    var mask = $('mask');
    var openBtn = $('openBtn');
    var closeBtn = $('closeBtn');
    var suspendBtn = $('suspendBtn');
    var resumeBtn = $('resumeBtn');
    var resetBtn = $('resetBtn');
    var clearLogBtn = $('clearLogBtn');
    var maskToggle = $('maskToggle');
    var maskToggleTop = $('maskToggleTop');
    var modalBtnA = $('modalBtnA');
    var modalBtnB = $('modalBtnB');
    var countA = $('countA');
    var countB = $('countB');

    var counts = { pan: 0, pinch: 0, tap: 0, doubletap: 0, press: 0 };
    var view = { x: 0, y: 0, s: 1 };
    var panBase = null;   // { x, y, dx, dy } captured at panstart
    var pinchBase = null; // { s, scale } captured at pinchstart

    function clamp(v, min, max) { return Math.max(min, Math.min(max, v)); }

    function applyTransform(animate) {
        card.style.transition = animate ? 'transform 260ms cubic-bezier(.2,.8,.2,1)' : 'none';
        card.style.transform = 'translate(' + view.x + 'px,' + view.y + 'px) scale(' + view.s + ')';
    }

    function resetCard(animate) {
        view = { x: 0, y: 0, s: 1 };
        panBase = null;
        pinchBase = null;
        applyTransform(animate);
        cardIcon.textContent = '✋';
        cardHint.textContent = '在我身上拖动、缩放或长按';
    }

    function nowLabel() {
        var d = new Date();
        function p(n) { return (n < 10 ? '0' : '') + n; }
        return p(d.getHours()) + ':' + p(d.getMinutes()) + ':' + p(d.getSeconds());
    }

    function logLine(kind, text) {
        var line = document.createElement('div');
        line.className = 'line';
        var t = document.createElement('span');
        t.className = 't';
        t.textContent = nowLabel();
        var body = document.createElement('span');
        body.className = 'ev-' + kind;
        body.textContent = text;
        line.appendChild(t);
        line.appendChild(body);
        logEl.appendChild(line);
        while (logEl.children.length > 60) {
            logEl.removeChild(logEl.firstChild);
        }
        logEl.scrollTop = logEl.scrollHeight;
    }

    function logSys(text) { logLine('sys', text); }

    function refreshStatus() {
        var suspended = !!manager._suspended;
        var q = manager._quarantine;
        var group = q ? Object.keys(q.ids).length : 0;
        statGroup.textContent = String(group);

        statusPill.classList.toggle('suspended', suspended);
        statusPill.classList.toggle('draining', !suspended && !!q);
        if (suspended) {
            statusText.textContent = '已暂停 · 输入交给弹窗';
        } else if (q) {
            statusText.textContent = '接触组隔离排空中 · ' + group + ' 触点';
        } else {
            statusText.textContent = '运行中';
        }
    }

    // ---- The one long-lived Manager that the modal hands input to/from ----
    var manager = new H.Manager(pad, {
        inputClass: H.PointerEventInput,
        recognizers: [
            [H.Pan, { threshold: 8, direction: H.DIRECTION_ALL }],
            [H.Pinch, { enable: true, threshold: 0.02 }],
            [H.Tap, { event: 'tap' }],
            [H.Tap, { event: 'doubletap', taps: 2 }, ['tap']],
            [H.Press, { time: 350 }]
        ]
    });

    manager.on('hammer.input', function () { refreshStatus(); });

    // Pan: move the card from the gesture's starting transform.
    manager.on('panstart', function (e) {
        counts.pan++;
        statPan.textContent = String(counts.pan);
        panBase = { x: view.x, y: view.y, dx: e.deltaX || 0, dy: e.deltaY || 0 };
        cardIcon.textContent = '👆';
        logLine('pan', 'panstart delta=(' + Math.round(e.deltaX) + ',' + Math.round(e.deltaY) + ')');
    });
    manager.on('panmove', function (e) {
        if (!panBase) { return; }
        view.x = panBase.x + ((e.deltaX || 0) - panBase.dx);
        view.y = panBase.y + ((e.deltaY || 0) - panBase.dy);
        applyTransform(false);
    });
    manager.on('panend', function (e) {
        panBase = null;
        cardIcon.textContent = '✋';
        logLine('pan', 'panend delta=(' + Math.round(e.deltaX) + ',' + Math.round(e.deltaY) + ')');
    });
    manager.on('pancancel', function (e) {
        panBase = null;
        cardIcon.textContent = '✋';
        // A suspend()-triggered cancel carries no direction extra; a normal
        // cancel (e.g. second finger / pointercancel) looks the same here.
        logLine('pan', 'pancancel');
    });
    manager.on('panleft', function (e) { logLine('pan', 'panleft dx=' + Math.round(e.deltaX)); });
    manager.on('panright', function (e) { logLine('pan', 'panright dx=' + Math.round(e.deltaX)); });
    manager.on('panup', function (e) { logLine('pan', 'panup dy=' + Math.round(e.deltaY)); });
    manager.on('pandown', function (e) { logLine('pan', 'pandown dy=' + Math.round(e.deltaY)); });

    // Pinch: scale the card relative to the pinch's initial scale.
    manager.on('pinchstart', function (e) {
        counts.pinch++;
        statPinch.textContent = String(counts.pinch);
        pinchBase = { s: view.s, scale: e.scale || 1 };
        cardIcon.textContent = '🤏';
        logLine('pinch', 'pinchstart scale=' + Number(e.scale).toFixed(2));
    });
    manager.on('pinchmove', function (e) {
        if (!pinchBase) { return; }
        view.s = clamp(pinchBase.s * ((e.scale || 1) / pinchBase.scale), 0.4, 3);
        applyTransform(false);
    });
    manager.on('pinchend', function (e) {
        pinchBase = null;
        cardIcon.textContent = '✋';
        logLine('pinch', 'pinchend scale=' + Number(e.scale).toFixed(2));
    });
    manager.on('pinchcancel', function () {
        pinchBase = null;
        cardIcon.textContent = '✋';
        logLine('pinch', 'pinchcancel');
    });
    manager.on('pinchin', function (e) { logLine('pinch', 'pinchin scale=' + Number(e.scale).toFixed(2)); });
    manager.on('pinchout', function (e) { logLine('pinch', 'pinchout scale=' + Number(e.scale).toFixed(2)); });

    // Tap / double tap.
    manager.on('tap', function (e) {
        counts.tap++;
        statTap.textContent = String(counts.tap);
        card.classList.remove('flash');
        // restart the CSS animation
        void card.offsetWidth;
        card.classList.add('flash');
        cardHint.textContent = '点按 #' + counts.tap + '（tapCount=' + e.tapCount + '）';
        logLine('tap', 'tap tapCount=' + e.tapCount + ' at (' + Math.round(e.center.x) + ',' + Math.round(e.center.y) + ')');
    });
    manager.on('doubletap', function (e) {
        counts.doubletap++;
        statDbl.textContent = String(counts.doubletap);
        resetCard(true);
        cardHint.textContent = '双击：卡片已复位（doubletap #' + counts.doubletap + '）';
        logLine('tap', 'doubletap tapCount=' + e.tapCount + ' → 复位卡片');
    });

    // Press with a visual ring anchored at the press point.
    manager.on('press', function (e) {
        counts.press++;
        statPress.textContent = String(counts.press);
        pad.classList.add('pressing');
        var rect = pad.getBoundingClientRect();
        var x = (e.center ? e.center.x : e.clientX) - rect.left;
        var y = (e.center ? e.center.y : e.clientY) - rect.top;
        pressRing.style.left = x + 'px';
        pressRing.style.top = y + 'px';
        pressRing.classList.add('on');
        cardIcon.textContent = '👊';
        logLine('press', 'press（长按达到阈值）');
    });
    manager.on('pressup', function () {
        pad.classList.remove('pressing');
        pressRing.classList.remove('on');
        cardIcon.textContent = '✋';
        logLine('press', 'pressup');
    });

    // ---- Modal / mask handoff ----
    function setMaskVisible(visible) {
        mask.classList.toggle('off', !visible);
        maskToggle.checked = visible;
        maskToggleTop.checked = visible;
    }

    function openModal() {
        overlay.classList.add('open');
        overlay.setAttribute('aria-hidden', 'false');
        manager.suspend(); // chainable; idempotent if already suspended
        logSys('打开弹窗 → manager.suspend()，手势输入交给弹窗');
        refreshStatus();
        if (closeBtn.focus) { closeBtn.focus(); }
    }

    function closeModal() {
        overlay.classList.remove('open');
        overlay.setAttribute('aria-hidden', 'true');
        manager.resume();
        logSys('关闭弹窗 → manager.resume()，继续使用同一个 Manager');
        refreshStatus();
        if (openBtn.focus) { openBtn.focus(); }
    }

    openBtn.addEventListener('click', openModal);
    closeBtn.addEventListener('click', closeModal);
    mask.addEventListener('click', closeModal);
    document.addEventListener('keydown', function (ev) {
        if (ev.key === 'Escape' && overlay.classList.contains('open')) { closeModal(); }
    });

    maskToggle.addEventListener('change', function () {
        setMaskVisible(maskToggle.checked);
        logSys('遮罩开关 → ' + (maskToggle.checked ? '显示' : '隐藏'));
    });
    maskToggleTop.addEventListener('change', function () {
        setMaskVisible(maskToggleTop.checked);
        logSys('遮罩开关（工具栏）→ ' + (maskToggleTop.checked ? '显示' : '隐藏'));
    });

    suspendBtn.addEventListener('click', function () {
        var was = !!manager._suspended;
        manager.suspend();
        logSys('手动 manager.suspend()' + (was ? '（重复调用幂等，无额外取消）' : ' → 已暂停'));
        refreshStatus();
    });
    resumeBtn.addEventListener('click', function () {
        var was = !!manager._suspended;
        manager.resume();
        logSys('手动 manager.resume()' + (was ? ' → 已恢复' : '（未暂停，调用为空操作）'));
        refreshStatus();
    });
    resetBtn.addEventListener('click', function () {
        resetCard(true);
        logSys('复位卡片变换');
    });
    clearLogBtn.addEventListener('click', function () { logEl.innerHTML = ''; });

    var modalCountA = 0, modalCountB = 0;
    modalBtnA.addEventListener('click', function () {
        modalCountA++;
        countA.textContent = String(modalCountA);
        logSys('弹窗按钮 A 点击 #' + modalCountA + '（弹窗正常接收输入）');
    });
    modalBtnB.addEventListener('click', function () {
        modalCountB++;
        countB.textContent = String(modalCountB);
        logSys('弹窗按钮 B 点击 #' + modalCountB + '（弹窗正常接收输入）');
    });

    // Keep the status pill / isolation counter fresh while contacts move.
    setInterval(refreshStatus, 150);
    refreshStatus();
    logSys('演示就绪：Manager 已挂载到 #pad（PointerEventInput，Pan/Pinch/Tap/Doubletap/Press）');
    logSys('点击「打开弹窗」观察 suspend：进行中的 pan/pinch 各只取消一次');
})();
