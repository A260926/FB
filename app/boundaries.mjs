// 外部指针手势关闭：按逻辑层级（而非物理 DOM 归属）判断按下/抬起是否在层外。
// 仅监听 document 捕获阶段的 pointerdown/pointerup/pointercancel 与 window blur，
// 不阻止默认行为、不停止原生传播、不重派事件。

const isElement = value => value instanceof Element;

export function createBoundaryManager({document} = {}) {
  if (typeof document?.addEventListener !== 'function' ||
      typeof document?.elementFromPoint !== 'function') {
    throw new TypeError('createBoundaryManager requires a document');
  }
  const win = document.defaultView;
  let disposed = false;
  // 注册顺序即从上到下的栈序，最近注册在最上层；parentId 不改变顺序。
  const instances = [];
  const byId = new Map();
  // pointerId -> 等待中的手势记录
  const gestures = new Map();

  const ancestorsOf = item => {
    const out = [];
    let cur = item;
    const seen = new Set();
    while (cur && cur.parentId !== null) {
      const parent = byId.get(cur.parentId);
      if (!parent || seen.has(parent.id)) break;
      seen.add(parent.id);
      out.push(parent);
      cur = parent;
    }
    return out;
  };
  const descendantsOf = item => {
    const out = [];
    const walk = parent => {
      for (const candidate of instances) {
        if (candidate.parentId === parent.id) {
          out.push(candidate);
          walk(candidate);
        }
      }
    };
    walk(item);
    return out;
  };

  // 实际命中元素是否位于该层任一 root，或其任意逻辑后代的 root 内。
  // scopes 在按下时冻结，手势期间新开的层不会进入旧手势的判定。
  const hitInside = (scopes, x, y) => {
    let hit = null;
    try { hit = document.elementFromPoint(x, y); } catch { hit = null; }
    if (!hit || !isElement(hit)) return false;
    for (const scope of scopes) {
      for (const root of scope.roots) {
        if (root.isConnected && root.contains(hit)) return true;
      }
    }
    return false;
  };

  // 使涉及实例在所有等待手势中的资格失效。
  const invalidate = targets => {
    if (!targets.size || !gestures.size) return;
    for (const gesture of gestures.values()) {
      for (const entry of gesture.entries) {
        if (entry.valid && targets.has(entry.instance)) entry.valid = false;
      }
    }
  };

  function onPointerDown(event) {
    if (disposed || event.button !== 0) return;
    // 冻结当前活动实例与栈顺序：最近注册在最上层，自上而下保存。
    const entries = [...instances].reverse().map(instance => {
      // 同时冻结逻辑后代作用域，手势期间新开的层不接收这笔旧手势。
      const scopes = [instance, ...descendantsOf(instance)];
      return {
        instance,
        scopes,
        valid: true,
        startInside: hitInside(scopes, event.clientX, event.clientY),
      };
    });
    gestures.set(event.pointerId, {entries});
  }

  function onPointerUp(event) {
    if (disposed || event.button !== 0) return;
    const gesture = gestures.get(event.pointerId);
    if (!gesture) return; // 没有有效 pointerdown 的 up 无效果
    // 先结束当前指针记录，再进入任何用户回调。
    gestures.delete(event.pointerId);
    for (const entry of gesture.entries) {
      if (!entry.valid || entry.startInside) continue;
      const {instance} = entry;
      // 资格仍在（未被移除/更新）且抬起位置也在外部，才可能关闭。
      if (byId.get(instance.id) !== instance) continue;
      if (hitInside(entry.scopes, event.clientX, event.clientY)) continue;
      const {id} = instance;
      try {
        instance.onDismiss({id, pointerId: event.pointerId, reason: 'outside-pointer'});
      } finally {
        // 一笔手势最多回调一次：即便回调里同步移除自己、关闭父层或另开菜单，
        // 也不会继续关闭栈中的其他实例。
      }
      return;
    }
  }

  function onPointerCancel(event) {
    gestures.delete(event.pointerId);
  }

  function onBlur() {
    gestures.clear();
  }

  document.addEventListener('pointerdown', onPointerDown, true);
  document.addEventListener('pointerup', onPointerUp, true);
  document.addEventListener('pointercancel', onPointerCancel, true);
  if (win) win.addEventListener('blur', onBlur, true);

  function register({id, parentId = null, roots, onDismiss}) {
    if (disposed) throw new TypeError('Boundary manager has been disposed');
    if (!id || typeof id !== 'string') throw new TypeError('id must be a non-empty string');
    if (byId.has(id)) throw new TypeError('Duplicate active layer id: ' + id);
    if (parentId !== null && (typeof parentId !== 'string' || !byId.has(parentId))) {
      throw new TypeError('Unknown parentId: ' + String(parentId));
    }
    if (!Array.isArray(roots) || roots.length === 0 || !roots.every(isElement) ||
        !roots.every(root => root.isConnected && root.ownerDocument === document)) {
      throw new TypeError('roots must be a non-empty array of connected elements in this document');
    }
    if (typeof onDismiss !== 'function') throw new TypeError('onDismiss must be a function');

    const instance = {id, parentId, roots: [...new Set(roots)], onDismiss};
    instances.push(instance);
    byId.set(id, instance);
    return {
      update({parentId: nextParent, roots: nextRoots} = {}) {
        if (disposed) throw new TypeError('Boundary manager has been disposed');
        if (byId.get(id) !== instance) throw new TypeError('Layer is no longer registered: ' + id);
        const affected = new Set([instance, ...ancestorsOf(instance), ...descendantsOf(instance)]);
        // 先完成全部校验，任一非法都保持原状态。
        if (nextParent !== undefined) {
          if (nextParent !== null && (typeof nextParent !== 'string' || !byId.has(nextParent))) {
            throw new TypeError('Unknown parentId: ' + String(nextParent));
          }
          if (nextParent !== null) {
            // 环检测：新父亲不能是本实例或其后代。
            if (nextParent === id) throw new TypeError('Cycle detected for: ' + id);
            let cur = byId.get(nextParent);
            const seen = new Set();
            while (cur) {
              if (cur.id === id) throw new TypeError('Cycle detected for: ' + id);
              if (seen.has(cur.id)) break;
              seen.add(cur.id);
              cur = cur.parentId === null ? null : byId.get(cur.parentId);
            }
          }
        }
        let normalizedRoots;
        if (nextRoots !== undefined) {
          if (!Array.isArray(nextRoots) || nextRoots.length === 0 || !nextRoots.every(isElement) ||
              !nextRoots.every(root => root.isConnected && root.ownerDocument === document)) {
            throw new TypeError('roots must be a non-empty array of connected elements in this document');
          }
          normalizedRoots = [...new Set(nextRoots)];
        }
        if (nextParent !== undefined) instance.parentId = nextParent;
        if (normalizedRoots) instance.roots = normalizedRoots;
        // 更新后旧、新祖先及逻辑后代的等待资格一并失效。
        const refreshed = new Set([instance, ...ancestorsOf(instance), ...descendantsOf(instance)]);
        for (const item of refreshed) affected.add(item);
        invalidate(affected);
      },
      dispose() {
        if (byId.get(id) !== instance) return; // 幂等
        const affected = new Set([instance, ...ancestorsOf(instance), ...descendantsOf(instance)]);
        const removed = new Set([instance, ...descendantsOf(instance)]);
        for (const target of removed) {
          const index = instances.indexOf(target);
          if (index !== -1) instances.splice(index, 1);
          byId.delete(target.id);
        }
        invalidate(affected);
      },
    };
  }

  return {
    register,
    dispose() {
      if (disposed) return; // 幂等
      disposed = true;
      document.removeEventListener('pointerdown', onPointerDown, true);
      document.removeEventListener('pointerup', onPointerUp, true);
      document.removeEventListener('pointercancel', onPointerCancel, true);
      if (win) win.removeEventListener('blur', onBlur, true);
      gestures.clear();
      instances.length = 0;
      byId.clear();
    },
  };
}
