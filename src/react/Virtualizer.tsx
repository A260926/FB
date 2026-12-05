import {
  type JSX,
  type ReactElement,
  forwardRef,
  useImperativeHandle,
  type ReactNode,
  useRef,
  type RefObject,
  useReducer,
  type Ref,
  useMemo,
} from "react";
import {
  UPDATE_SCROLL_EVENT,
  ACTION_ITEMS_LENGTH_CHANGE,
  createVirtualStore,
  createListLayout,
  UPDATE_VIRTUAL_STATE,
  UPDATE_SCROLL_END_EVENT,
  UPDATE_SIZE_EVENT,
  getScrollSize,
  ACTION_START_OFFSET_CHANGE,
  createContainerDriver,
  type CacheSnapshot,
  type ScrollToIndexOpts,
  microtask,
  sort,
} from "../core/index.js";
import { useIsomorphicLayoutEffect } from "./useIsomorphicLayoutEffect.js";
import { getKey } from "./utils.js";
import { useStatic } from "./useStatic.js";
import { useLatestRef } from "./useLatestRef.js";
import { ListItem } from "./ListItem.js";
import { flushSync } from "react-dom";
import { useChildren } from "./useChildren.js";
import {
  type CustomContainerComponent,
  type CustomItemComponent,
  type TabNavigationConfig,
} from "./types.js";
import {
  createTabNavigationController,
  type TabNavigationController,
} from "./tabNavigation.js";

/**
 * Methods of {@link Virtualizer}.
 */
export interface VirtualizerHandle {
  /**
   * Get current {@link CacheSnapshot}.
   */
  readonly cache: CacheSnapshot;
  /**
   * Get current scrollTop, or scrollLeft if horizontal: true. Always positive even in RTL.
   */
  readonly scrollOffset: number;
  /**
   * Get current scrollHeight, or scrollWidth if horizontal: true.
   */
  readonly scrollSize: number;
  /**
   * Get current clientHeight, or clientWidth if horizontal: true.
   */
  readonly viewportSize: number;
  /**
   * Find nearest item index from offset, which is 0 if there are no items.
   * @param offset offset in pixels from the start of the scroll container
   */
  findItemIndex(offset: number): number;
  /**
   * Get item offset from start.
   * @param index index of item
   */
  getItemOffset(index: number): number;
  /**
   * Get item size.
   * @param index index of item
   */
  getItemSize(index: number): number;
  /**
   * Scroll to the item specified by index.
   * @param index index of item
   * @param opts options
   */
  scrollToIndex(index: number, opts?: ScrollToIndexOpts): void;
  /**
   * Scroll to the given offset.
   * @param offset offset from start
   */
  scrollTo(offset: number): void;
  /**
   * Scroll by the given offset.
   * @param offset offset from current position
   */
  scrollBy(offset: number): void;
}

/**
 * Props of {@link Virtualizer}.
 */
