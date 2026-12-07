import {mountScene} from '../app/scene.mjs';
import {createInspector} from '../app/inspector.mjs';
import {createRevealController} from '../app/reveal.mjs';

// 可操作示例：普通打开、展开并显露、关闭，记录 revealed / blocked / cancelled 三种结果。
// 紧凑场景把内层安全带压缩到容不下面板，用于实际演示 blocked。
const SCENES = {
  standard: {label: '标准场景', options: {innerTop: 20, anchorTop: 360}},
  compact: {label: '紧凑场景（容量不足）', options: {innerHeight: 100, panelHeight: 150}},
};

async function buildScene(holder, options) {
  const scene = mountScene(holder, options);
  const inspector = createInspector(scene.anchor, scene.panel);
  const controller = createRevealController({inspector, containers: scene.containers});
  scene.anchor.onclick = () => inspector.open();
  return {
    scene, inspector, controller,
    destroy() { controller.dispose(); inspector.destroy(); scene.destroy(); },
  };
}

export async function mount(root) {
  const holder = document.createElement('div');
  root.append(holder);

  const bar = document.createElement('div');
  bar.className = 'reveal-bar';
  bar.innerHTML = `
    <button type="button" data-act="open">普通打开</button>
    <button type="button" data-act="reveal">展开并显露</button>
    <button type="button" data-act="close">关闭</button>
    <button type="button" data-act="scene">切换场景</button>
    <span class="reveal-status" data-role="status">等待操作</span>
    <span class="reveal-scene" data-role="scene-label"></span>
    <ol class="reveal-log" data-role="log"></ol>`;
  root.prepend(bar);

  const statusEl = bar.querySelector('[data-role="status"]');
  const sceneLabelEl = bar.querySelector('[data-role="scene-label"]');
  const logEl = bar.querySelector('[data-role="log"]');
  const record = text => {
    statusEl.textContent = text;
    const item = document.createElement('li');
    item.textContent = `${new Date().toLocaleTimeString()} ${text}`;
    logEl.append(item);
  };

  let mode = 'standard';
  let current = await buildScene(holder, SCENES[mode].options);
  sceneLabelEl.textContent = SCENES[mode].label;

  bar.querySelector('[data-act="open"]').onclick = async () => {
    await current.inspector.open();
    record('普通打开：仅定位，不自动滚动');
  };
  // 直接调用 reveal：面板未打开时自然得到 cancelled，便于演示三种状态。
  bar.querySelector('[data-act="reveal"]').onclick = async () => {
    const result = await current.controller.reveal();
    record(`展开并显露：${result.status}`);
  };
  bar.querySelector('[data-act="close"]').onclick = () => {
    current.inspector.close();
    record('关闭详情');
  };
  bar.querySelector('[data-act="scene"]').onclick = async () => {
    current.destroy();
    holder.replaceChildren();
    mode = mode === 'standard' ? 'compact' : 'standard';
    current = await buildScene(holder, SCENES[mode].options);
    sceneLabelEl.textContent = SCENES[mode].label;
    record(`切换到${SCENES[mode].label}`);
  };

  return {
    get scene() { return current.scene; },
    get inspector() { return current.inspector; },
    get controller() { return current.controller; },
    destroy() {
      current.destroy();
      bar.remove();
      holder.remove();
    },
  };
}
