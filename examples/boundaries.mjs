import {mountWorkbench} from '../app/workbench.mjs';

// 可操作的嵌套菜单与共享 Portal 容器演示：
// 多个层逻辑上属于同一菜单树，物理上都渲染进共享 portalHost；
// 容器本身不属于任何层，外部按下+抬起才会关闭最上层的一个实例。
export async function mount(root) {
  const documentRef = root.ownerDocument;
  const portalHost = documentRef.createElement('div');
  portalHost.id = 'demo-portal-host';
  portalHost.className = 'shared-portal-host';

  const panel = documentRef.createElement('section');
  panel.className = 'boundary-demo';
  panel.innerHTML =
    '<h2>外部指针关闭演示</h2>' +
    '<p class="hint">在菜单外按下并抬起（两端都在外）才关闭最上层；菜单内按下拖出、或外部按下拖入子菜单都会保留。</p>' +
    '<div class="demo-controls">' +
      '<button type="button" id="demo-open-root">打开根菜单</button>' +
      '<button type="button" id="demo-open-child">再开一层子菜单</button>' +
      '<button type="button" id="demo-native">其他页面原生按钮</button>' +
    '</div>' +
    '<pre id="dismiss-log" class="dismiss-log"></pre>';

  // 工作台渲染进自己的容器，避免 render 影响演示面板里的原生节点。
  const workbenchRoot = documentRef.createElement('div');
  workbenchRoot.className = 'demo-workbench';
  panel.append(workbenchRoot);
  root.append(panel, portalHost);

  const log = panel.querySelector('#dismiss-log');
  const records = [];
  const writeLog = line => {
    records.push(line);
    log.textContent = records.join('\n') + '\n';
  };
  writeLog('关闭记录：');

  const app = mountWorkbench(workbenchRoot, portalHost, {
    onDismiss({id, pointerId, reason}) {
      writeLog(`onDismiss id=${id} pointerId=${pointerId} reason=${reason}`);
    },
  });

  panel.querySelector('#demo-open-root').addEventListener('click', () => {
    app.open(null);
  });
  panel.querySelector('#demo-open-child').addEventListener('click', () => {
    const layers = app.store.snapshot();
    const top = layers[layers.length - 1];
    if (top) app.open(top.id);
    else writeLog('没有可挂载的父层，先打开根菜单');
  });
  panel.querySelector('#demo-native').addEventListener('click', () => {
    writeLog('原生按钮点击正常（不经边界管理器）');
  });

  let destroyed = false;
  const destroy = () => {
    if (destroyed) return;
    destroyed = true;
    app.destroy();
    portalHost.remove();
    panel.remove();
  };

  return {app, portalHost, destroy};
}
