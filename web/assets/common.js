/* 无人机课程状态演练台 —— 前端共享工具（无依赖原生 JS）。 */
(function (global) {
  'use strict';

  const MODE_LABEL = {
    manual: '手动',
    'alt-hold': '定高',
    'return-home': '返航',
    'low-descent': '低电量下降'
  };
  const PHASE_LABEL = {
    none: '无',
    climb: '爬升',
    return: '回程',
    'wait-fence': '围栏等待',
    descend: '下降',
    done: '完成'
  };
  const STATUS_LABEL = {
    ready: '就绪',
    running: '运行中',
    paused: '已暂停',
    landed: '已着陆'
  };
  const LINK_LABEL = { ok: '链路正常', lost: '链路失联' };

  async function api(path, opts) {
    const res = await fetch(path, Object.assign({
      headers: { 'Content-Type': 'application/json' },
      cache: 'no-store'
    }, opts || {}));
    let data = null;
    const text = await res.text();
    if (text) {
      try { data = JSON.parse(text); } catch (_) { data = { raw: text }; }
    }
    if (!res.ok) {
      const msg = (data && data.error) || ('HTTP ' + res.status);
      const err = new Error(msg);
      err.status = res.status;
      err.data = data;
      throw err;
    }
    return data;
  }

  function command(cmd, extra) {
    return api('/api/command', {
      method: 'POST',
      body: JSON.stringify(Object.assign({ cmd: cmd }, extra || {}))
    });
  }

  function toast(message, kind) {
    let stack = document.getElementById('toast-stack');
    if (!stack) {
      stack = document.createElement('div');
      stack.id = 'toast-stack';
      stack.className = 'toast-stack';
      document.body.appendChild(stack);
    }
    const el = document.createElement('div');
    el.className = 'toast ' + (kind || '');
    el.textContent = message;
    stack.appendChild(el);
    setTimeout(() => {
      el.style.opacity = '0';
      el.style.transition = 'opacity .3s';
      setTimeout(() => el.remove(), 320);
    }, kind === 'error' ? 5200 : 3000);
  }

  function fmtT(t) {
    if (t == null || isNaN(t)) return '0.0s';
    return t.toFixed(1) + 's';
  }
  function fmtNum(v, digits) {
    if (v == null || isNaN(v)) return '—';
    return Number(v).toFixed(digits == null ? 1 : digits);
  }

  function el(tag, attrs, children) {
    const node = document.createElement(tag);
    if (attrs) {
      for (const k in attrs) {
        if (k === 'class') node.className = attrs[k];
        else if (k === 'text') node.textContent = attrs[k];
        else if (k.startsWith('on') && typeof attrs[k] === 'function') {
          node.addEventListener(k.slice(2).toLowerCase(), attrs[k]);
        } else if (k === 'html') node.innerHTML = attrs[k];
        else node.setAttribute(k, attrs[k]);
      }
    }
    (Array.isArray(children) ? children : children ? [children] : []).forEach(c => {
      if (typeof c === 'string') node.appendChild(document.createTextNode(c));
      else if (c) node.appendChild(c);
    });
    return node;
  }

  // 以固定间隔轮询状态；页面隐藏时自动降频。返回停止函数。
  function pollState(onState, intervalMs) {
    let timer = null;
    let stopped = false;
    async function tick() {
      if (stopped) return;
      try {
        const s = await api('/api/state');
        onState(s);
      } catch (e) {
        // 服务未就绪时静默重试，错误由各页面自行处理关键操作。
      }
      timer = setTimeout(tick, document.hidden ? 1000 : (intervalMs || 180));
    }
    tick();
    return function stop() { stopped = true; if (timer) clearTimeout(timer); };
  }

  function modeBadge(mode) {
    return '<span class="badge mode-' + mode + '"><span class="lamp"></span>' +
      (MODE_LABEL[mode] || mode) + '</span>';
  }
  function phaseBadge(phase) {
    const cls = phase === 'wait-fence' ? 'phase-wait-fence' : '';
    return '<span class="badge ' + cls + '">' + PHASE_LABEL[phase] + '</span>';
  }

  global.Drill = {
    api, command, toast, fmtT, fmtNum, el, pollState,
    MODE_LABEL, PHASE_LABEL, STATUS_LABEL, LINK_LABEL,
    modeBadge, phaseBadge
  };
})(window);
