/* 大屏：只渲染当前问题卡；轮询控制台状态，不显示分支/覆盖/计时等操作信息 */
(function () {
  'use strict';
  const { esc, getView, toast } = window.EXAM;
  const sid = window.EXAM.getSid();
  const card = document.getElementById('card');
  const dot = document.getElementById('dot');
  const dotText = document.getElementById('dotText');
  let lastKey = '';

  function renderWaiting(html) {
    card.innerHTML = '<div class="screen-waiting">' + html + '</div>';
  }

  function renderQuestion(c) {
    // 内容未变化时不重绘，避免全屏时文字闪烁/选择丢失
    const key = c.id + '|' + c.stem;
    if (key === lastKey) return;
    lastKey = key;
    card.innerHTML =
      '<div class="screen-code">' + esc(c.code || c.id) + '</div>' +
      (c.title ? '<div class="screen-title">' + esc(c.title) + '</div>' : '') +
      '<div class="screen-stem">' + esc(c.stem) + '</div>';
  }

  async function poll() {
    if (!sid) {
      dot.classList.add('off');
      dotText.textContent = '未绑定会话';
      renderWaiting('请先在教员控制台开始会话，<br>然后从控制台点击「🖥️ 大屏」打开本页。');
      return;
    }
    try {
      const v = await getView(sid);
      dot.classList.remove('off');
      dotText.textContent = '已同步 · ' + new Date().toLocaleTimeString('zh-CN', { hour12: false });
      if (v.currentCard) renderQuestion(v.currentCard);
      else renderWaiting('当前没有进行中的问题。');
    } catch (e) {
      dot.classList.add('off');
      dotText.textContent = '连接中断，重试中…';
      if (lastKey === '') renderWaiting('无法连接控制台服务，<br>请确认 Go 服务正在运行。');
    }
  }

  document.getElementById('btnFullscreen').addEventListener('click', () => {
    if (document.fullscreenElement) {
      document.exitFullscreen && document.exitFullscreen();
    } else {
      document.documentElement.requestFullscreen && document.documentElement.requestFullscreen().catch(() => {
        toast('浏览器阻止了全屏请求，可按 F11 全屏', 'warn');
      });
    }
  });

  poll();
  setInterval(poll, 1000);
})();