export interface VirtualizerProps<T = unknown> {
  /**
   * Elements rendered by this component.
   *
   * You can also pass a function and set {@link VirtualizerProps.data} to create elements lazily.
   */
  children: ReactNode | ((data: T, index: number) => ReactElement);
  /**
   * The data items rendered by this component. If you set a function to {@link VirtualizerProps.children}, you have to set this prop.
   */
  data?: ArrayLike<T>;
  /**
   * Extra space in pixels to render before/after the viewport. The default value is recommended for most cases. A smaller value gives better performance, and a larger value avoids showing blank items in fast scrolling.
   * @defaultValue 200
   */
  bufferSize?: number;
  /**
   * Item size hint for unmeasured items in pixels. It will help to reduce scroll jump when items are measured if used properly.
   *
   * - If not set, initial item sizes will be automatically estimated from measured sizes. This is recommended for most cases.
   * - If set, you can opt out estimation and use the value as initial item size.
   */
  itemSize?: number;
  /**
   * Set true only when items are added to or removed from the start of the list, such as when older items are loaded in reverse infinite scrolling. In that case, the scroll position is maintained from the end of the list instead of the start.
   *
   * **Do not set true in any other case, as it can cause unexpected behavior.**
   */
  shift?: boolean;
  /**
   * If true, rendered as a horizontally scrollable list. Otherwise rendered as a vertically scrollable list.
   */
  horizontal?: boolean;
  /**
   * List of indexes that should be always mounted, even when off screen.
   */
  keepMounted?: readonly number[];
  /**
   * Enable logical Tab/Shift+Tab navigation across the rows of the list.
   *
   * While a row has another focusable control in the tab direction, the browser's default behavior is kept. When Tab leaves the last focusable control of a row (or Shift+Tab leaves the first), the list scrolls to the next (or previous) available row and, once that row is actually mounted, hands the focus to its first (or last) focusable control.
   *
   * **Enabled only for vertical lists, normal DOM in the same document, and controls with no `tabindex` or `tabindex="0"`.** Positive tabindex, Shadow DOM, and nested virtualizers are not supported.
   * @defaultValue false
   */
  tabNavigation?: TabNavigationConfig;
  /**
   * You can restore cache by passing a {@link CacheSnapshot} on mount. This is useful when you want to restore scroll position after navigation. The snapshot can be obtained from {@link VirtualizerHandle.cache}.
   *
   * **The length of items should be the same as when you take the snapshot, otherwise restoration may not work as expected.**
   */
  cache?: CacheSnapshot;
  /**
   * The offset to the scrollable parent before virtualizer in pixels. If you put an element before virtualizer, you have to set its height to this prop.
   */
  startMargin?: number;
  /**
   * A prop for SSR. If set, the specified amount of items will be mounted in the initial rendering regardless of the container size until hydrated. The minimum value is 0.
   */
  ssrCount?: number;
  /**
   * Component or element type for container element.
   * @defaultValue "div"
   */
  as?: keyof JSX.IntrinsicElements | CustomContainerComponent;
  /**
   * Component or element type for item element. This component will get {@link CustomItemComponentProps} as props.
   * @defaultValue "div"
   */
  item?: keyof JSX.IntrinsicElements | CustomItemComponent;
  /**
   * Reference to the scrollable element. The default will get the direct parent element of virtualizer.
   */
  scrollRef?: RefObject<HTMLElement | null>;
  /**
   * Callback invoked whenever scroll offset changes.
   * @param offset Current scrollTop, or scrollLeft if horizontal: true.
   */
  onScroll?: (offset: number) => void;
  /**
   * Callback invoked when scrolling stops.
   */
  onScrollEnd?: () => void;
  /**
   * Callback invoked when the size of the viewport or the items changes.
   */
  onResize?: () => void;
}

/**
 * Customizable list virtualizer for advanced usage. See {@link VirtualizerProps} and {@link VirtualizerHandle}.
 */
export const Virtualizer = /*#__PURE__*/ forwardRef<
  VirtualizerHandle,
  VirtualizerProps
