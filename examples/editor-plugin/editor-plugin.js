/*
 * Operable editor-plugin example for hotkeys-js createHotkeys(document).
 *
 * Two editor plugins (A and B) share the same Document and the same loaded
 * hotkeys-js module, but each creates its own createHotkeys(document) instance
 * with fully independent bindings, pressed-key records, modifier state, scope
 * and filter. All code here is dependency-free vanilla JavaScript.
 */
(function () {
  'use strict';

  var hotkeys = window.hotkeys;
  var bootError = document.getElementById('boot-error');
  if (!hotkeys || typeof hotkeys.createHotkeys !== 'function') {
    bootError.hidden = false;
    bootError.textContent =
      '未找到 window.hotkeys.createHotkeys。请先在仓库根目录运行 `npm run build:lib` 生成 dist/hotkeys-js.umd.cjs。';
    return;
  }

  var logEl = document.getElementById('action-log');
  var MAX_LOG_ENTRIES = 80;

  function addLog(source, message, kind) {
    var li = document.createElement('li');
    li.className = 'log-entry log-' + (kind || 'action');
    li.setAttribute('data-source', source === 'A' || source === 'B' ? source : 'system');

    var time = document.createElement('span');
    time.className = 'log-time';
    time.textContent = new Date().toLocaleTimeString('zh-CN', { hour12: false });

    var sourceEl = document.createElement('span');
    sourceEl.className = 'log-source';
    sourceEl.textContent = source;

    var messageEl = document.createElement('span');
    messageEl.className = 'log-message';
    messageEl.textContent = message;

    li.appendChild(time);
    li.appendChild(sourceEl);
    li.appendChild(messageEl);
    logEl.insertBefore(li, logEl.firstChild);

    while (logEl.children.length > MAX_LOG_ENTRIES) {
      logEl.removeChild(logEl.lastChild);
    }
  }

  function dispatchKey(target, win, type, init) {
    var View = win || window;
    target.dispatchEvent(new View.KeyboardEvent(type, Object.assign({
      bubbles: true,
      cancelable: true,
    }, init)));
  }

  /**
   * Mount one editor plugin card.
   * Returns a controller with the live instance plus lifecycle controls.
   */
  function mountPlugin(cfg) {
    var card = document.getElementById(cfg.cardId);
    var root = document.getElementById(cfg.editorId);
    var pressedEl = document.getElementById('pressed-' + cfg.id);
    var modsEl = document.getElementById('mods-' + cfg.id);
    var scopeEl = document.getElementById('scope-' + cfg.id);
    var countEl = document.getElementById('count-' + cfg.id);
    var statusEl = document.getElementById('status-' + cfg.id);
    var disposeBtn = document.getElementById('btn-dispose-' + cfg.id);
    var recreateBtn = document.getElementById('btn-recreate-' + cfg.id);
    var triggerBtn = document.getElementById('btn-trigger-' + cfg.id);

    var instance = hotkeys.createHotkeys(document);
    var refreshTimer = null;
    var alive = true;

    // Reset the card controls to the "running" state (used after a recreate).
    card.classList.remove('is-disposed');
    statusEl.textContent = '运行中';
    statusEl.classList.remove('is-disposed');
    disposeBtn.disabled = false;
    recreateBtn.disabled = true;

    // Each instance owns a rewritable filter: only events whose composed path
    // starts inside this plugin's editor root are accepted. This keeps the
    // default "ignore contentEditable" rule from swallowing editor shortcuts
    // while leaving the other plugin's filter untouched.
    instance.filter = function (event) {
      var path = typeof event.composedPath === 'function' ? event.composedPath() : null;
      var target = (path && path[0]) || event.target || event.srcElement;
      return !!(target && root.contains(target));
    };

    // Independent scope for this plugin.
    instance.setScope(cfg.scope);

    function renderState() {
      if (!alive) return;
      pressedEl.textContent = instance.getPressedKeyString().join(' ') || '—';
      modsEl.textContent =
        'Ctrl:' + !!instance.ctrl +
        ' Shift:' + !!instance.shift +
        ' Alt:' + !!instance.alt +
        ' Meta:' + !!(instance.command || instance.meta || instance.cmd);
      scopeEl.textContent = instance.getScope();
      countEl.textContent = String(instance.getAllKeyCodes().length);
    }

    // Wildcard binding on this editor root refreshes the state panels for
    // every keydown/keyup that reaches the root.
    instance('*', { element: root, scope: cfg.scope, keyup: true }, renderState);

    cfg.shortcuts.forEach(function (shortcut) {
      instance(shortcut.combo, { element: root, scope: cfg.scope }, function (event, handler) {
        addLog(cfg.id, shortcut.label + '（命中 ' + handler.shortcut + '）', 'action');
        if (shortcut.preventDefault && event && typeof event.preventDefault === 'function') {
          event.preventDefault();
        }
        renderState();
      });
    });

    refreshTimer = setInterval(renderState, 150);
    renderState();

    function markDisposed() {
      alive = false;
      if (refreshTimer) clearInterval(refreshTimer);
      card.classList.add('is-disposed');
      statusEl.textContent = '已处置 · disposed';
      statusEl.classList.add('is-disposed');
      pressedEl.textContent = '—';
      modsEl.textContent = 'Ctrl:false Shift:false Alt:false Meta:false';
      scopeEl.textContent = instance.getScope();
      countEl.textContent = String(instance.getAllKeyCodes().length);
      disposeBtn.disabled = true;
      recreateBtn.disabled = false;
    }

    function dispose() {
      if (!alive) {
        // dispose() itself is idempotent; calling it again is a safe no-op.
        try { instance.dispose(); } catch (_) { /* noop */ }
        return;
      }
      instance.dispose();
      markDisposed();
      addLog(cfg.id, 'dispose() 完成：已移除本实例全部元素/窗口监听并清空状态；其他实例不受影响。', 'system');
    }

    function triggerAfterDispose() {
      if (alive) {
        addLog(cfg.id, '实例仍在运行，直接触发 ' + cfg.triggerShortcut + ' …', 'system');
        instance.trigger(cfg.triggerShortcut, cfg.scope);
        return;
      }
      try {
        instance.trigger(cfg.triggerShortcut, cfg.scope);
        addLog(cfg.id, '处置后 trigger 未抛出（不符合预期）', 'error');
      } catch (error) {
        addLog(cfg.id, '处置后 trigger 被明确拒绝：' + error.message, 'error');
      }
    }

    // Card buttons are bound once at page level and dispatch through the
    // `controllers` registry, so recreating a plugin never stacks listeners.
    addLog(cfg.id, '插件实例已创建：createHotkeys(document)，scope=' + cfg.scope +
      '，绑定 ' + cfg.shortcuts.length + ' 个快捷键 + 1 个状态通配监听。', 'system');

    return {
      id: cfg.id,
      root: root,
      isAlive: function () { return alive; },
      dispose: dispose,
      triggerAfterDispose: triggerAfterDispose,
      render: renderState,
    };
  }

  var configs = [
    {
      id: 'A',
      cardId: 'card-A',
      editorId: 'editor-A',
      scope: 'editor-A',
      triggerShortcut: 'ctrl+b',
      shortcuts: [
        { combo: 'ctrl', label: '检测到 Ctrl 修饰键按下', preventDefault: false },
        { combo: 'ctrl+b', label: '执行“加粗”动作', preventDefault: true },
        { combo: 'ctrl+i', label: '执行“斜体”动作', preventDefault: true },
      ],
    },
    {
      id: 'B',
      cardId: 'card-B',
      editorId: 'editor-B',
      scope: 'editor-B',
      triggerShortcut: 'k',
      shortcuts: [
        { combo: 'k', label: '执行“插入链接”动作', preventDefault: false },
        { combo: 'ctrl+l', label: '执行“链接编辑”动作', preventDefault: true },
      ],
    },
  ];

  var controllers = {};

  configs.forEach(function (cfg) {
    controllers[cfg.id] = mountPlugin(cfg);

    document.getElementById('btn-dispose-' + cfg.id).addEventListener('click', function () {
      controllers[cfg.id].dispose();
    });
    document.getElementById('btn-trigger-' + cfg.id).addEventListener('click', function () {
      controllers[cfg.id].triggerAfterDispose();
    });
    document.getElementById('btn-recreate-' + cfg.id).addEventListener('click', function () {
      addLog(cfg.id, '正在重新创建插件实例 …', 'system');
      controllers[cfg.id] = mountPlugin(cfg);
    });
  });

  document.getElementById('btn-clear-log').addEventListener('click', function () {
    logEl.innerHTML = '';
    addLog('系统', '动作记录已清空。', 'system');
  });

  // Deterministic playback of the task's headline interleaving sequence using
  // synthetic events on the two sibling editor elements.
  document.getElementById('btn-interleave').addEventListener('click', function () {
    var A = controllers.A;
    var B = controllers.B;
    if (!A || !B) return;
    addLog('演示', '序列开始：向 A 的编辑区发送 Ctrl keydown（不带后续 k）。', 'system');
    dispatchKey(A.root, window, 'keydown', {
      key: 'Control', code: 'ControlLeft', keyCode: 17, which: 17, ctrlKey: true,
    });

    setTimeout(function () {
      addLog('演示', '序列第二步：向 B 的编辑区发送不带修饰键的 k keydown —— 应命中 B 的 k，A 的 Ctrl 状态保持独立。', 'system');
      dispatchKey(B.root, window, 'keydown', {
        key: 'k', code: 'KeyK', keyCode: 75, which: 75,
      });
      B.render();
      A.render();
    }, 260);

    setTimeout(function () {
      dispatchKey(B.root, window, 'keyup', { key: 'k', code: 'KeyK', keyCode: 75, which: 75 });
      dispatchKey(A.root, window, 'keyup', {
        key: 'Control', code: 'ControlLeft', keyCode: 17, which: 17,
      });
      addLog('演示', '序列结束：已发送 keyup，两个实例的按键状态均恢复为空。', 'system');
    }, 1400);
  });

  addLog('系统', '示例已加载：两个 createHotkeys(document) 实例就绪，可直接在编辑区按键或使用上方演示按钮。', 'system');
})();
