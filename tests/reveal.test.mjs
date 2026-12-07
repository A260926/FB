import {scenario, frame} from '../tools/harness.mjs';
import {mountScene} from '../app/scene.mjs';
import {createInspector} from '../app/inspector.mjs';
import {createRevealController} from '../app/reveal.mjs';

// 校验条目 + 8px 间隔 + 面板整体落在每层容器（计 clientTop 与留白）及视口安全带内。
function assertWholeStackInBands({check, near}, s, anchor, panel, viewportInsets) {
  const a = anchor.getBoundingClientRect();
  const p = panel.getBoundingClientRect();
  near(p.top, a.bottom + 8, '面板贴在条目下方 8px');
  for (const {element, insetTop, insetBottom} of s.containers) {
    const r = element.getBoundingClientRect();
    const safeTop = r.top + element.clientTop + insetTop;
    const safeBottom = r.top + element.clientTop + element.clientHeight - insetBottom;
    check(a.top >= safeTop - 1, `条目上缘进入 ${element.dataset.name} 安全带`);
    check(p.bottom <= safeBottom + 1, `面板下缘落在 ${element.dataset.name} 安全带内`);
  }
  check(a.top >= viewportInsets.top - 1, '条目上缘进入视口安全带');
  check(p.bottom <= window.innerHeight - viewportInsets.bottom + 1, '面板下缘落在视口安全带内');
}

async function harness(config) {
  const s = mountScene(document.body, config);
  const inspector = createInspector(s.anchor, s.panel);
  const controller = createRevealController({inspector, containers: s.containers});
  return {s, inspector, controller};
}

