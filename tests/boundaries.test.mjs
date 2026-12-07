import {scenario, mouse, input, frame} from '../tools/harness.mjs';
import {createBoundaryManager} from '../app/boundaries.mjs';
import {mountWorkbench} from '../app/workbench.mjs';

const OUTSIDE = [940, 700];
const center = el => {
  const r = el.getBoundingClientRect();
  return [r.x + r.width / 2, r.y + r.height / 2];
};
const press = (x, y) => mouse('mousePressed', x, y);
const release = (x, y) => mouse('mouseReleased', x, y);
const move = (x, y) => mouse('mouseMoved', x, y);
const pair = async (a, b) => { await press(a[0], a[1]); await release(b[0], b[1]); await frame(); };
const clickAt = async p => pair(p, p);

function box(id, x, y, w = 140, h = 90) {
  const el = document.createElement('div');
  el.id = id;
  el.className = 'test-box';
  el.style.cssText = `position:absolute;left:${x}px;top:${y}px;width:${w}px;height:${h}px;background:#fff;border:2px solid #345`;
  el.textContent = id;
  document.body.append(el);
  return el;
}
const touchPoint = (x, y) => ({x, y, radiusX: 1, radiusY: 1, force: 0.5});
const touchStart = p => input('Input.dispatchTouchEvent', {type: 'touchStart', touchPoints: [touchPoint(p[0], p[1])]});
const touchEnd = () => input('Input.dispatchTouchEvent', {type: 'touchEnd', touchPoints: []});
const touchCancel = () => input('Input.dispatchTouchEvent', {type: 'touchCancel', touchPoints: []});
const touchTap = async p => { await touchStart(p); await touchEnd(); await frame(); };
const expectTypeError = (fn, check, label) => {
  let err = null;
  try { fn(); } catch (e) { err = e; }
  check(err instanceof TypeError, label + ' throws TypeError');
};

