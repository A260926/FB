const {Sortable, Sensors} = appRequire('/src/index.js');

const demo = document.getElementById('demo');
const actions = document.getElementById('actions');
function logAction(message) {
  if (actions) actions.textContent += message + '\n';
}

demo.innerHTML = `
<h2>可键盘排序的内容块列表</h2>
<p class="hint">
  用 <kbd>Tab</kbd> 把焦点移到条目本身或它的手柄上：<kbd>Space</kbd> 拾取，再按 <kbd>Space</kbd> 提交，<kbd>Esc</kbd> 撤回。
  拾取后 <kbd>↑</kbd>/<kbd>↓</kbd> 移过同列表的相邻条目；<kbd>←</kbd>/<kbd>→</kbd> 在配置的容器顺序间切换，
  保持当前逻辑索引（目标较短则追加到末尾，空容器也能进入），到达边界时位置不变。
  条目内的输入框、文本域、下拉框和 contenteditable 中的按键不会启动排序；鼠标与触摸仍走原有行为。
</p>
<div class="demo-board">
  <ul id="demo-list-a" class="demo-list" aria-label="列表 A">
    <li class="item demo-item" id="demo-a1"><button type="button" class="handle demo-handle">标题块</button></li>
    <li class="item demo-item" id="demo-a2"><button type="button" class="handle demo-handle">正文块</button><input class="demo-input" value="表单值会保留" aria-label="正文块内输入框"/></li>
    <li class="item demo-item" id="demo-a3"><button type="button" class="handle demo-handle">图片块</button></li>
  </ul>
  <ul id="demo-list-b" class="demo-list" aria-label="列表 B">
    <li class="item demo-item" id="demo-b1"><button type="button" class="handle demo-handle">附件块</button></li>
    <li class="item demo-item" id="demo-b2"><button type="button" class="handle demo-handle">备注块</button></li>
  </ul>
  <ul id="demo-list-empty" class="demo-list demo-list--empty" aria-label="空列表"><li class="demo-empty-hint">空容器（可用 → 移入）</li></ul>
</div>
<p class="hint">事件日志（含 <code>sortable:stop</code> 的 <code>cancelled</code> 与恢复后的索引）：</p>
`;

const demoLists = [...demo.querySelectorAll('ul.demo-list')];

// KeyboardSensor is opt-in: without this sensors option the default
// MouseSensor/TouchSensor behavior is unchanged.
const options = {
  draggable: '.item',
  handle: '.handle',
  delay: 0,
};
if (Sensors.KeyboardSensor) {
  options.sensors = [Sensors.KeyboardSensor];
}

const manual = new Sortable(demoLists, options);

logAction('KeyboardSensor enabled=' + Boolean(Sensors.KeyboardSensor) + ' containers=' + demoLists.length);
for (const type of ['sortable:start', 'sortable:sorted', 'sortable:stop']) {
  manual.on(type, (e) => {
    if (type === 'sortable:start') {
      logAction(`${type} ${e.startContainer && e.startContainer.id}#${e.startIndex}`);
    } else if (type === 'sortable:sorted') {
      logAction(`${type} ${e.oldContainer && e.oldContainer.id}#${e.oldIndex} -> ${e.newContainer && e.newContainer.id}#${e.newIndex}`);
    } else {
      logAction(`${type} cancelled=${e.cancelled} ${e.oldContainer && e.oldContainer.id}#${e.oldIndex} -> ${e.newContainer && e.newContainer.id}#${e.newIndex}`);
    }
  });
}

// Demonstrate a business listener on the original handle surviving the whole
// keyboard session (node identity is preserved; no clone button replaces it).
demo.querySelectorAll('.demo-handle').forEach((handle) => {
  handle.addEventListener('click', () => {
    logAction(`business click on ${handle.textContent.trim()} (same original handle)`);
  });
});