>(
  (
    {
      children,
      data,
      bufferSize,
      itemSize,
      shift,
      horizontal: horizontalProp,
      keepMounted,
      tabNavigation,
      cache,
      startMargin = 0,
      ssrCount,
      as: Element = "div",
      item: ItemElement = "div",
      scrollRef,
      onScroll: onScrollProp,
      onScrollEnd: onScrollEndProp,
      onResize: onResizeProp,
    },
    ref,
  ): ReactElement => {
    // Opted out on purpose. React Compiler has nothing to gain here for now: scrolling is bound by DOM mount/unmount and layout rather than scripting, the items are already memoized by React.memo, and the visible range and positions read from the store below change on every store update.
    // Making those reads memoizable needs an immutable snapshot per update, which costs allocation with useReducer or synchronous updates with useSyncExternalStore.
    "use no memo";

    Element = Element as "div";

    // https://github.com/inokawa/virtua/issues/1030
    const [renderElement, count] = useChildren(children, data);

    const containerRef = useRef<HTMLDivElement>(null);

    const isSSR = useRef(!!ssrCount);

    const onScroll = useLatestRef(onScrollProp);
    const onScrollEnd = useLatestRef(onScrollEndProp);
    const onResize = useLatestRef(onResizeProp);

    const [store, layout, driver, isHorizontal] = useStatic(() => {
      const _isHorizontal = !!horizontalProp;
      const _layout = createListLayout(count, itemSize, cache);
      const _store = createVirtualStore(_layout, ssrCount);
      return [
        _store,
        _layout,
        createContainerDriver(_store, _layout, _isHorizontal),
        _isHorizontal,
      ];
    });

    // Tab navigation has to read the latest render's logical order, while the
    // document listeners are registered only once. Only vertical lists are
    // supported.
    const tabIsEnabled = !!tabNavigation && !horizontalProp;
    const tabIsEnabledRef = useLatestRef(tabIsEnabled);
    const tabIsRowEnabled =
      typeof tabNavigation === "object" && tabNavigation.isRowEnabled;
    const tabIsRowEnabledRef = useLatestRef(
      (index: number) => (tabIsRowEnabled && tabIsRowEnabled(index)) ?? true,
    );
    const tabGetKeyRef = useRef<(index: number) => React.Key>(() => "");
    // Current synchronously during render, because `$getKeepIndexes()` below
    // is called before the layout effects update the other refs.
    const tabCountRef = useRef(count);
    tabCountRef.current = count;
    const tabRerenderRef = useRef<(() => void) | null>(null);
    const tabControllerRef = useRef<TabNavigationController | null>(null);
    if (!tabControllerRef.current) {
      tabControllerRef.current = createTabNavigationController({
        getContainer: () => containerRef.current,
        getListContainer: () =>
          horizontalProp
            ? containerRef.current
            : (containerRef.current?.parentElement ?? null),
        getCount: () => tabCountRef.current,
        getKey: (index) =>
          index >= 0 && index < tabCountRef.current
            ? tabGetKeyRef.current(index)
            : "",
        getEnabled: () => tabIsEnabledRef.current,
        getIsRowEnabled: () => tabIsRowEnabledRef.current || (() => true),
        requestRender: () => tabRerenderRef.current?.(),
        scrollToIndex: (index) =>
          driver.$scroll(index, { align: "nearest" }) as void,
      });
    }
    const tabController = tabControllerRef.current;

    // The elements length and cached items length are different just after element is added/removed.
    store.$update(ACTION_ITEMS_LENGTH_CHANGE, count, shift);
    store.$update(ACTION_START_OFFSET_CHANGE, startMargin);

    const [stateVersion, rerender] = useReducer(
      store.$getStateVersion,
      undefined,
      store.$getStateVersion,
    );
    // A separate version for the extra rows kept mounted by tab navigation
    // (the current focus row and the last pending handoff target).
    const [tabVersion, tabRerender] = useReducer((v: number) => v + 1, 0);
    void tabVersion;
    tabRerenderRef.current = tabRerender;

    const isScrolling = store.$isScrolling();
    const totalSize = store.$getTotalSize();

    const items: ReactElement[] = [];

    useIsomorphicLayoutEffect(() => {
      // https://github.com/inokawa/virtua/pull/1058
      let disposed = false;
      isSSR.current = false;

      // store must be subscribed first because others may dispatch update on init depending on implementation
      const unsubscribe = store.$subscribe((flag, sync) => {
        if (flag & UPDATE_VIRTUAL_STATE) {
          if (sync) {
            flushSync(rerender);
          } else {
            rerender();
          }
        }
        if (flag & UPDATE_SCROLL_EVENT) {
          onScroll.current && onScroll.current(store.$getScrollOffset());
        }
        if (flag & UPDATE_SCROLL_END_EVENT) {
          onScrollEnd.current && onScrollEnd.current();
        }
        if (flag & UPDATE_SIZE_EVENT) {
          onResize.current && onResize.current();
        }
      });
      const container = containerRef.current!;
      if (scrollRef) {
        // parent's ref doesn't exist when useLayoutEffect is called
        microtask(() => {
          // https://github.com/inokawa/virtua/pull/733
          if (!disposed && scrollRef.current) {
            driver.$observe(container, scrollRef.current);
          }
        });
      } else {
        driver.$observe(container);
      }

      return () => {
        disposed = true;
        unsubscribe();
        driver.$dispose();
      };
    }, []);

    useIsomorphicLayoutEffect(() => {
      driver.$effect();
    }, [stateVersion]);

    tabGetKeyRef.current = (index) => getKey(renderElement(index), index);

    const tabKeepIndexes = tabController
      ? tabController.$getKeepIndexes()
      : undefined;
    const tabIsActive = !!(tabController && tabIsEnabled);
    useIsomorphicLayoutEffect(() => {
      if (!tabIsActive) {
        return;
      }
      tabController!.$observe();
      return () => tabController!.$dispose();
    }, [tabIsActive]);

    // The logical order may have changed in many ways (insertion, deletion,
    // reordering), all of which have to be reconciled against the tracked keys.
    useIsomorphicLayoutEffect(() => {
      tabController && tabController.$onItemsChange();
    });
    useIsomorphicLayoutEffect(() => {
      tabController && tabController.$onEnabledChange();
    }, [tabIsEnabled]);

    const tabOnRowMount = useMemo(() => {
      if (!tabController) {
        return undefined;
      }
      return (el: HTMLElement, index: number) =>
        tabController.$onRowMount(
          el,
          getKey(renderElement(index), index),
          index,
        );
    }, [tabController, renderElement]);
    const tabOnRowUnmount = useMemo(() => {
      if (!tabController) {
        return undefined;
      }
      return (el: HTMLElement) => tabController.$onRowUnmount(el);
    }, [tabController]);

    useImperativeHandle(ref, () => {
      return {
        get cache() {
          return layout.$snapshot();
        },
        get scrollOffset() {
          return store.$getScrollOffset();
        },
        get scrollSize() {
          return getScrollSize(store);
        },
        get viewportSize() {
          return store.$getViewportSize();
        },
        findItemIndex: (offset) =>
          layout.$findIndex(offset - store.$getBaseOffset()),
        getItemOffset: store.$getItemOffset,
        getItemSize: layout.$getItemSize,
        scrollToIndex: driver.$scroll,
        scrollTo: (offset) => driver.$scroll(undefined, { offset }),
        scrollBy: (offset) =>
          driver.$scroll(undefined, {
            offset: offset + store.$getScrollOffset(),
          }),
      };
    }, []);

    const indexes: number[] = [];
    const addIndex = (index: number) => {
      if (index >= 0 && index < count && !indexes.includes(index)) {
        indexes.push(index);
      }
    };
    if (keepMounted) {
      const mounted = new Set(keepMounted);
      for (let [i, j] = store.$getRange(bufferSize); i <= j; i++) {
        mounted.add(i);
      }
      for (const index of sort([...mounted])) {
        if (index >= 0 && index < count) {
          addIndex(index);
        }
      }
    } else {
      for (let [i, j] = store.$getRange(bufferSize); i <= j; i++) {
        addIndex(i);
      }
    }
    if (tabKeepIndexes) {
      // Extra rows are only the current focus row and the pending handoff
      // target, never the whole list.
      for (const index of tabKeepIndexes) {
        if (index >= 0 && index < count) {
          addIndex(index);
        }
      }
      if (indexes.length > 1) {
        sort(indexes);
      }
    }
    for (const index of indexes) {
      const e = renderElement(index);
      items.push(
        <ListItem
          key={getKey(e, index)}
          _resizer={driver.$observeItem}
          _index={index}
          _offset={store.$getItemOffset(index)}
          _hide={layout.$isSizeEqual(index)}
          _as={ItemElement as "div"}
          _children={e}
          _isHorizontal={isHorizontal}
          _isSSR={isSSR.current}
          _onRowMount={tabOnRowMount}
          _onRowUnmount={tabOnRowUnmount}
        />,
      );
    }

    return (
      <Element
        ref={containerRef}
        style={{
          contain: "size style", // https://github.com/inokawa/virtua/pull/775 https://github.com/inokawa/virtua/issues/800
          flex: "none", // flex style can break layout
          position: "relative",
          width: isHorizontal ? totalSize : "100%",
          height: isHorizontal ? "100%" : totalSize,
          pointerEvents: isScrolling ? "none" : undefined,
        }}
      >
        {items}
      </Element>
    );
  },
) as <T>(
  props: VirtualizerProps<T> & { ref?: Ref<VirtualizerHandle> },
) => ReactElement;
