/* 共享工具与 API 客户端（纯 JavaScript，无依赖） */
(function () {
  'use strict';

  const SID_KEY = 'exam-console-sid-v1';
  const CAND_KEY = 'exam-console-candidate-v1';

  const EXAM = {
    SID_KEY,
    CAND_KEY,

    getSid() {
      const q = new URLSearchParams(location.search).get('sid');
      if (q) return q;
      try { return localStorage.getItem(SID_KEY) || ''; } catch (e) { return ''; }
    },
    setSid(id) {
      try { localStorage.setItem(SID_KEY, id); } catch (e) {}
    },
    getCandidate() {
      try { return localStorage.getItem(CAND_KEY) || '现场学员'; } catch (e) { return '现场学员'; }
    },
    setCandidate(name) {
      try { localStorage.setItem(CAND_KEY, name); } catch (e) {}
    },

    async api(path, options) {
      const opts = Object.assign({ headers: {} }, options || {});
      opts.headers = Object.assign({ 'Content-Type': 'application/json' }, opts.headers);
      let res;
      try {
        res = await fetch(path, opts);
      } catch (e) {
        throw new Error('无法连接控制台服务（请确认 Go 服务已启动）：' + e.message);
      }
      let data = null;
      const text = await res.text();
      if (text) {
        try { data = JSON.parse(text); } catch (e) { data = null; }
      }
      if (!res.ok || (data && data.ok === false)) {
        const msg = (data && data.error) || ('HTTP ' + res.status);
        const err = new Error(msg);
        err.status = res.status;
        err.data = data;
        throw err;
      }
      return data;
    },

    getGraph() { return this.api('/api/graph').then(r => r.graph); },
    putGraph(graph) { return this.api('/api/graph', { method: 'PUT', body: JSON.stringify(graph) }).then(r => r.graph); },
    resetGraph() { return this.api('/api/graph/reset', { method: 'POST' }).then(r => r.graph); },

    listSessions() { return this.api('/api/sessions').then(r => r.sessions); },
    createSession(body) { return this.api('/api/sessions', { method: 'POST', body: JSON.stringify(body || {}) }); },
    getView(sid, liveSec) {
      const q = liveSec === undefined || liveSec === null ? '' : '?liveSec=' + Math.round(liveSec);
      return this.api('/api/sessions/' + encodeURIComponent(sid) + q).then(r => r.view);
    },
    action(sid, body) {
      return this.api('/api/sessions/' + encodeURIComponent(sid) + '/action', {
        method: 'POST', body: JSON.stringify(body || {})
      });
    },
    saveSession(sid) {
      return this.api('/api/sessions/' + encodeURIComponent(sid) + '/save', { method: 'POST' });
    },

    esc(s) {
      return String(s == null ? '' : s).replace(/[&<>"']/g, c => ({
        '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;'
      }[c]));
    },

    fmtClock(sec) {
      sec = Math.max(0, Math.round(Number(sec) || 0));
      const m = Math.floor(sec / 60);
      const s = sec % 60;
      return m + ':' + String(s).padStart(2, '0');
    },
    fmtDuration(sec) {
      sec = Math.max(0, Math.round(Number(sec) || 0));
      const m = Math.floor(sec / 60);
      const s = sec % 60;
      if (m === 0) return s + ' 秒';
      return m + ' 分' + (s ? ' ' + s + ' 秒' : '');
    },
    fmtTime(iso) {
      if (!iso) return '';
      const d = new Date(iso);
      if (isNaN(d)) return '';
      return String(d.getHours()).padStart(2, '0') + ':' + String(d.getMinutes()).padStart(2, '0') + ':' + String(d.getSeconds()).padStart(2, '0');
    },

    compTagClass(compId) {
      return {
        C_SAFE: 'safe', C_DIAG: 'diag', C_OPS: 'ops', C_METER: 'meter',
        C_EMERG: 'emerg', C_DOC: 'doc'
      }[compId] || 'gray';
    },
    compName(graph, compId) {
      const c = (graph.competencies || []).find(x => x.id === compId);
      return c ? c.name : compId;
    },
    compTag(graph, compId, extraClass) {
      return '<span class="tag ' + this.compTagClass(compId) + ' ' + (extraClass || '') + '">' +
        this.esc(this.compName(graph, compId)) + '</span>';
    },

    toast(msg, type) {
      let root = document.getElementById('toastRoot');
      if (!root) {
        root = document.createElement('div');
        root.id = 'toastRoot';
        root.className = 'toast-root';
        document.body.appendChild(root);
      }
      const el = document.createElement('div');
      el.className = 'toast ' + (type || 'info');
      el.textContent = msg;
      root.appendChild(el);
      setTimeout(() => {
        el.style.opacity = '0';
        el.style.transition = 'opacity .3s';
        setTimeout(() => el.remove(), 320);
      }, 3600);
    },

    // Generic modal. options: {title, wide, bodyHTML, buttons:[{label,class,onClick(close,modal)}]}
    modal(options) {
      const mask = document.createElement('div');
      mask.className = 'modal-mask';
      const modal = document.createElement('div');
      modal.className = 'modal' + (options.wide ? ' wide' : '');
      modal.innerHTML =
        '<div class="modal-head"><h3>' + this.esc(options.title || '') + '</h3>' +
        '<button class="modal-close" aria-label="关闭">×</button></div>' +
        '<div class="modal-body"></div>' +
        (options.buttons && options.buttons.length ? '<div class="modal-foot"></div>' : '');
      modal.querySelector('.modal-body').innerHTML = options.bodyHTML || '';
      const foot = modal.querySelector('.modal-foot');
      const close = () => mask.remove();
      modal.querySelector('.modal-close').addEventListener('click', close);
      mask.addEventListener('click', e => { if (e.target === mask) close(); });
      document.addEventListener('keydown', function escClose(e) {
        if (e.key === 'Escape') { close(); document.removeEventListener('keydown', escClose); }
      });
      (options.buttons || []).forEach(b => {
        const btn = document.createElement('button');
        btn.className = 'btn ' + (b.cls || '');
        btn.textContent = b.label;
        btn.addEventListener('click', () => {
          if (b.onClick) b.onClick(close, modal);
          else close();
        });
        foot.appendChild(btn);
      });
      mask.appendChild(modal);
      document.body.appendChild(mask);
      if (options.onMount) options.onMount(modal, close);
      return { mask, modal, close };
    },

    confirm(message) {
      return new Promise(resolve => {
        this.modal({
          title: '请确认',
          bodyHTML: '<p style="font-size:14.5px;line-height:1.7">' + this.esc(message) + '</p>',
          buttons: [
            { label: '取消', onClick: close => { close(); resolve(false); } },
            { label: '确认', cls: 'danger', onClick: close => { close(); resolve(true); } }
          ]
        });
      });
    }
  };

  // Bind every method to EXAM so pages may destructure them
  // (const { getView } = EXAM) without losing the receiver.
  Object.keys(EXAM).forEach(k => {
    if (typeof EXAM[k] === 'function') EXAM[k] = EXAM[k].bind(EXAM);
  });

  window.EXAM = EXAM;
})();