export default async function registerRevealTests() {
  // ---------- planning：真实浏览器布局下的完整计划 ----------
  await scenario('planning', async ({check, equal, near}) => {
    // 嵌套容器：内层可独立解决时外层保持零移动。
    {
      const {s, inspector, controller} = await harness({innerTop: 20, anchorTop: 360});
      await inspector.open();
      const result = await controller.reveal();
      await frame();
      equal(result.status, 'revealed', '嵌套容器可显露');
      equal(s.outer.scrollTop, 0, '内层可独立解决时外层不动');
      near(s.inner.scrollTop, 290, '内层按最小移动量滚动');
      assertWholeStackInBands({check, near}, s, s.anchor, s.panel, {top: 8, bottom: 8});
      controller.dispose(); inspector.destroy(); s.destroy();
    }

    // 内层可滚范围不足以同时满足外层安全带时，内层先滚到上限、外层做最小补充。
    {
      const {s, inspector, controller} = await harness({outerHeight: 200, innerTop: 20, anchorTop: 360});
      s.host.querySelector('.inner-content').style.height = '512px'; // 内层 maxScroll=296
      await inspector.open();
      const result = await controller.reveal();
      await frame();
      equal(result.status, 'revealed', '外层参与后可显露');
      near(s.inner.scrollTop, 296, '内层先耗尽自身可滚范围');
      near(s.outer.scrollTop, 36, '外层以最小补充滚动参与');
      assertWholeStackInBands({check, near}, s, s.anchor, s.panel, {top: 8, bottom: 8});
      controller.dispose(); inspector.destroy(); s.destroy();
    }

    // 容量不足：整笔 blocked，不试滚探路。
    {
      const {s, inspector, controller} = await harness({innerHeight: 100, panelHeight: 150});
      await inspector.open();
      const before = [s.inner.scrollTop, s.outer.scrollTop];
      const result = await controller.reveal();
      equal(result.status, 'blocked', '整体高于内层安全带时 blocked');
      equal([s.inner.scrollTop, s.outer.scrollTop], before, 'blocked 不试滚、容器保持原位');
      near(s.inner.scrollTop, 0, '内层未被写入');
      check(!s.panel.hidden, '面板仍保持打开状态');
      controller.dispose(); inspector.destroy(); s.destroy();
    }

    // 已有可见目标：零移动，重复显露仍零移动。
    {
      const {s, inspector, controller} = await harness({innerTop: 20, anchorTop: 40});
      await inspector.open();
      const before = [s.inner.scrollTop, s.outer.scrollTop];
      equal((await controller.reveal()).status, 'revealed', '已可见时仍返回 revealed');
      await frame();
      equal([s.inner.scrollTop, s.outer.scrollTop], before, '已可见零移动');
      equal((await controller.reveal()).status, 'revealed', '重复显露成功');
      await frame();
      equal([s.inner.scrollTop, s.outer.scrollTop], before, '重复显露仍零移动');
      assertWholeStackInBands({check, near}, s, s.anchor, s.panel, {top: 8, bottom: 8});
      controller.dispose(); inspector.destroy(); s.destroy();
    }

    // 自定义视口留白被纳入计划。
    {
      const s = mountScene(document.body, {innerTop: 20, anchorTop: 360});
      const inspector = createInspector(s.anchor, s.panel);
      const controller = createRevealController({inspector, containers: s.containers, viewportInsets: {top: 40, bottom: 40}});
      await inspector.open();
      equal((await controller.reveal()).status, 'revealed', '自定义视口留白下可显露');
      await frame();
      const a = s.anchor.getBoundingClientRect(), p = s.panel.getBoundingClientRect();
      check(a.top >= 40 - 1, '条目上缘满足自定义顶部留白');
      check(p.bottom <= window.innerHeight - 40 + 1, '面板下缘满足自定义底部留白');
      near(p.top, a.bottom + 8, '面板仍贴条目下方');
      controller.dispose(); inspector.destroy(); s.destroy();
    }
  });

  // ---------- atomicity：提交前的任何接管都让整笔取消且不留写入 ----------
  await scenario('atomicity', async ({check, equal, near}) => {
    // 外部滚动接管。
    {
      const {s, inspector, controller} = await harness({innerTop: 20, anchorTop: 360});
      await inspector.open();
      const pending = controller.reveal();
      s.outer.scrollTop = 50; // 用户在动画帧前接管外层
      await frame();
      equal((await pending).status, 'cancelled', '外部滚动使旧请求 cancelled');
      equal([s.inner.scrollTop, s.outer.scrollTop], [0, 50], '控制器不覆盖用户位置');
      near(s.inner.scrollTop, 0, '内层无任何写入');
      check(s.panel.isConnected, '面板连接状态不变');
      controller.dispose(); inspector.destroy(); s.destroy();
    }

    // 面板尺寸变化。
    {
      const {s, inspector, controller} = await harness({innerTop: 20, anchorTop: 360});
      await inspector.open();
      const pending = controller.reveal();
      s.panel.style.height = '160px'; // 测量后面板尺寸变化
      await frame();
      equal((await pending).status, 'cancelled', '面板尺寸变化使旧请求 cancelled');
      equal([s.inner.scrollTop, s.outer.scrollTop], [0, 0], '尺寸变化后无滚动写入');
      near(s.outer.scrollTop, 0, '外层保持原位');
      controller.dispose(); inspector.destroy(); s.destroy();
    }

    // 帧前关闭面板。
    {
      const {s, inspector, controller} = await harness({innerTop: 20, anchorTop: 360});
      await inspector.open();
      const pending = controller.reveal();
      inspector.close();
      await frame();
      equal((await pending).status, 'cancelled', '帧前关闭面板使旧请求 cancelled');
      equal([s.inner.scrollTop, s.outer.scrollTop], [0, 0], '关闭后无滚动写入');
      near(s.inner.scrollTop, 0, '内层保持原位');
      check(s.panel.hidden, '面板确实已隐藏');
      controller.dispose(); inspector.destroy(); s.destroy();
    }

    // cancel、新请求取代、祖先关系变化。
    {
      const {s, inspector, controller} = await harness({innerTop: 20, anchorTop: 360});
      await inspector.open();

      const cancelled = controller.reveal();
      controller.cancel();
      equal((await cancelled).status, 'cancelled', 'cancel 取消等待请求');
      await frame();
      equal([s.inner.scrollTop, s.outer.scrollTop], [0, 0], 'cancel 不留滚动写入');

      const first = controller.reveal();
      const second = controller.reveal(); // 新请求取代旧请求
      equal((await first).status, 'cancelled', '旧请求被新请求取代');
      await frame();
      equal((await second).status, 'revealed', '新请求正常提交');
      check(s.inner.scrollTop > 0, '新请求完成真实滚动');
      const settled = [s.inner.scrollTop, s.outer.scrollTop];

      const moved = controller.reveal();
      const innerContent = s.host.querySelector('.inner-content');
      document.body.append(s.anchor); // 测量后祖先关系变化
      await frame();
      equal((await moved).status, 'cancelled', '层级变化使旧请求 cancelled');
      equal([s.inner.scrollTop, s.outer.scrollTop], settled, '层级变化不追加写入');
      near(s.inner.scrollTop, settled[0], '内层位置保持');
      innerContent.append(s.anchor); // 还原后再清理
      controller.dispose(); inspector.destroy(); s.destroy();
    }
  });

  // ---------- lifecycle：关闭、dispose、提交后的行为边界 ----------
  await scenario('lifecycle', async ({check, equal, near}) => {
    // 关闭状态与 dispose 后均 cancelled，重复调用无副作用。
    {
      const {s, inspector, controller} = await harness({innerTop: 20, anchorTop: 360});
      equal((await controller.reveal()).status, 'cancelled', '未打开面板时 reveal 返回 cancelled');
      await inspector.open();
      controller.dispose();
      equal((await controller.reveal()).status, 'cancelled', 'dispose 后 reveal 返回 cancelled');
      controller.dispose(); controller.cancel(); // 重复调用无副作用
      check(true, '重复 dispose/cancel 不抛错');
      near(s.inner.scrollTop, 0, '全过程无滚动');
      inspector.destroy(); s.destroy();
    }

    // 提交后：自己触发的滚动通知不撤销操作，cancel 不再撤回，定位仍贴条目下方。
    {
      const {s, inspector, controller} = await harness({innerTop: 20, anchorTop: 360});
      await inspector.open();
      equal((await controller.reveal()).status, 'revealed', '显露完成');
      await frame();
      const settled = [s.inner.scrollTop, s.outer.scrollTop];

      s.inner.dispatchEvent(new Event('scroll'));
      s.outer.dispatchEvent(new Event('scroll'));
      await frame();
      equal([s.inner.scrollTop, s.outer.scrollTop], settled, '滚动通知不撤销已完成的操作');
      controller.cancel(); // 完成后 cancel 是无操作
      equal([s.inner.scrollTop, s.outer.scrollTop], settled, '完成后 cancel 不撤回滚动');
      const a = s.anchor.getBoundingClientRect(), p = s.panel.getBoundingClientRect();
      near(p.top, a.bottom + 8, '面板仍由定位器贴在条目下方');
      check(!s.panel.hidden, '面板保持打开');
      controller.dispose(); inspector.destroy(); s.destroy();
    }

    // 完成后不持续跟随；再次 reveal 才重新计划并定位。
    {
      const {s, inspector, controller} = await harness({innerTop: 20, anchorTop: 360});
      await inspector.open();
      equal((await controller.reveal()).status, 'revealed', '首次显露完成');
      await frame();
      check(s.inner.scrollTop > 0, '首次显露发生滚动');

      s.inner.scrollTop = 0; // 提交后的普通用户操作
      await frame();
      equal(s.inner.scrollTop, 0, '控制器不持续跟随、不抢回用户位置');
      const again = await controller.reveal();
      await frame();
      equal(again.status, 'revealed', '再次显露可用');
      near(s.panel.getBoundingClientRect().top, s.anchor.getBoundingClientRect().bottom + 8, '重新定位到条目下方');
      controller.dispose(); inspector.destroy(); s.destroy();
    }

    // 普通打开只定位不滚动；关闭重开后两种操作仍各自生效。
    {
      const {s, inspector, controller} = await harness({innerTop: 20, anchorTop: 50});
      await inspector.open();
      equal([s.inner.scrollTop, s.outer.scrollTop], [0, 0], '普通打开不自动滚动');
      equal((await controller.reveal()).status, 'revealed', '随后显露成功');
      await frame();
      inspector.close();
      check(s.panel.hidden, '关闭后面板隐藏');
      await inspector.open();
      const a = s.anchor.getBoundingClientRect(), p = s.panel.getBoundingClientRect();
      near(p.top, a.bottom + 8, '重新打开后普通定位仍生效');
      equal((await controller.reveal()).status, 'revealed', '重开后显露仍可用');
      await frame();
      controller.dispose(); inspector.destroy(); s.destroy();
    }
  });
}