export default async function registerBoundaries() {
  // CDP 触摸回放默认还会合成兼容鼠标事件；抑制它们，保证触摸只产生 touch 类型 pointer 事件，
  // 不影响边界管理器监听的 pointerdown/pointerup。
  const suppressCompatMouse = event => event.preventDefault();
  document.addEventListener('touchstart', suppressCompatMouse, {passive: false});
  // ---- ownership：逻辑归属、共享容器、多 root、物理包含与注册校验 ----
  await scenario('ownership', async ({check, equal}) => {
    const manager = createBoundaryManager({document});
    const host = document.createElement('div');
    host.style.cssText = 'position:absolute;left:560px;top:420px;width:300px;height:220px;border:2px dashed #888';
    const parentArticle = box('own-parent', 580, 440, 120, 80);
    const childArticle = box('own-child', 720, 440, 120, 80);
    host.append(parentArticle, childArticle);
    document.body.append(host);
    check(host.contains(parentArticle) && host.contains(childArticle), 'articles physically live in the shared host');

    const calls = [];
    const parentHandle = manager.register({id: 'p', roots: [parentArticle], onDismiss: e => calls.push(e.id)});
    const childHandle = manager.register({id: 'c', parentId: 'p', roots: [childArticle], onDismiss: e => calls.push(e.id)});

    // 共享 host 的空白区域不属于任何层：两端都在 host 空白处 → 先关最上层 c。
    await clickAt([600, 600]);
    equal(calls, ['c'], 'topmost logical child dismissed first from shared host gap');
    childHandle.dispose();
    await clickAt(OUTSIDE);
    equal(calls, ['c', 'p'], 'next outside gesture dismisses the parent');

    // 子层内部按下、外部抬起；外部按下拖进子菜单：均保留。
    const c2Calls = [];
    const h2 = manager.register({id: 'c2', parentId: 'p', roots: [childArticle], onDismiss: () => c2Calls.push(1)});
    await pair(center(childArticle), OUTSIDE);
    equal(c2Calls, [], 'press inside logical child and release outside keeps layers');
    await pair(OUTSIDE, center(childArticle));
    equal(c2Calls, [], 'press outside and drag into submenu keeps layers');

    // 多 root：物理上位于别处的触发按钮也算该层内部。
    const trigger = box('own-trigger', 40, 420, 100, 40);
    h2.update({roots: [childArticle, trigger]});
    await pair(center(trigger), OUTSIDE);
    equal(c2Calls, [], 'trigger button root counts as inside even outside the article');

    // 无亲缘层物理相互包含：各自按自己的 root 判定，不自动合并归属。
    const outer = box('own-outer', 60, 540, 260, 120);
    const inner = box('own-inner', 90, 570, 100, 60);
    const nestedCalls = [];
    manager.register({id: 'outer', roots: [outer], onDismiss: () => nestedCalls.push('outer')});
    manager.register({id: 'inner', roots: [inner], onDismiss: () => nestedCalls.push('inner')});
    await pair([250, 600], OUTSIDE); // 起点只在 outer 内：outer 起始内部，inner 两端外部
    equal(nestedCalls, ['inner'], 'unrelated nested roots keep separate ownership');

    // 注册校验：重复 id、未知父亲、环、非法 roots、dispose 后注册都抛 TypeError 且状态不变。
    expectTypeError(() => manager.register({id: 'p', roots: [parentArticle], onDismiss() {}}), check, 'duplicate id');
    expectTypeError(() => manager.register({id: 'x', parentId: 'missing', roots: [outer], onDismiss() {}}), check, 'unknown parent');
    expectTypeError(() => parentHandle.update({parentId: 'p'}), check, 'self cycle');
    expectTypeError(() => manager.register({id: 'bad-roots', roots: [], onDismiss() {}}), check, 'empty roots');
    expectTypeError(() => manager.register({id: 'detached', roots: [document.createElement('div')], onDismiss() {}}), check, 'detached root');
    equal(nestedCalls, ['inner'], 'failed registrations leave state unchanged');
    manager.dispose();
    expectTypeError(() => manager.register({id: 'after', roots: [outer], onDismiss() {}}), check, 'register after dispose');
    for (const el of [host, trigger, outer, inner]) el.remove();
  });

  // ---- gestures：跨边界按下抬起、捕获、中途开层、多指针、非主键 ----
  await scenario('gestures', async ({check, equal}) => {
    const manager = createBoundaryManager({document});
    const a = box('g-a', 60, 60, 160, 100);
    const b = box('g-b', 300, 60, 160, 100);
    const calls = [];
    const ha = manager.register({id: 'a', roots: [a], onDismiss: () => calls.push('a')});
    const hb = manager.register({
      id: 'b', roots: [b],
      onDismiss: () => { calls.push('b'); ha.dispose(); },
    });

    // 一笔手势最多一次回调：b 的回调里同步移除 a，a 不会再被本笔关闭。
    await clickAt(OUTSIDE);
    equal(calls, ['b'], 'exactly one dismiss callback per gesture');
    hb.dispose();

    // 菜单内按下拖到外面，保留。
    const c = box('g-c', 60, 220, 160, 100);
    const cCalls = [];
    const hc = manager.register({id: 'c', roots: [c], onDismiss: () => cCalls.push(1)});
    await press(...center(c)); await move(...OUTSIDE); await release(...OUTSIDE); await frame();
    equal(cCalls, [], 'inside press dragged out does not dismiss');
    hc.dispose();

    // 真实 pointer capture：抬起 target 被捕获元素改写，但按坐标命中层内 → 不关。
    const captor = box('g-captor', 560, 220, 160, 60);
    let upTarget = null;
    captor.addEventListener('pointerdown', e => captor.setPointerCapture(e.pointerId));
    captor.addEventListener('pointerup', e => { upTarget = e.target; });
    const d = box('g-d', 60, 360, 160, 100);
    const dCalls = [];
    const hd = manager.register({id: 'd', roots: [d], onDismiss: () => dCalls.push(1)});
    await press(...center(captor)); await move(...center(d)); await release(...center(d)); await frame();
    check(upTarget === captor, 'pointer capture retargeted pointerup to captor');
    equal(dCalls, [], 'release coordinate hits layer despite captured target');
    hd.dispose();

    // 手势进行中新开的层不接收旧手势。
    const e = box('g-e', 300, 360, 140, 90);
    const f = box('g-f', 500, 360, 140, 90);
    const eCalls = [], fCalls = [];
    const he = manager.register({id: 'e', roots: [e], onDismiss: () => eCalls.push(1)});
    await press(...OUTSIDE);
    const hf = manager.register({id: 'f', roots: [f], onDismiss: () => fCalls.push(1)});
    await release(...OUTSIDE); await frame();
    equal(fCalls, [], 'layer opened mid-gesture never receives the stale gesture');
    equal(eCalls, [1], 'frozen eligible layer still dismisses on outside release');
    he.dispose(); hf.dispose();

    // 非主键（右键）不触发关闭。
    const g = box('g-g', 60, 500, 140, 80);
    const gCalls = [];
    manager.register({id: 'g', roots: [g], onDismiss: () => gCalls.push(1)});
    await input('Input.dispatchMouseEvent', {type: 'mousePressed', x: OUTSIDE[0], y: OUTSIDE[1], button: 'right', buttons: 2, clickCount: 1});
    await input('Input.dispatchMouseEvent', {type: 'mouseReleased', x: OUTSIDE[0], y: OUTSIDE[1], button: 'right', buttons: 0, clickCount: 1});
    await frame();
    equal(gCalls, [], 'non-primary button never dismisses');

    // 多根指针互不覆盖：两根触摸同时按下，先后抬起各关一层，互不覆盖。
    const h = box('g-h', 300, 500, 140, 80);
    const order = [];
    const hh = manager.register({
      id: 'h', roots: [h],
      onDismiss: () => { order.push('h'); hh.dispose(); },
    });
    const p0 = [820, 640], p1 = [880, 640];
    await input('Input.dispatchTouchEvent', {type: 'touchStart', touchPoints: [touchPoint(p0[0], p0[1]), touchPoint(p1[0], p1[1])]});
    await input('Input.dispatchTouchEvent', {type: 'touchEnd', touchPoints: [touchPoint(p1[0], p1[1])]});
    await frame();
    equal(order, ['h'], 'first lifted finger closes the topmost layer');
    await input('Input.dispatchTouchEvent', {type: 'touchEnd', touchPoints: []});
    await frame();
    equal(gCalls, [1], 'the other finger independently closes the next layer');

    // 原始 manager 的实验层全部收尾，避免干扰下面的真实工作台。
    manager.dispose();
    for (const el of [a, b, c, captor, d, e, f, g, h]) el.remove();

    // 跨 Portal 的真实工作台：内部操作保留，外部一笔只关一层；普通按钮与原生监听照常。
    const wbRoot = document.createElement('main');
    const wbHost = document.createElement('div');
    document.body.append(wbRoot, wbHost);
    const app = mountWorkbench(wbRoot, wbHost);
    const parent = app.open(null);
    app.open(parent.id);
    await frame();
    const childArticle = wbHost.querySelectorAll('article')[1];
    check(childArticle && !wbRoot.contains(childArticle), 'child rendered through portal outside workbench root');
    await clickAt(center(childArticle.querySelector('strong')));
    equal(app.store.snapshot().length, 2, 'cross-portal internal press/release keeps menu tree');
    let nativeClicks = 0;
    const nativeListener = () => { nativeClicks++; };
    document.addEventListener('click', nativeListener);
    await clickAt(OUTSIDE);
    equal(app.store.snapshot().map(x => x.id), [parent.id], 'one outside gesture closes only the child in real workbench');
    const openBtn = wbRoot.querySelector('#open-menu');
    await clickAt(center(openBtn));
    const remaining = app.store.snapshot();
    equal(remaining.length, 1, 'outside click dismisses old menu and ordinary button opens a fresh one');
    check(remaining[0].id !== parent.id, 'fresh menu came from the Preact button click');
    check(nativeClicks >= 1, 'other page native listeners still receive clicks');
    document.removeEventListener('click', nativeListener);
    app.destroy();
    wbRoot.remove(); wbHost.remove();
  });

  // ---- lifecycle：级联移除、重注册、失效、cancel/blur/dispose 清理 ----
  await scenario('lifecycle', async ({check, equal}) => {
    const manager = createBoundaryManager({document});
    const a = box('l-a', 60, 60, 150, 90);
    const b = box('l-b', 260, 60, 150, 90);
    const c = box('l-c', 460, 60, 150, 90);
    const calls = [];
    const ha = manager.register({id: 'a', roots: [a], onDismiss: () => calls.push('a')});
    const hb = manager.register({id: 'b', parentId: 'a', roots: [b], onDismiss: () => calls.push('b')});
    manager.register({id: 'c', parentId: 'b', roots: [c], onDismiss: () => calls.push('c')});

    // 父 handle 移除连带全部逻辑后代，且幂等。
    ha.dispose();
    ha.dispose();
    const reA = manager.register({id: 'a', roots: [a], onDismiss: () => calls.push('a2')});
    const reB = manager.register({id: 'b', roots: [b], onDismiss: () => calls.push('b2')});
    await clickAt(OUTSIDE);
    equal(calls, ['b2'], 'descendants were removed and same ids can register fresh');
    reA.dispose(); reB.dispose();

    // 卸载后同 id 重注册：等待中的旧手势不能关闭新实例。
    const stale = manager.register({id: 'stale', roots: [a], onDismiss: () => calls.push('stale')});
    await press(...center(a)); // 起点在旧实例内部，旧实例随后被卸载
    stale.dispose();
    const fresh = manager.register({id: 'stale', roots: [b], onDismiss: () => calls.push('stale2')});
    await release(...OUTSIDE); await frame();
    equal(calls, ['b2'], 're-registered same id is invisible to the stale gesture');
    await clickAt(OUTSIDE);
    equal(calls, ['b2', 'stale2'], 'a fresh gesture reaches the new instance');
    fresh.dispose();

    // roots 变化使等待资格失效。
    const moved = box('l-moved', 700, 60, 120, 80);
    const moved2 = box('l-moved2', 840, 60, 120, 80);
    const mCalls = [];
    const hMoved = manager.register({id: 'm', roots: [moved], onDismiss: () => mCalls.push(1)});
    await press(880, 100);
    hMoved.update({roots: [moved2]});
    await release(880, 100); await frame();
    equal(mCalls, [], 'root change invalidates the waiting eligibility');
    await clickAt([80, 260]);
    equal(mCalls, [1], 'updated layer dismisses on a later valid gesture');
    hMoved.dispose(); moved.remove(); moved2.remove();

    // 父关系变化同样使旧资格失效，且 update 不改变注册栈序（y 先注册、x 后注册）。
    const x = box('l-x', 60, 300, 120, 80);
    const y = box('l-y', 240, 300, 120, 80);
    const xCalls = [];
    manager.register({id: 'y', roots: [y], onDismiss: () => calls.push('y')});
    const hx = manager.register({id: 'x', roots: [x], onDismiss: () => xCalls.push(1)});
    await press(640, 340);
    hx.update({parentId: 'y'});
    await release(640, 340); await frame();
    equal(xCalls, [], 'parent change invalidates the stale eligibility');
    await clickAt([640, 480]);
    equal(xCalls, [1], 'update preserves registration stack order, x still on top');

    // pointercancel 清掉该指针的等待状态。
    const t = box('l-t', 60, 440, 120, 80);
    const tCalls = [];
    manager.register({id: 't', roots: [t], onDismiss: () => tCalls.push(1)});
    await touchStart([820, 480]);
    await touchCancel();
    await touchEnd();
    await touchTap([820, 480]);
    equal(tCalls, [1], 'canceled pointer waits for a brand new gesture');

    // window blur 清掉全部等待状态。
    const u = box('l-u', 240, 440, 120, 80);
    const uCalls = [];
    manager.register({id: 'u', roots: [u], onDismiss: () => uCalls.push(1)});
    await press(640, 520);
    window.dispatchEvent(new Event('blur'));
    await release(640, 520); await frame();
    equal(uCalls, [], 'blur discards all pending pointers');

    // manager.dispose 移除监听并清空状态，之后输入无回调。
    const before = calls.length;
    manager.dispose();
    manager.dispose();
    await clickAt(OUTSIDE);
    equal(calls.length, before, 'disposed manager ignores further pointer input');
    expectTypeError(() => manager.register({id: 'z', roots: [u], onDismiss() {}}), check, 'register after dispose');
    for (const el of [a, b, c, x, y, t, u]) el.remove();
  });
}
