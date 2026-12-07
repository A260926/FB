import {render} from '../vendor/preact.module.js';
import {createLayerStore} from './store.mjs';
import {buildWorkbenchView} from './view.mjs';
import {createBoundaryManager} from './boundaries.mjs';

export function mountWorkbench(root, portalHost, {onDismiss} = {}) {
  const store = createLayerStore();
  const manager = createBoundaryManager({document: root.ownerDocument});
  let next = 0;
  const open = parentId => store.open({id: 'menu-' + (++next), parentId, label: parentId ? '更多操作' : '工具菜单'});
  // id -> {handle, roots, parentId}
  const registrations = new Map();

  // 每次渲染后按实际 portal article 同步注册；只有根或父关系真正变化才 update。
  const syncBoundaries = layers => {
    const live = new Set(layers.map(item => item.id));
    for (const id of [...registrations.keys()]) {
      if (!live.has(id)) {
        registrations.get(id).handle.dispose();
        registrations.delete(id);
      }
    }
    for (const item of layers) {
      const article = portalHost.querySelector('[data-layer="' + item.id + '"]');
      if (!article) continue;
      const roots = [article];
      const known = registrations.get(item.id);
      if (!known) {
        const handle = manager.register({
          id: item.id,
          parentId: item.parentId,
          roots,
          onDismiss: payload => {
            onDismiss?.(payload);
            store.close(item.id);
          },
        });
        registrations.set(item.id, {handle, roots, parentId: item.parentId});
      } else {
        const rootsChanged = known.roots.length !== roots.length || known.roots.some((node, index) => node !== roots[index]);
        const parentChanged = known.parentId !== item.parentId;
        if (rootsChanged || parentChanged) {
          known.handle.update({
            ...(parentChanged ? {parentId: item.parentId} : {}),
            ...(rootsChanged ? {roots} : {}),
          });
          known.roots = roots;
          known.parentId = item.parentId;
        }
      }
    }
  };

  const draw = () => {
    render(buildWorkbenchView({layers: store.snapshot(), portalHost, onOpen: open, onClose: store.close}), root);
    syncBoundaries(store.snapshot());
  };
  const unsubscribe = store.subscribe(draw);
  draw();
  return {
    store,
    open,
    close: store.close,
    destroy() {
      unsubscribe();
      store.destroy();
      registrations.clear();
      manager.dispose();
      render(null, root);
    },
  };
}
