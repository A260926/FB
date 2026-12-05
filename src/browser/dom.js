/*!
 * 浏览器 DOM 小工具（无依赖、无框架）。
 */
(function () {
  'use strict';
  const TS = (window.TS = window.TS || {});

  /**  hyperscript：el('div', {class:'x', onclick}, '文本' | node | [nodes]) */
  function el(tag, props, children) {
    const node = document.createElement(tag);
    if (props) {
      for (const [key, value] of Object.entries(props)) {
        if (value == null || value === false) continue;
        if (key === 'class' || key === 'className') node.className = value;
        else if (key === 'dataset') Object.assign(node.dataset, value);
        else if (key === 'style' && typeof value === 'object') {
          for (const [sk, sv] of Object.entries(value)) {
            // CSS 自定义属性（--lamp 等）必须走 setProperty，直接赋值不会进入 CSSOM
            if (sk.startsWith('--')) node.style.setProperty(sk, sv);
            else node.style[sk] = sv;
          }
        }
        else if (key === 'on' && typeof value === 'object') {
          for (const [evt, fn] of Object.entries(value)) node.addEventListener(evt, fn);
        } else if (key.startsWith('on') && typeof value === 'function') {
          node.addEventListener(key.slice(2).toLowerCase(), value);
        } else if (key === 'html') node.innerHTML = value;
        else node.setAttribute(key, value === true ? '' : String(value));
      }
    }
    appendChildren(node, children);
    return node;
  }

  function appendChildren(node, children) {
    if (children == null || children === false) return;
    if (Array.isArray(children)) {
      for (const child of children) appendChildren(node, child);
    } else if (children instanceof Node) {
      node.appendChild(children);
    } else {
      node.textContent = String(children);
    }
  }

  const $ = (selector, root) => (root || document).querySelector(selector);
  const $$ = (selector, root) => Array.from((root || document).querySelectorAll(selector));

  let toastTimer = null;
  function toast(message, kind) {
    const box = $('#toast');
    if (!box) return;
    box.textContent = message;
    box.className = 'toast show' + (kind ? ' ' + kind : '');
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => { box.className = 'toast' + (kind ? ' ' + kind : ''); }, 2600);
  }

  /** 让 canvas 在 DPR 下清晰，并返回上下文与逻辑尺寸。cssHeight 可选固定逻辑高度。 */
  function setupCanvas(canvas, cssHeight) {
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const rect = canvas.getBoundingClientRect();
    const cssW = rect.width || canvas.clientWidth || Number(canvas.getAttribute('width')) || 300;
    const cssH = cssHeight || rect.height || canvas.clientHeight || Number(canvas.getAttribute('height')) || 200;
    if (cssHeight) canvas.style.height = cssHeight + 'px';
    canvas.width = Math.round(cssW * dpr);
    canvas.height = Math.round(cssH * dpr);
    const ctx = canvas.getContext('2d');
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    return { ctx, w: cssW, h: cssH };
  }

  function clamp(v, lo, hi) { return v < lo ? lo : v > hi ? hi : v; }

  TS.Dom = { el, $, $$, toast, setupCanvas, clamp };
})();
