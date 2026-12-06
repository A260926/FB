import type {Placement} from '@floating-ui/core';
import {
  JointAnchorController,
  createDomJointAnchorFragments,
  jointAnchor,
} from '@floating-ui/dom';
import {arrow, flip, offset, shift, useFloating} from '@floating-ui/react-dom';
import {
  useEffect,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type ReactNode,
} from 'react';

import {Controls} from '../utils/Controls';

const SIDE_PLACEMENTS: Array<Placement> = ['bottom', 'top', 'right', 'left'];

const STATIC_SIDE: Record<string, 'top' | 'bottom' | 'left' | 'right'> = {
  top: 'bottom',
  bottom: 'top',
  left: 'right',
  right: 'left',
};

const FRAGMENT_IDS = ['f1', 'f2', 'f3', 'f4', 'f5'] as const;

/**
 * Cross-line annotation demo. One annotation popover is bound to a set of
 * discontinuous highlighted fragments spread across a scrollable article.
 * The joint anchor locator picks a single visible text line (never the union
 * bounding rect), keeps the previous fragment on ties while scrolling, and
 * the standard offset/flip/shift/arrow stack positions around that one anchor.
 */
export function JointAnchor() {
  const scrollRef = useRef<HTMLDivElement>(null);
  const arrowRef = useRef<HTMLDivElement>(null);
  const controllerRef = useRef<JointAnchorController | null>(null);
  if (controllerRef.current === null) {
    controllerRef.current = new JointAnchorController();
  }
  const controller = controllerRef.current;

  const [preferredPlacement, setPreferredPlacement] =
    useState<Placement>('bottom');

  const placements = useMemo<Array<Placement>>(
    () => [
      preferredPlacement,
      ...SIDE_PLACEMENTS.filter(
        (placement) => placement !== preferredPlacement,
      ),
    ],
    [preferredPlacement],
  );

  const {
    refs,
    floatingStyles,
    update,
    placement: resultantPlacement,
    middlewareData,
  } = useFloating({
    placement: preferredPlacement,
    elements: {reference: controller.reference},
    middleware: [
      jointAnchor({
        controller,
        placements,
        arrow: {size: 12, padding: 4},
        stabilityTolerance: 0,
      }),
      offset(12),
      flip({padding: 8}),
      shift({padding: 8}),
      arrow({element: arrowRef, padding: 6}),
    ],
  });

  // Measure the real highlighted Elements into joint anchor fragments once
  // the article is mounted. Each fragment re-measures its live rects on every
  // positioning run, so scrolling updates visibility/geometry.
  useLayoutEffect(() => {
    const root = scrollRef.current;
    if (!root) {
      return;
    }
    const marks = Array.from(
      root.querySelectorAll<HTMLElement>('[data-annotation-fragment]'),
    );
    controller.setFragments(createDomJointAnchorFragments(marks));
    update();
  }, [controller, update]);

  // Re-locate on scroll/resize of the actual scroll ancestor.
  useEffect(() => {
    const root = scrollRef.current;
    if (!root) {
      return;
    }
    const handleScroll = () => update();
    root.addEventListener('scroll', handleScroll, {passive: true});
    const resizeObserver = new ResizeObserver(() => update());
    resizeObserver.observe(root);
    if (root.firstElementChild) {
      resizeObserver.observe(root.firstElementChild);
    }
    return () => {
      root.removeEventListener('scroll', handleScroll);
      resizeObserver.disconnect();
    };
  }, [update]);

  const scrollToFragment = (id: string) => {
    const root = scrollRef.current;
    const mark = root?.querySelector<HTMLElement>(`[data-fragment-id="${id}"]`);
    if (!root || !mark) {
      return;
    }
    const rootRect = root.getBoundingClientRect();
    const markRect = mark.getBoundingClientRect();
    // Scroll only the article container (not the whole page) and center the
    // fragment in the viewport of the scroll port.
    root.scrollTop +=
      markRect.top - rootRect.top - root.clientHeight / 2 + markRect.height / 2;
    update();
  };

  const resetScroll = () => {
    if (scrollRef.current) {
      scrollRef.current.scrollTop = 0;
    }
    update();
  };

  const jointData = middlewareData.jointAnchor;
  const arrowData = (middlewareData.arrow ?? {}) as {
    x?: number;
    y?: number;
  };
  const side = resultantPlacement.split('-')[0] as keyof typeof STATIC_SIDE;
  const staticSide = STATIC_SIDE[side] ?? 'top';
  const arrowAlong =
    resultantPlacement.startsWith('top') ||
    resultantPlacement.startsWith('bottom')
      ? {left: arrowData.x as number | undefined, top: undefined}
      : {left: undefined, top: arrowData.y as number | undefined};

  return (
    <>
      <h1>Joint anchor annotation</h1>
      <p>
        One annotation popover for several discontinuous selected fragments. The
        locator anchors to a single visible text line — never the bounding box
        of all fragments — keeps the previous fragment on tied scores while
        scrolling, and the arrow always lands on the chosen visible line.
      </p>

      <div className="joint-demo">
        <div
          ref={scrollRef}
          className="joint-scroll"
          data-testid="joint-scroll"
          aria-label="Annotated article scroll container"
        >
          <article className="joint-article">
            <p>
              批注浮层通常对应一篇文档中若干处互不连续的选中文本。传统做法把所有片段的外接矩形
              <strong>合并成一个大矩形</strong>
              作为参考，结果箭头常常落在跨行文本中间的空白处，
              滚动时还会在不同行之间跳动。
            </p>
            <p>
              联合锚点定位会把每一个真实元素或 Range 的矩形拆成逐条文本行：
              <Mark id="f1">
                定位器只在每个片段被其滚动祖先裁剪后的可见部分中选择锚点，完全被裁掉的片段会被剔除，
                跨行文本中间的空白永远不会成为锚点。
              </Mark>
              裁剪范围来自各片段实际滚动祖先的求交，浮层自身的裁剪边界也参与碰撞计算。
            </p>
            <p>
              选择时先保证箭头指向某个可见片段，再在候选 placement
              中最小化浮层溢出；
              同分时沿用上一次选中的片段。请上下滚动这篇文章，观察浮层如何稳定地跟随同一批注锚点。
            </p>
            <p>
              <Mark id="f2">
                当某个片段只有一部分露出滚动容器时，锚点矩形取文本行与裁剪区域的交集，
                而不是完整行盒，因此箭头不会指向被遮挡的区域。
              </Mark>
            </p>
            <p>
              中间的普通段落用来撑开滚动长度。Floating UI 的 offset、flip、shift
              与 arrow 中间件都在同一个被选中的片段上求值；即使中间件触发 reset
              重启生命周期， 参考矩形也不会退回所有片段的外接矩形。
            </p>
            <p>
              <Mark id="f3">
                异步平台测量期间如果片段集合发生变化，旧一代测量结果会被丢弃，
                只有最新片段集合的测量结果能够提交锚点，避免过期几何覆盖新选择。
              </Mark>
            </p>
            <p>
              你可以使用下方按钮把滚动容器直接定位到任意片段，或切换首选
              placement。 候选 placement
              的全局排序仍然以溢出最小化为目标，首选方向只在同分时生效。
            </p>
            <p>
              <Mark id="f4">
                这个演示中的五个高亮片段属于同一条批注：它们分布在文章的不同位置，
                有的跨两行甚至三行。联合锚点会在当前可见的行盒中选出唯一锚点，
                并通过控制器记住上一次选择，避免轻微滚动就跳到另一行。
              </Mark>
            </p>
            <p>
              继续向下滚动，最后一个片段位于文章末尾附近。当多个片段的得分完全相同时，
              稳定性逻辑优先保留上一次选中的片段；只有当另一个片段明确更优时才会切换。
            </p>
            <p>
              <Mark id="f5">
                全部片段都被裁剪时，定位器返回明确的隐藏结果（middlewareData.jointAnchor.hidden
                为
                true），调用方可以据此隐藏批注浮层，而不是把浮层定位到一个无效的零面积矩形。
              </Mark>
            </p>
            <p>
              文章结束。联合锚点 API
              同时提供纯几何选择函数、带世代守卫的控制器与 DOM
              适配层：固定几何测试覆盖部分可见片段、同分稳定、箭头落点与异步测量交错。
            </p>
          </article>
        </div>

        {jointData?.hidden ? null : (
          <div
            ref={refs.setFloating}
            className="joint-card"
            data-testid="joint-popover"
            data-anchor-fragment={jointData?.fragmentId ?? ''}
            data-anchor-candidate={jointData?.candidate?.id ?? ''}
            data-joint-hidden={jointData?.hidden ? 'true' : 'false'}
            data-anchor-placement={resultantPlacement}
            style={floatingStyles}
          >
            <div className="joint-card-header">
              <span className="joint-card-dot" />
              批注 · 联合锚点
            </div>
            <div className="joint-card-body">
              该批注关联 {jointData?.candidateCount ?? 0} 个可见文本行候选，
              浮层箭头指向当前选中的可见片段。
            </div>
            <div className="joint-card-meta" data-testid="joint-readout">
              <span>
                片段：
                <strong data-testid="joint-anchor-id">
                  {jointData?.fragmentId ?? '—'}
                </strong>
              </span>
              <span>placement：{resultantPlacement}</span>
            </div>
            <div
              ref={arrowRef}
              className="joint-arrow"
              data-testid="joint-arrow"
              style={{
                ...arrowAlong,
                [staticSide]: -6,
              }}
            />
          </div>
        )}
      </div>

      <h2>Preferred placement</h2>
      <Controls>
        {SIDE_PLACEMENTS.map((localPlacement) => (
          <button
            key={localPlacement}
            data-testid={`joint-placement-${localPlacement}`}
            onClick={() => setPreferredPlacement(localPlacement)}
            style={{
              backgroundColor:
                preferredPlacement === localPlacement ? 'black' : '',
            }}
          >
            {localPlacement}
          </button>
        ))}
      </Controls>

      <h2>Scroll to fragment</h2>
      <Controls>
        {FRAGMENT_IDS.map((id) => (
          <button
            key={id}
            data-testid={`joint-scroll-to-${id}`}
            onClick={() => scrollToFragment(id)}
          >
            {id}
          </button>
        ))}
        <button data-testid="joint-scroll-top" onClick={resetScroll}>
          scroll top
        </button>
      </Controls>

      <h2>Selection state</h2>
      <Controls>
        <span
          data-testid="joint-state"
          style={{
            background: '#edeff7',
            color: 'black',
            width: '100%',
            padding: '8px 16px',
            borderRadius: 4,
            fontFamily: 'monospace',
          }}
        >
          {JSON.stringify({
            fragment: jointData?.fragmentId ?? null,
            candidate: jointData?.candidate?.id ?? null,
            placement: resultantPlacement,
            candidates: jointData?.candidateCount ?? 0,
            hidden: Boolean(jointData?.hidden),
            stale: Boolean(jointData?.stale),
          })}
        </span>
      </Controls>
    </>
  );
}

function Mark({id, children}: {id: string; children: ReactNode}) {
  return (
    <mark
      className="joint-mark"
      data-annotation-fragment
      data-fragment-id={id}
      data-testid={`joint-mark-${id}`}
    >
      {children}
    </mark>
  );
}
