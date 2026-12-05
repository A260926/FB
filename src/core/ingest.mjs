// 入库适配器：把采样模块产出的“屏幕局部坐标原始观测”换算成纸面坐标观测，
// 并应用鼠标固定压力模式。坐标换算使用笔画开始时捕获的视图快照，
// 保证一笔之内即使视图控件变化，该笔仍处在同一个纸面坐标系中。

import { screenToPaper } from './transform.mjs';

/**
 * @param {object} o 原始观测 { t, x, y, p, tx, ty, src }（屏幕帧）
 * @param {object} viewSnapshot 笔画开始时的视图参数快照
 * @param {'device'|'fixed'} pressureMode
 * @param {number} fixedPressure
 * @returns 纸面帧观测（x/y 已换算；tx/ty 保留设备屏幕帧原始倾角，
 *          渲染时结合 stroke.rotation 再换算笔刷朝向）
 */
export function toPaperObservation(o, viewSnapshot, pressureMode = 'device', fixedPressure = 0.55) {
  const paper = screenToPaper({ x: o.x, y: o.y }, viewSnapshot);
  let p = o.p == null ? null : o.p;
  let pSource = p == null ? 'missing' : 'device';
  if (pressureMode === 'fixed') {
    p = Math.min(1, Math.max(0, Number.isFinite(fixedPressure) ? fixedPressure : 0.55));
    pSource = 'fixed';
  }
  return {
    t: o.t,
    x: paper.x,
    y: paper.y,
    p,
    tx: o.tx == null ? null : o.tx,
    ty: o.ty == null ? null : o.ty,
    src: o.src ?? 'main',
    pSource,
  };
}
