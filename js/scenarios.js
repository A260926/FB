/*!
 * 共享测试场景：Node(test/run.js) 与浏览器（selfcheck.html / 应用内“逻辑自检”）
 * 运行的是同一套断言，确保“测试旋转不变、交换反转、失去手性、撤销恢复身份、保存重走”
 * 在交付环境中可被重复执行。
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) module.exports = factory();
  else root.StereoScenarios = factory();
})(typeof self !== 'undefined' ? self : (typeof globalThis !== 'undefined' ? globalThis : this), function () {
  'use strict';

  function createScenarios(C) {
    const assert = (cond, msg) => { if (!cond) throw new Error(msg || '断言失败'); };
    const eq = (actual, expected, msg) => {
      const a = JSON.stringify(actual), b = JSON.stringify(expected);
      if (a !== b) throw new Error((msg || '值不相等') + '\n  期望: ' + b + '\n  实际: ' + a);
    };
    const SQ32 = Math.sqrt(3) / 2;

    // 独立的行列式定向实现，用于与 core 的投影法交叉验证
    function det3(rows) {
      const [x, y, z] = rows;
      return x[0] * (y[1] * z[2] - y[2] * z[1])
        - x[1] * (y[0] * z[2] - y[2] * z[0])
        + x[2] * (y[0] * z[1] - y[1] * z[0]);
    }
    function detLabel(p1, p2, p3, p4) {
      const D = det3([C.vsub(p1, p4), C.vsub(p2, p4), C.vsub(p3, p4)]);
      return D < 0 ? 'R' : 'S'; // 与手工标定一致：D<0 对应顺时针 R
    }
    function flipLabel(l) { return l === 'R' ? 'S' : 'R'; }

    const scenarios = [
      {
        name: '01 规则标定：最低基团在远侧时 1→2→3 顺时针判 R、逆时针判 S',
        fn() {
          const R = C.chiralityFromPositions(
            [0, 1, 0], [SQ32, -0.5, 0], [-SQ32, -0.5, 0], [0, 0, -1]);
          assert(R.label === 'R', '顺时针布局应判 R，实际 ' + R.label);
          const S = C.chiralityFromPositions(
            [0, 1, 0], [-SQ32, -0.5, 0], [SQ32, -0.5, 0], [0, 0, -1]);
          assert(S.label === 'S', '逆时针布局应判 S，实际 ' + S.label);
        }
      },
      {
        name: '02 投影法与行列式法在正四面体全部 24 种排列上结论一致',
        fn() {
          const T = C.TETRA;
          const perm = [0, 1, 2, 3];
          let checked = 0;
          (function walk(i) {
            if (i === 4) {
              const p = [T[perm[0]], T[perm[1]], T[perm[2]], T[perm[3]]];
              const a = C.chiralityFromPositions(p[0], p[1], p[2], p[3]);
              const d = detLabel(p[0], p[1], p[2], p[3]);
              assert(a.label === d, '排列 ' + perm.join('') + ' 两种方法不一致: ' + a.label + ' vs ' + d);
              checked++;
              return;
            }
            for (let k = i; k < 4; k++) {
              const t = perm[i]; perm[i] = perm[k]; perm[k] = t;
              walk(i + 1);
              const t2 = perm[i]; perm[i] = perm[k]; perm[k] = t2;
            }
          })(0);
          assert(checked === 24, '应检查 24 种排列，实际 ' + checked);
        }
      },
      {
        name: '03 示例一（四个不同取代基）：优先级 H(4)<CH₃(3)<COOH(2)<OH(1)，初始构型 S',
        fn() {
          const st = C.buildPresetState('four');
          const an = C.analyze(st);
          assert(an.chiral === true, '四个不同取代基应判为手性');
          eq(an.ranks, [4, 1, 3, 2], '槽位 0..3（H,OH,CH3,COOH）的名次');
          assert(an.label === 'S', '该槽位排布下初始标签应为 S，实际 ' + an.label);
          assert(detLabel(an.rankPositions[0], an.rankPositions[1], an.rankPositions[2], an.rankPositions[3]) === 'S',
            '行列式独立复核应为 S');
          // 羧基双键按键级展开：第 1 层（根的邻居）应为三个 O 的 Z=8
          eq(an.traces[3].trace.layers[1].z, [8, 8, 8], 'C=O 双键必须展开为两份 O，加上 C–OH 的 O');
          // 甲基第 1 层为三个 H
          eq(an.traces[2].trace.layers[1].z, [1, 1, 1], '甲基第 1 层应为 [1,1,1]');
        }
      },
      {
        name: '04 旋转不变：任意真旋转（含 90° 立方旋转与任意轴角）都不改变 R/S',
        fn() {
          for (const id of ['four', 'remote']) {
            const an = C.analyze(C.buildPresetState(id));
            const base = an.label;
            const axes = [[1, 0, 0], [0, 1, 0], [0, 0, 1], [1, 1, 1], [0.3, 1, 0.2]];
            const angles = [0.31, Math.PI / 2, -1.27, 2.4];
            for (const axis of axes) {
              for (const ang of angles) {
                const rp = an.rankPositions.map((p) => C.rotateVec3(p, axis, ang));
                const got = C.chiralityFromPositions(rp[0], rp[1], rp[2], rp[3]).label;
                assert(got === base, id + ' 在轴 ' + axis.join(',') + ' 转角 ' + ang.toFixed(2) +
                  ' 后标签由 ' + base + ' 变为 ' + got);
              }
            }
          }
        }
      },
      {
        name: '05 镜像（反射，行列式 -1）必须翻转 R/S',
        fn() {
          for (const id of ['four', 'remote']) {
            const an = C.analyze(C.buildPresetState(id));
            const mirrored = an.rankPositions.map(C.reflectX);
            const got = C.chiralityFromPositions(mirrored[0], mirrored[1], mirrored[2], mirrored[3]).label;
            assert(got === flipLabel(an.label), id + ' 镜像标签应为 ' + flipLabel(an.label) + '，实际 ' + got);
            const am = C.analyze(C.buildPresetState(id), { mirror: true });
            assert(am.label === flipLabel(an.label), 'analyze(mirror) 应给出镜像标签');
          }
        }
      },
      {
        name: '06 交换反转：交换两个不同取代基后 R/S 翻转；再交换一次完全恢复',
        fn() {
          const h = new C.History(C.buildPresetState('four'), '初始示例一');
          const snap0 = C.analysisSnapshot(C.analyze(h.state));
          const roots0 = h.state.slots.map((s) => s.graph.rootId);

          h.commit('交换 槽①(H) 与 槽②(OH)', 'swap', (s) => C.swapSlots(s, 0, 1));
          const an1 = C.analyze(h.state);
          assert(an1.label === flipLabel(snap0.label), '交换后标签应翻转为 ' + flipLabel(snap0.label) + '，实际 ' + an1.label);
          // 原子身份随取代基一起移动，而不是重新编号
          eq(h.state.slots[0].graph.rootId, roots0[1], '交换后槽① 的根原子应是原槽② 的根');
          eq(h.state.slots[1].graph.rootId, roots0[0], '交换后槽② 的根原子应是原槽① 的根');

          h.undo();
          eq(C.analysisSnapshot(C.analyze(h.state)), snap0, '撤销交换后分析快照必须与初始逐字段一致');
          eq(h.state.slots.map((s) => s.graph.rootId), roots0, '撤销后原子身份归位');

          h.redo();
          assert(C.analyze(h.state).label === an1.label, '重做应回到交换后的构型');
          h.commit('再次交换 槽① 与 槽②', 'swap', (s) => C.swapSlots(s, 0, 1));
          eq(C.analysisSnapshot(C.analyze(h.state)), snap0, '两次交换后应恢复原构型与全部解释');

          // 示例二交换两个碳支（乙基/丙基）同样反转
          const h2 = new C.History(C.buildPresetState('remote'), '初始示例二');
          const before = C.analyze(h2.state).label;
          h2.commit('交换乙基与丙基', 'swap', (s) => C.swapSlots(s, 2, 3));
          assert(C.analyze(h2.state).label === flipLabel(before), '远端示例交换两个不同碳支也必须反转');
        }
      },
      {
        name: '07 示例二：乙基与正丙基前两层完全相同，首次差异在第 2 层 [1,1,1] vs [6,1,1]',
        fn() {
          const st = C.buildPresetState('remote');
          const an = C.analyze(st);
          const ethyl = an.traces[2].trace;
          const propyl = an.traces[3].trace;
          eq(ethyl.key[0], [6], '乙基第0层');
          eq(propyl.key[0], [6], '丙基第0层');
          eq(ethyl.key[1], [6, 1, 1], '乙基第1层（根的邻居）');
          eq(propyl.key[1], [6, 1, 1], '丙基第1层（根的邻居）');
          const dec = C.findDecisiveLayer(ethyl.key, propyl.key);
          assert(dec && dec.layer === 2 && dec.a === 1 && dec.b === 6,
            '首次决胜层应为 layer=2 且 1 vs 6，实际 ' + JSON.stringify(dec));
          assert(C.compareTraces(propyl, ethyl) === 1, '逐层比较应判定正丙基优先于乙基');
          eq(an.ranks, [4, 1, 3, 2], '总名次：H=4, OH=1, 乙基=3, 丙基=2');
        }
      },
      {
        name: '08 远端修改改变逐层解释；撤销同时恢复原子身份、优先级解释与构型',
        fn() {
          const h = new C.History(C.buildPresetState('remote'), '初始示例二');
          const st0 = h.state;
          const ids0 = C.collectAtomIds(st0).slice().sort();
          const snap0 = C.analysisSnapshot(C.analyze(st0));

          // 正丙基最末端甲基上的一个 H（第 3 层条目）改为 F —— 典型远端修改
          const deepId = C.ligandTrace(st0.slots[3].graph).layers[3].entries[0].atomId;
          assert(!!C.findAtom(st0.slots[3].graph, deepId), '应找到远端原子');

          h.commit('远端原子 H→F（正丙基末端）', 'edit', (s) => C.setAtomElement(s, 3, deepId, 'F'));
          const anAfter = C.analyze(h.state);
          const layer3 = anAfter.traces[3].trace.layers[3].z;
          assert(layer3.indexOf(9) >= 0, '修改后第 3 层必须出现 F 的 Z=9，实际 ' + JSON.stringify(layer3));
          assert(anAfter.ranks[3] === 2 && anAfter.ranks[2] === 3, '该修改未颠覆乙基/丙基的名次');
          assert(anAfter.label === snap0.label, '名次不变则 R/S 不变（槽位排布从未改变）');
          assert(C.findAtom(h.state.slots[3].graph, deepId).element === 'F', '修改是原地改元素，原子 id 保持');

          h.undo();
          eq(C.collectAtomIds(h.state).sort(), ids0, '撤销后原子 ID 集合必须与修改前完全一致');
          assert(C.findAtom(h.state.slots[3].graph, deepId).element === 'H', '撤销后该原子身份/元素恢复为 H');
          eq(C.analysisSnapshot(C.analyze(h.state)), snap0, '撤销后优先级解释与构型快照必须逐字段恢复');

          h.redo();
          assert(C.findAtom(h.state.slots[3].graph, deepId).element === 'F', '重做应重新应用修改');
        }
      },
      {
        name: '09 远端优先级重排：甲基上一个远端 H 改 Cl 后 CH₂Cl 凭第1层 17>8 超过羧基，R/S 随之更新；撤销恢复',
        fn() {
          const h = new C.History(C.buildPresetState('four'), '初始示例一');
          const snap0 = C.analysisSnapshot(C.analyze(h.state));
          const methylRoot = h.state.slots[2].graph.rootId;
          const hChild = C.rootedTree(h.state.slots[2].graph).children.get(methylRoot)[0].id;

          h.commit('甲基上的 H→Cl（变为 –CH₂Cl）', 'edit', (s) => C.setAtomElement(s, 2, hChild, 'Cl'));
          const an = C.analyze(h.state);
          eq(an.ranks, [4, 1, 2, 3], '新名次应为 H=4, OH=1, CH2Cl=2, COOH=3（Cl 在第一层压过 O）');
          assert(an.label === flipLabel(snap0.label), '优先级 2/3 换位使 R/S 标记更新为 ' + flipLabel(snap0.label) + '，实际 ' + an.label);
          // 关键：没有发生任何槽位交换，根原子仍在原槽位
          eq(h.state.slots[2].graph.rootId, methylRoot, '结构编辑不移动取代基位置');

          h.undo();
          eq(C.analysisSnapshot(C.analyze(h.state)), snap0, '撤销远端重排后解释与构型完全恢复');
        }
      },
      {
        name: '10 两支完全相同（示例三）：取消手性标记；交换相同支仍为非手性',
        fn() {
          const st = C.buildPresetState('identical');
          const an = C.analyze(st);
          assert(an.chiral === false, '存在相同取代基时 chiral 必须为 false');
          assert(an.label === null, '必须取消 R/S 标记（label=null）');
          eq(an.tieGroups, [[2, 3]], '并列组应为槽 2、3');
          assert(C.compareTraces(an.traces[2].trace, an.traces[3].trace) === 0, '两条乙基逐层签名相等');
          assert(C.canonicalGraphKey(st.slots[2].graph) === C.canonicalGraphKey(st.slots[3].graph),
            '规范结构键相等（完全相同的两支）');

          const h = new C.History(st, '初始示例三');
          h.commit('交换两个相同乙基', 'swap', (s) => C.swapSlots(s, 2, 3));
          const an2 = C.analyze(h.state);
          assert(an2.chiral === false && an2.label === null, '交换相同支后仍必须无手性标记');
        }
      },
      {
        name: '11 保存与重走：会话 JSON 可序列化、可解析，逐步回放每一步状态与分析完全一致',
        fn() {
          const h = new C.History(C.buildPresetState('four'), '初始示例一');
          h.commit('把甲基的一个 H 改成 F', 'edit', (s) => {
            const root = s.slots[2].graph.rootId;
            const child = C.rootedTree(s.slots[2].graph).children.get(root)[0].id;
            C.setAtomElement(s, 2, child, 'F');
          });
          h.commit('交换槽①与槽③', 'swap', (s) => C.swapSlots(s, 0, 3));
          h.commit('给羟基 O 加一个 N 子原子（新分支）', 'edit', (s) => {
            C.addAtom(s, 1, 'N', s.slots[1].graph.rootId, 1);
          });

          const text = JSON.stringify(h.toSession());
          const h2 = C.History.fromSessionText(text);
          eq(h2.size, h.size, '回放步骤数（含初始）一致');

          for (let i = 0; i < h.size; i++) {
            h.seek(i);
            h2.seek(i);
            eq(JSON.stringify(h2.state), JSON.stringify(h.state), '回放第 ' + i + ' 步的完整状态（含 ID）一致');
            eq(C.analysisSnapshot(C.analyze(h2.state)), C.analysisSnapshot(C.analyze(h.state)),
              '回放第 ' + i + ' 步的优先级解释与构型一致');
          }
          h2.seek(h2.size - 1);
          assert(C.analyze(h2.state).label === C.analyze(h.state).label, '回放至末步构型一致');

          let threw = false;
          try { C.History.fromSessionText('{"app":"stereo-practice","steps":[]}'); } catch (e) { threw = true; }
          assert(threw, '空会话必须被拒绝');
          let threw2 = false;
          try { C.History.fromSessionText('not json{'); } catch (e) { threw2 = true; }
          assert(threw2, '非法 JSON 必须抛出');
        }
      },
      {
        name: '12 图编辑约束：根不可删、删子树连带下游、键级仅 1/2/3、非法元素报错',
        fn() {
          const h = new C.History(C.buildPresetState('remote'), '初始');
          h.commit('删除乙基末端甲基分支', 'edit', (s) => {
            const g = s.slots[2].graph;
            const root = g.rootId;
            const tree = C.rootedTree(g);
            // 乙基：根 C 的孩子为 2 个 H 和链上的末端 CH3 碳
            const terminal = tree.children.get(root)
              .find((ch) => C.findAtom(g, ch.id).element === 'C');
            assert(!!terminal, '应找到末端碳');
            const before = g.atoms.length;
            C.deleteSubtree(s, 2, terminal.id); // 删除末端 C 及其 3 个 H
            assert(g.atoms.length === before - 4, '删子树应连带删除 1 个 C + 3 个 H');
          });
          const g2 = h.state.slots[2].graph;
          assert(g2.atoms.length === 3, '乙基删末端 CH3 后应剩根 C + 2H 共 3 个原子，实际 ' + g2.atoms.length);
          // 根删除必须失败
          let threw = false;
          try { C.deleteSubtree(h.state, 2, g2.rootId); } catch (e) { threw = true; }
          assert(threw, '根原子不允许删除');
          // 键级校验
          let threwOrder = false;
          try { C.setBondOrder(h.state, 2, g2.bonds[0].id, 4); } catch (e) { threwOrder = true; }
          assert(threwOrder, '键级 4 必须被拒绝');
          let threwEl = false;
          try { C.setAtomElement(h.state, 0, h.state.slots[0].graph.rootId, 'Xx'); } catch (e) { threwEl = true; }
          assert(threwEl, '未知元素必须被拒绝');
        }
      }
    ];

    return scenarios;
  }

  return { createScenarios };
});
