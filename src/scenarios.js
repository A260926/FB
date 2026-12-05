/*
 * 教学用例场景定义。每个场景包含程序、可选延迟配置与“期望值”，
 * 供 UI 的“材料”下拉、控制台工具和测试复用。
 * 期望值只描述关键教学结论，不锁定每一个无关紧要的周期细节。
 */

export const SCENARIOS = [
  {
    id: 'sample-branch-discards-trap',
    title: '公开样例：分支走错路径丢弃年轻 TRAP',
    category: '错路径异常',
    description:
      'BRANCH true,target 预测不跳转，实际跳转。年轻的 TRAP 会先执行完成并挂起异常，' +
      '但分支随后提交并判定走错路径，TRAP 必须随年轻指令一起丢弃，异常不得报告。',
    program: ['MOVI r1,1', 'BRANCH true,target', 'TRAP', 'target: MOVI r2,2'],
    config: { latencies: { MOVI: 2, BRANCH: 2, TRAP: 1 } },
    expectations: {
      trapReported: false,
      reportDelayedUntilHead: false,
      committedProgramIndices: [0, 1, 3],
      discardedArmedTraps: ['#2'],
      finalArch: { r1: 1, r2: 2 },
    },
  },
  {
    id: 'trap-at-head',
    title: '精确异常：TRAP 必须成为 ROB 队首才报告',
    category: '精确异常',
    description:
      'TRAP 执行完成当周期只挂起异常；它前面有一条延迟 8 周期的 MUL，' +
      'TRAP 必须等 MUL 提交、自己成为 ROB 队首后才报告，且其后的 MOVI 不得提交。',
    program: ['MOVI r3,2', 'MUL r4,r3,r3', 'MOVI r5,1', 'TRAP', 'MOVI r6,99'],
    config: { latencies: { MUL: 8, MOVI: 1, TRAP: 1 } },
    expectations: {
      trapReported: true,
      reportAtHead: true,
      committedProgramIndices: [0, 1, 2, 3],
      reportsBeforeTrapCommit: false,
      finalArch: { r4: 4 },
      trapIndex: 3,
    },
  },
  {
    id: 'waw-old-writer',
    title: '写后写 WAW：旧写者只唤醒自己的标签',
    category: '写后写',
    description:
      'MOVI 与 MUL 连续写 r1。发射后重命名表指向新标签 #1，而 ADD r2 读取的是 #1（不是旧 #0）；' +
      'MUL 读取的是旧的 r1，因此等待 #0。MOVI 写回只唤醒标签 #0 的 MUL；ADD 虽同样读 r1，' +
      '却不会被旧写者唤醒。MOVI 提交时架构寄存器暂时是旧值，但重命名表保留新映射 #1。',
    program: [
      'MOVI r1,10',
      'MUL r1,r7,r1',
      'ADD r2,r1,r7',
      'MOVI r3,7',
    ],
    config: { latencies: { MOVI: 3, ADD: 2, MUL: 8 }, initialRegisters: { r7: 7 } },
    expectations: {
      committedProgramIndices: [0, 1, 2, 3],
      finalArch: { r1: 70, r2: 77, r3: 7 },
      renamePreserved: true,
      oldWriterMustNotWake: 'ADD r2 只等待 #1，不等待 #0',
    },
  },
  {
    id: 'raw-fanout',
    title: '写后读 RAW：标签广播唤醒多个消费者',
    category: '写后读',
    description:
      'MUL 延迟较长，两条 ADD 与一条 MOVI 先发射并等待 MUL 的标签。MUL 写回时只唤醒标签相同的消费者，' +
      '不同标签的等待者保持等待。最后一条 ADD r6,r3,r0 借用恒为 0 的 r0 读取 r3。',
    program: [
      'MOVI r1,3',
      'MOVI r2,4',
      'MUL r3,r1,r2',
      'ADD r4,r3,r1',
      'ADD r5,r3,r2',
      'ADD r6,r3,r0',
    ],
    config: { latencies: { MOVI: 2, MUL: 10, ADD: 2 } },
    expectations: {
      finalArch: { r3: 12, r4: 15, r5: 16, r6: 12 },
      wakeOnlyMatchingTag: true,
    },
  },
  {
    id: 'branch-chooses-target',
    title: '分支实际跳转：回退重命名并重新取指',
    category: '分支回退',
    description:
      'MOVI 给 r2 赋值 1，BRANCH r2,target 实际跳转，但预测不跳转。错路径上的 MOVI r3,99 与 TRAP 被丢弃，' +
      '取指重定向到 target。已提交的 r1 保留，r3 的重命名恢复为已提交值。',
    program: [
      'MOVI r1,5',
      'MOVI r2,1',
      'BRANCH r2,target',
      'MOVI r3,99',
      'TRAP',
      'target: MOVI r4,7',
    ],
    config: { latencies: { MOVI: 2, BRANCH: 3, TRAP: 1 } },
    expectations: {
      trapReported: false,
      branchMispredicts: 1,
      committedProgramIndices: [0, 1, 2, 5],
      finalArch: { r1: 5, r2: 1, r3: 3, r4: 7 },
    },
  },
  {
    id: 'rob-capacity',
    title: 'ROB 满与两保留站：发射停顿可见',
    category: '结构冒险',
    description:
      '五条长延迟 MUL 链式依赖，配合两个保留站与 3 项 ROB 的结构参数：' +
      'ROB 与保留站同时满，后续指令停在译码队列中，停顿原因在事件日志里逐周期可见。',
    program: [
      'MOVI r1,2',
      'MOVI r2,3',
      'MUL r3,r1,r2',
      'MUL r4,r3,r1',
      'MUL r5,r4,r2',
    ],
    config: { latencies: { MOVI: 1, MUL: 9, ADD: 2 }, robSize: 3, stationCount: 2, issueWidth: 2, fetchQueueSize: 3 },
    expectations: {
      maxStationUse: 2,
      maxRobOccupancy: 3,
      requireRobFullStall: true,
      finalArch: { r3: 6, r4: 12, r5: 36 },
    },
  },
];

export const SCENARIO_BY_ID = Object.fromEntries(SCENARIOS.map((s) => [s.id, s]));

export const START_PROGRAM = SCENARIOS[0].program.join('\n');
export const START_CONFIG = SCENARIOS[0].config;
