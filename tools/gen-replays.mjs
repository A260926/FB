#!/usr/bin/env node
// 生成三个教学场景回放文件到 web/replays/*.json。
// 每个回放是一串帧：{action} 与引擎在线 API 走同一条 Apply 路径；{check} 是内联断言，
// 由 Go 测试/CLI 与浏览器播放器共同求值。运行：node tools/gen-replays.mjs
import { writeFileSync, mkdirSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const outDir = join(root, 'web', 'replays');
mkdirSync(outDir, { recursive: true });

// ---------- 帧构造助手 ----------
const act = (action) => ({ action });
const check = (c, note) => ({ check: c, note });
const step = () => act({ type: 'step' });
const steps = (n) => Array.from({ length: n }, step);
const reset = () => act({ type: 'reset' });
const place = (car, floor) => act({ type: 'place_car', car_id: car, floor });
const hall = (floor, dir, id) => act({ type: 'hall_call', floor, dir, id });
const cancelHall = (id) => act({ type: 'cancel_hall', request_id: id });
const selectDest = (car, floor, passenger) =>
  act({ type: 'select_destination', car_id: car, floor, ...(passenger ? { passenger_id: passenger } : {}) });
const faultCar = (car) => act({ type: 'fault_car', car_id: car });
const rescueBegin = (car) => act({ type: 'rescue_begin', car_id: car });

// ---------- 断言助手 ----------
const ownerIs = (request, owner, note) => check({ type: 'request_owner', request, owner }, note);
const reqStatus = (request, status, note) => check({ type: 'request_status', request, status }, note);
const paxStatus = (passenger, status, note) => check({ type: 'passenger_status', passenger, status }, note);
const paxDest = (passenger, floor, note) => check({ type: 'passenger_destination', passenger, floors: [floor] }, note);
const committed = (car, floors, note) => check({ type: 'car_committed', car, floors }, note);
const committedStops = (car, stops, note) =>
  check({ type: 'car_committed_stops', car, stops: stops.map(([floor, dir]) => ({ floor, dir })) }, note);
const carMode = (car, mode, note) => check({ type: 'car_mode', car, mode }, note);
const carFloor = (car, floor, note) => check({ type: 'car_floor', car, floor }, note);
const carDoor = (car, door, note) => check({ type: 'car_door', car, door }, note);
const carFaulted = (car, faulted, note) => check({ type: 'car_faulted', car, faulted }, note);
const rescueStage = (car, stage, note) => check({ type: 'car_rescue_stage', car, stage }, note);
const frozen = (car, floors, note) => check({ type: 'car_frozen_committed', car, floors }, note);
const logHas = (text, note) => check({ type: 'log_contains', text }, note);
const allOwned = (note) => check({ type: 'all_requests_owned' }, note);

const doc = (id, title, description, frames) => ({
  format: 'elevator-replay/v1',
  id,
  title,
  description,
  floors: 8,
  frames
});

// ============================================================
// 场景一：同层反向呼叫
// 布置 A 在 4 层、B 在 1 层；同一层先后提交 4F 上行 H1 与 4F 下行 H2。
// 方向亲和调度把两个同层呼叫都判给就近的 A：
// A 先以上行方向开门接 H1、送 P1 到 7F，再换向以下行方向回到 4F 接 H2、送 P2 到 2F。
// ============================================================
const reverseSameFloor = doc(
  'reverse_same_floor',
  '场景一 · 同层反向呼叫',
  '同一楼层的上行/下行厅呼由同一台轿厢按方向腿分别服务：上行停站只消除上行请求，反向请求等待对应方向服务。',
  [
    reset(),
    place('A', 4),
    place('B', 1),
    hall(4, 'up', 'H1'),
    ownerIs('H1', 'A', '4F 上行呼梯优先分配给就在 4F 的 A'),
    reqStatus('H1', 'waiting', 'H1 尚未登乘'),
    committedStops('A', [[4, 'up']], 'A 立即承诺 4F 上行停站'),
    committed('B', [], 'B 布置在 1F 待机、无承诺'),
    hall(4, 'down', 'H2'),
    ownerIs('H2', 'A', 'B 在 1F 对 4F 下行属于反向转场；A 虽需走完上行腿再换向，但同层就近，代价更低'),
    committedStops('A', [[4, 'up']], '新的反向请求没有让 A 瞬间掉头：当前承诺仍是 4F 上行'),

    step(), // A 已在 4F → 进入到站待开门
    carMode('A', 'stopped', 'A 停在承诺层 4F，等待开门步'),
    step(), // 开门
    carDoor('A', 'open', 'A 执行开门逻辑步'),
    step(), // 服务：只登上行 H1
    reqStatus('H1', 'boarded', '上行 H1 在 4F 上行服务中登乘'),
    paxStatus('P1', 'onboard', 'H1 对应乘客 P1 登乘，等待选层'),
    reqStatus('H2', 'waiting', '同层下行 H2 方向不符，仍等待，未被消除'),
    logHas('同层反向厅呼 H2', '解释明确提示反向厅呼保留等待'),

    selectDest('A', 7, 'P1'),
    paxDest('P1', 7, '学生为 P1 选择目的层 7F'),
    committedStops('A', [[4, 'up'], [7, 'up']], '7F 按上行方向插入当前承诺序列，4F 停站仍在'),

    step(), // 关门（4F 服务结束，移除 4F 承诺）
    carDoor('A', 'closed', '关门逻辑步完成'),
    committed('A', [7], '4F 停站已结束，承诺序列只剩 7F'),

    ...steps(3), // 4→5→6→7 逐层移动（最后一步到达 7F 待开门）
    carFloor('A', 7, 'A 逐层到达 7F'),
    carMode('A', 'stopped', '到达承诺停站 7F'),
    step(), // 开门
    step(), // 服务：P1 下客
    paxStatus('P1', 'alighted', 'P1 在目的层 7F 正常下客'),
    reqStatus('H1', 'served', 'H1 行程完成'),
    step(), // 关门并移除 7F
    committed('A', [], '上行腿承诺全部完成'),

    step(), // 规划下行腿 [4↓]，并同步移动 7→6
    committedStops('A', [[4, 'down']], '上行腿结束后才换向：下行承诺 4F，方向为下行'),
    carFloor('A', 6, '换向后续逐层移动，第一步到 6F'),
    ...steps(2), // 6→5→4：第二步到达 4F 并进入待开门（开门由下一帧执行）
    carFloor('A', 4, 'A 回到 4F'),
    carMode('A', 'stopped', '到达 4F 下行承诺停站'),
    step(), // 下行开门
    carDoor('A', 'open', 'A 以对应下行方向开门'),
    step(), // 服务：登 H2
    reqStatus('H2', 'boarded', '同层反向 H2 现在获得下行方向服务，才被消除'),
    paxStatus('P2', 'onboard', 'H2 对应乘客 P2 登乘'),

    selectDest('A', 2, 'P2'),
    committedStops('A', [[4, 'down'], [2, 'down']], 'P2 目的层 2F 插入下行承诺序列'),
    step(), // 关门（移除 4F）
    committed('A', [2], '剩余承诺 2F'),
    ...steps(3), // 4→3→2 到达
    step(), // 开门
    step(), // P2 下客
    paxStatus('P2', 'alighted', 'P2 在 2F 下客'),
    reqStatus('H2', 'served', 'H2 行程完成'),
    step(), // 关门
    step(), // 无请求，待机
    carMode('A', 'parked', 'A 回到待机'),
    reqStatus('H1', 'served', 'H1 最终已送达'),
    reqStatus('H2', 'served', 'H2 最终已送达（反向等待规则成立）'),
    logHas('承诺', '日志包含承诺调度说明'),
  ]
);

// ============================================================
// 场景二：临近停站取消（对应 fixtures/sample.json 的公开约定）
// A 从 1F 接 2F 上行 H1，乘客 P1 选 7F；A 到 3F 时收到 5F 上行 H2，
// 承诺序列变为 [5,7]（与 sample 的 car{floor:3,committed:[5],inside:[7]} 同构）。
// A 再走一步到 4F（距 5F 仅 1 层，临近），学生取消 H2：
// 等待者撤销、H2 归属释放、P1 的 7F 目的层不变；5F 承诺因锁定而保留并仍执行。
// ============================================================
const nearStopCancel = doc(
  'near_stop_cancel',
  '场景二 · 临近停站取消',
  '取消只撤未登乘等待者；临近停站时承诺锁定，停站仍执行；轿内已选目的层不受影响。',
  [
    reset(),
    place('A', 1),
    hall(2, 'up', 'H1'),
    ownerIs('H1', 'A', '2F 上行分配给最近的 A'),
    committed('A', [2], 'A 承诺 2F'),
    step(), // 1→2 到达
    carFloor('A', 2, 'A 到达登乘层 2F'),
    carMode('A', 'stopped', '2F 到站待开门'),
    step(), // 开门
    step(), // 登 H1 → P1
    reqStatus('H1', 'boarded', 'H1 已登乘'),
    paxStatus('P1', 'onboard', 'P1 在轿内待选层'),
    selectDest('A', 7, 'P1'),
    paxDest('P1', 7, 'P1 选定 7F（该目的层此后不受任何厅呼取消影响）'),
    committedStops('A', [[2, 'up'], [7, 'up']], '2F 当前停站 + 7F 目的层承诺'),
    step(), // 关门，移除 2F
    committed('A', [7], '关门后承诺只剩轿内目的层 7F'),
    step(), // 2→3
    carFloor('A', 3, 'A 到达 3F，与公开样例 car.floor=3 一致'),

    hall(5, 'up', 'H2'),
    ownerIs('H2', 'A', '5F 上行与 A 当前上行腿同向且在前方，分配给 A'),
    committedStops('A', [[5, 'up'], [7, 'up']], '新厅呼插入为前方承诺 5F；7F 轿内目的层保留'),
    paxDest('P1', 7, '取消前 P1 目的层仍是 7F'),

    step(), // 3→4：此时距承诺停站 5F 仅 1 层 = 临近
    carFloor('A', 4, 'A 走到 4F，进入 5F 临近区间'),
    committed('A', [5, 7], '移动后承诺序列不变'),

    cancelHall('H2'),
    reqStatus('H2', 'cancelled', 'H2 是尚未登乘的等待者，取消成功'),
    ownerIs('H2', '', 'H2 归属释放（历史中保留 assigned→released 轨迹）'),
    paxDest('P1', 7, '核心断言：取消 5F 厅呼没有删除轿内 7F 目的层（对应 sample.expectedInsideDestinations=[7]）'),
    committed('A', [5, 7], '核心断言：临近取消不移除已锁定的 5F 承诺，承诺停站变化仅体现为来源撤销'),
    committedStops('A', [[5, 'up'], [7, 'up']], '序列方向与楼层顺序保持'),
    logHas('承诺锁定', '解释说明临近停站承诺锁定'),

    step(), // 4→5 到达被保留的 5F 空承诺停站
    carFloor('A', 5, 'A 仍按承诺到达 5F'),
    carMode('A', 'stopped', '保留的 5F 停站照常进入开门流程'),
    step(), // 开门
    carDoor('A', 'open', '5F 开门'),
    step(), // 服务：无匹配乘客
    logHas('承诺停站仍被执行', '即使厅呼已取消，锁定承诺仍完成停站作业'),
    reqStatus('H2', 'cancelled', 'H2 保持已取消，不会被重新接走'),

    step(), // 关门，移除 5F
    committed('A', [7], '5F 承诺执行完毕后移除，继续驶向 7F'),
    ...steps(2), // 5→6→7
    carFloor('A', 7, 'A 到达 P1 的目的层 7F'),
    step(), // 开门
    step(), // P1 下客
    paxStatus('P1', 'alighted', 'P1 在 7F 正常下客，行程未受取消影响'),
    reqStatus('H1', 'served', 'H1 正常送达'),
    step(), // 关门
    step(), // 待机
    carMode('A', 'parked', '场景结束 A 待机'),
  ]
);

// ============================================================
// 场景三：载客故障与救援
// A 载 P1（3F 登乘，目的 6F）运行到 5F；此时 A 还持有两个未登乘、且与当前上行腿
// 同向的厅呼：H2（6F 上行，并入 P1 的 6F 停站）、H3（7F 上行，插入 7F 承诺）。
// A 故障后：
//  - P1 → rescue_pending，目的层 6 保留，绝不转移给 B；
//  - H2/H3 释放并重新分配给唯一健康轿厢 B（B 从 8F 起步，先经历一次下行方向的
//    反向过滤：在 6F 开门但 H2 是上行故不接，随后换向上行依次接 H2→P2 送 8F、
//    H3→P3 也到 8F）；
//  - A 的救援经 rescue_begin 后由三个 step 推进：响应→应急开门→疏散完成。
// ============================================================
const loadedFault = doc(
  'loaded_fault',
  '场景三 · 载客故障与救援',
  '故障后未登乘请求重新分配给健康轿厢；轿内乘客进入明确待救援状态，由独立救援流程疏散，绝不直接挪到另一台。',
  [
    reset(),
    place('A', 1),
    place('B', 8),
    hall(3, 'up', 'H1'),
    ownerIs('H1', 'A', 'H1 分配给 A'),
    committed('A', [3], 'A 承诺 3F'),
    step(), // 1→2
    step(), // 2→3 到达
    carFloor('A', 3, 'A 到达 3F'),
    step(), // 开门
    step(), // 登 H1 → P1
    paxStatus('P1', 'onboard', 'P1 登乘 A'),
    selectDest('A', 6, 'P1'),
    committedStops('A', [[3, 'up'], [6, 'up']], 'P1 目的 6F 进入承诺'),
    step(), // 关门移除 3F
    committed('A', [6], 'A 仅剩 6F 目的承诺'),
    step(), // 3→4
    step(), // 4→5
    carFloor('A', 5, 'A 载着 P1 到 5F，距 6F 一层'),
    carMode('A', 'moving', 'A 处于逐层移动阶段（故障可发生在任意逻辑步之间）'),

    hall(6, 'up', 'H2'),
    ownerIs('H2', 'A', '6F 上行与 A 当前腿同向，H2 并入 A 的 6F 停站'),
    committedStops('A', [[6, 'up']], '6F 停站汇聚了 inside:P1 与 hall:H2 两个来源'),

    hall(7, 'up', 'H3'),
    ownerIs('H3', 'A', '7F 上行同样在 A 当前上行腿前方，插入承诺序列'),
    committedStops('A', [[6, 'up'], [7, 'up']], 'A 的承诺停站变为 [6,7]，方向始终上行'),
    allOwned('所有等待请求都有归属'),
    paxDest('P1', 6, '故障前 P1 目的层为 6F'),

    faultCar('A'),
    carFaulted('A', true, 'A 进入故障状态'),
    rescueStage('A', 'pending', 'A 的救援状态机初始为 pending（明确待救援）'),
    paxStatus('P1', 'rescue_pending', '载客故障：P1 立即进入 rescue_pending'),
    paxDest('P1', 6, 'P1 的 6F 目的层随救援记录保留，未被删除或转移'),
    committed('A', [], 'A 的活跃承诺序列清空（不再驱动）'),
    frozen('A', [6, 7], '故障前承诺 [6,7] 冻结为事故记录'),
    ownerIs('H2', 'B', '未登乘 H2 从 A 撤派，重新分配给健康轿厢 B'),
    ownerIs('H3', 'B', '未登乘 H3 同样重新分配给 B'),
    reqStatus('H2', 'waiting', 'H2 仍为等待者（未登乘）'),
    reqStatus('H3', 'waiting', 'H3 仍为等待者（未登乘）'),
    committedStops('B', [[6, 'down']], 'B 从 8F 起步，按最近扫描先规划下行腿到 6F（H2 为上行，方向不符将被过滤）'),
    logHas('待救援', '日志明确宣布轿内乘客进入待救援状态'),
    logHas('撤派', '日志记录未登乘请求撤派与重新分配'),

    rescueBegin('A'),
    rescueStage('A', 'responding', '学生/教员显式启动独立救援流程'),
    logHas('救援流程启动', '救援是独立作业，不并入 B 的服务'),

    step(), // 全局步：A 救援 responding→opening；B 8→7
    rescueStage('A', 'opening', '救援推进①：响应并就近平层准备'),
    carFloor('B', 7, 'B 同时逐层移动 8→7'),
    carMode('B', 'moving', 'B 继续群控服务'),

    step(), // A opening→evacuating（应急开门）；B 7→6 到达
    rescueStage('A', 'evacuating', '救援推进②：应急门打开'),
    carDoor('A', 'open', 'A 应急门开启'),
    carFloor('B', 6, 'B 到达 6F'),
    carMode('B', 'stopped', 'B 在 6F 待开门（下行服务方向）'),

    step(), // A evacuating→done（P1 疏散）；B 开门
    rescueStage('A', 'done', '救援推进③：疏散完成'),
    paxStatus('P1', 'rescued', 'P1 已通过救援疏散，状态 rescued（不是被挪到 B）'),
    carDoor('B', 'open', 'B 在 6F 开门'),
    carMode('B', 'open', 'B 进入服务步'),

    step(), // B 在 6F 下行服务：H2 上行方向不符，不接
    reqStatus('H2', 'waiting', 'H2 虽在 6F，但本次是下行服务，仍等待对应上行服务'),
    logHas('同层反向厅呼 H2', 'B 在 6F 开门时同样演示方向耦合过滤'),

    step(), // B 关门移除 6F 下行停站
    carDoor('B', 'closed', 'B 关闭 6F 门'),
    committed('B', [], '下行腿结束，H2/H3 仍在等待，等待下一上行腿规划'),

    step(), // B 规划上行腿 [6↑,7↑]，并因 6F 就在当前层进入待开门
    committedStops('B', [[6, 'up'], [7, 'up']], 'B 换向为上行：6F 接 H2、7F 接 H3'),
    carMode('B', 'stopped', 'B 在 6F 上行承诺停站待开门'),

    step(), // B 6F 上行开门
    carDoor('B', 'open', 'B 以匹配的上行方向开门'),
    step(), // 服务：登 H2 → P2
    reqStatus('H2', 'boarded', '重新分配的 H2 获得匹配上行服务并登乘 B'),
    paxStatus('P2', 'onboard', 'H2 对应乘客 P2 在 B 上'),

    selectDest('B', 8, 'P2'),
    committedStops('B', [[6, 'up'], [7, 'up'], [8, 'up']], 'P2 选 8F，追加为最远承诺'),
    step(), // 关门移除 6F
    committed('B', [7, 8], 'B 的承诺剩 7F（H3）与 8F（P2）'),
    step(), // 6→7 到达
    carFloor('B', 7, 'B 到达 7F'),
    carMode('B', 'stopped', '7F 上行停站待开门'),
    step(), // 开门
    step(), // 服务：登 H3 → P3
    reqStatus('H3', 'boarded', 'H3 在 7F 上行服务中登乘 B'),
    paxStatus('P3', 'onboard', 'H3 对应乘客 P3 在 B 上'),

    selectDest('B', 8, 'P3'),
    committedStops('B', [[7, 'up'], [8, 'up']], 'P3 也选 8F，与 P2 的目的层合并为同一停站'),
    step(), // 关门移除 7F
    committed('B', [8], 'B 驶向 8F'),
    step(), // 7→8 到达
    carFloor('B', 8, 'B 到达 8F'),
    carMode('B', 'stopped', '8F 停站待开门'),
    step(), // 开门
    step(), // 服务：P2、P3 同时在 8F 下客
    paxStatus('P2', 'alighted', 'P2 在 8F 下客'),
    paxStatus('P3', 'alighted', 'P3 在 8F 下客'),
    reqStatus('H2', 'served', 'H2 经撤派重分配后由 B 送达'),
    reqStatus('H3', 'served', 'H3 经撤派重分配后由 B 送达'),
    step(), // 关门
    step(), // 待机
    carMode('B', 'parked', 'B 完成全部重分配任务'),
    carFaulted('A', true, 'A 始终保持故障停用'),
    rescueStage('A', 'done', 'A 的救援流程保持完成态'),
    paxStatus('P1', 'rescued', '故障轿厢乘客走救援结局，未混入 B 的乘客表'),
  ]
);

const docs = [reverseSameFloor, nearStopCancel, loadedFault];
for (const d of docs) {
  const path = join(outDir, `${d.id}.json`);
  writeFileSync(path, JSON.stringify(d, null, 2) + '\n', 'utf8');
  const checks = d.frames.filter((f) => f.check).length;
  const actions = d.frames.filter((f) => f.action).length;
  console.log(`WROTE ${path} frames=${d.frames.length} actions=${actions} checks=${checks}`);
}
