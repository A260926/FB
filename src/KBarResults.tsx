import * as React from "react";
import { useVirtualizer } from "@tanstack/react-virtual";
import { ActionImpl } from "./action/ActionImpl";
import type { BatchItemStatus } from "./types";
import { getListboxItemId, KBAR_LISTBOX } from "./KBarSearch";
import { useKBar } from "./useKBar";
import { usePointerMovedSinceMount } from "./utils";

const START_INDEX = 0;

interface RenderParams<T = ActionImpl | string> {
  item: T;
  active: boolean;
  /** Batch mode: whether this action is checked. */
  checked?: boolean;
  /** Batch mode: zero-based position in the checked set. */
  checkedIndex?: number;
  /** Current batch execution status for this action, if it has one. */
  status?: BatchItemStatus;
}

interface KBarResultsProps {
  items: any[];
  onRender: (params: RenderParams) => React.ReactElement;
  maxHeight?: number;
}

export const KBarResults: React.FC<KBarResultsProps> = (props) => {
  const activeRef = React.useRef<HTMLDivElement | null>(null);
  const parentRef = React.useRef<HTMLDivElement>(null);

  // store a ref to all items so we do not have to pass
  // them as a dependency when setting up event listeners.
  const itemsRef = React.useRef(props.items);
  itemsRef.current = props.items;
  const rowVirtualizer = useVirtualizer({
    count: itemsRef.current.length,
    getScrollElement: () => parentRef.current,
    // rows are measured for real via `measureElement` below; this is only
    // the estimate used before that first measurement lands.
    estimateSize: () => 50,
  });

  const {
    query,
    search,
    currentRootActionId,
    activeIndex,
    options,
    batchMode,
    checkedActionIds,
    batchItems,
    activeItemsRef,
  } = useKBar((state) => ({
    search: state.searchQuery,
    currentRootActionId: state.currentRootActionId,
    activeIndex: state.activeIndex,
    batchMode: state.batchMode,
    checkedActionIds: state.checkedActionIds,
    batchItems: state.batchItems,
  }));

  // Publish the flattened list to the provider so `KBarSearch` can resolve
  // the active row for Ctrl+Space.
  React.useEffect(() => {
    if (!activeItemsRef) return;
    activeItemsRef.current = props.items;
    return () => {
      activeItemsRef.current = [];
    };
  }, [activeItemsRef, props.items]);

  const checkedIndexById = React.useMemo(() => {
    const map: Record<string, number> = {};
    for (let i = 0; i < checkedActionIds.length; i++) {
      map[checkedActionIds[i]] = i;
    }
    return map;
  }, [checkedActionIds]);

  const statusById = React.useMemo(() => {
    const map: Record<string, BatchItemStatus> = {};
    for (let i = 0; i < batchItems.length; i++) {
      map[batchItems[i].id] = batchItems[i].status;
    }
    return map;
  }, [batchItems]);

  // Keep the latest values available to the capture-phase key handler without
  // re-subscribing (and losing the handler between renders) whenever they
  // change.
  const handlerState = React.useRef({ activeIndex, batchMode });
  handlerState.current = { activeIndex, batchMode };

  React.useEffect(() => {
    const handler = (event) => {
      // IME composition owns the keystroke; never take over Ctrl+Space,
      // Enter or the arrow keys while composing. `keyCode` 229 is the
      // legacy signal browsers use for composition key events.
      if (event.isComposing || event.keyCode === 229) {
        return;
      }
      const { activeIndex: currentIndex, batchMode: currentBatchMode } =
        handlerState.current;
      if (event.key === "ArrowUp" || (event.ctrlKey && event.key === "p")) {
        event.preventDefault();
        event.stopPropagation();
        query.setActiveIndex((index) => {
          let nextIndex = index > START_INDEX ? index - 1 : index;
          // avoid setting active index on a group
          if (typeof itemsRef.current[nextIndex] === "string") {
            if (nextIndex === 0) return index;
            nextIndex -= 1;
          }
          return nextIndex;
        });
      } else if (
        event.key === "ArrowDown" ||
        (event.ctrlKey && event.key === "n")
      ) {
        event.preventDefault();
        event.stopPropagation();
        query.setActiveIndex((index) => {
          let nextIndex =
            index < itemsRef.current.length - 1 ? index + 1 : index;
          // avoid setting active index on a group
          if (typeof itemsRef.current[nextIndex] === "string") {
            if (nextIndex === itemsRef.current.length - 1) return index;
            nextIndex += 1;
          }
          return nextIndex;
        });
      } else if (currentBatchMode && event.key === " ") {
        // Ctrl+Space / Cmd+Space toggles the active row's check while the
        // search input keeps focus. It must not insert a space.
        if (event.ctrlKey || event.metaKey) {
          event.preventDefault();
          event.stopPropagation();
          const item = itemsRef.current[currentIndex];
          if (typeof item !== "string") {
            query.toggleCheckedAction(item.id);
          }
        }
      } else if (event.key === "Enter") {
        event.preventDefault();
        event.stopPropagation();
        if (currentBatchMode) {
          // Enter starts the checked batch, in check order. Repeated Enter
          // while a batch is live is a no-op inside the controller.
          query.runBatch();
        } else {
          // storing the active dom element in a ref prevents us from
          // having to calculate the current action to perform based
          // on the `activeIndex`, which we would have needed to add
          // as part of the dependencies array.
          activeRef.current?.click();
        }
      }
    };
    window.addEventListener("keydown", handler, { capture: true });
    return () =>
      window.removeEventListener("keydown", handler, { capture: true });
  }, [query]);

  // destructuring here to prevent linter warning to pass
  // entire rowVirtualizer in the dependencies array.
  const { scrollToIndex } = rowVirtualizer;
  React.useEffect(() => {
    scrollToIndex(activeIndex, {
      // ensure that if the first item in the list is a group
      // name and we are focused on the second item, to not
      // scroll past that group, hiding it.
      align: activeIndex <= 1 ? "end" : "auto",
    });
  }, [activeIndex, scrollToIndex]);

  // reset active index only when search or root action changes
  React.useEffect(() => {
    query.setActiveIndex(
      // avoid setting active index on a group
      typeof itemsRef.current[START_INDEX] === "string"
        ? START_INDEX + 1
        : START_INDEX
    );
  }, [search, currentRootActionId, query]);

  // adjust active index when items change (ie when actions load async)
  React.useEffect(() => {
    const currentIndex = activeIndex;
    const maxIndex = itemsRef.current.length - 1;

    if (currentIndex > maxIndex && maxIndex >= 0) {
      let newIndex = maxIndex;
      if (typeof itemsRef.current[newIndex] === "string" && newIndex > 0) {
        newIndex -= 1;
      }
      query.setActiveIndex(newIndex);
    } else if (
      currentIndex <= maxIndex &&
      typeof itemsRef.current[currentIndex] === "string"
    ) {
      let newIndex = currentIndex + 1;
      if (
        newIndex > maxIndex ||
        typeof itemsRef.current[newIndex] === "string"
      ) {
        newIndex = currentIndex - 1;
      }
      if (
        newIndex >= 0 &&
        newIndex <= maxIndex &&
        typeof itemsRef.current[newIndex] !== "string"
      ) {
        query.setActiveIndex(newIndex);
      }
    }
  }, [props.items, activeIndex, query]);

  const execute = React.useCallback(
    (item: RenderParams["item"]) => {
      if (typeof item === "string") return;
      if (batchMode) {
        const hasChildren = item.children && item.children.length > 0;
        if (hasChildren) {
          // Groups keep drilling down exactly as before.
          query.setSearch("");
          query.setCurrentRootAction(item.id);
          options.callbacks?.onSelectAction?.(item);
          return;
        }
        // In batch mode clicking a checkable leaf only toggles its check; it
        // never performs the action or closes the panel. Leaves without
        // `batchPerform` are not checkable and do nothing.
        query.toggleCheckedAction(item.id);
        return;
      }
      if (item.command) {
        item.command.perform(item);
        query.toggle();
      } else {
        query.setSearch("");
        query.setCurrentRootAction(item.id);
      }
      options.callbacks?.onSelectAction?.(item);
    },
    [batchMode, query, options]
  );

  const pointerMoved = usePointerMovedSinceMount();

  return (
    <div
      ref={parentRef}
      style={{
        maxHeight: props.maxHeight || 400,
        position: "relative",
        overflow: "auto",
      }}
    >
      <div
        role="listbox"
        id={KBAR_LISTBOX}
        aria-multiselectable={batchMode || undefined}
        style={{
          height: `${rowVirtualizer.getTotalSize()}px`,
          width: "100%",
        }}
      >
        {rowVirtualizer.getVirtualItems().map((virtualRow) => {
          const item = itemsRef.current[virtualRow.index];
          const handlers = typeof item !== "string" && {
            onPointerMove: () =>
              pointerMoved &&
              activeIndex !== virtualRow.index &&
              query.setActiveIndex(virtualRow.index),
            onPointerDown: (event: React.PointerEvent) => {
              query.setActiveIndex(virtualRow.index);
              // Keep focus on the search input while batch-selecting.
              if (batchMode) event.preventDefault();
            },
            onClick: () => execute(item),
          };
          const active = virtualRow.index === activeIndex;
          const isGroup = typeof item === "string";
          const checked =
            batchMode && !isGroup
              ? (checkedIndexById[item.id] ?? -1) !== -1
              : undefined;
          const checkedIndex =
            batchMode && !isGroup ? checkedIndexById[item.id] ?? -1 : undefined;
          const status = !isGroup ? statusById[item.id] : undefined;

          return (
            <div
              ref={(node) => {
                // the virtualizer measures this wrapper, so `onRender` is free
                // to return an element that does not accept a ref.
                rowVirtualizer.measureElement(node);
                if (active) activeRef.current = node;
              }}
              data-index={virtualRow.index}
              // The active row is expressed independently from the checked
              // state; changing the query or the virtual window only moves
              // `data-active`.
              data-active={active ? "true" : undefined}
              id={getListboxItemId(virtualRow.index)}
              role="option"
              // In batch mode `aria-selected` reflects the checked set, not
              // the active row. Outside batch mode the original semantics
              // (active row) are preserved. Group labels are not selectable.
              aria-selected={
                batchMode ? (isGroup ? undefined : checked) : active
              }
              // no `getItemKey` is configured, so the virtualizer's key is the
              // index; using it directly keeps the type portable across the
              // React versions we support.
              key={virtualRow.index}
              style={{
                position: "absolute",
                top: 0,
                left: 0,
                width: "100%",
                transform: `translateY(${virtualRow.start}px)`,
              }}
              {...handlers}
            >
              {props.onRender({
                item,
                active,
                checked,
                checkedIndex,
                status,
              })}
            </div>
          );
        })}
      </div>
    </div>
  );
};
