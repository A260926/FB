import * as React from "react";
import { ActionImpl } from "./action/ActionImpl";

export type ActionId = string;

export type Priority = number;

export type ActionSection =
  | string
  | {
      name: string;
      priority: Priority;
    };

export type BatchPerform = (helpers: { signal: AbortSignal }) => any;

export type Action = {
  id: ActionId;
  name: string;
  shortcut?: string[];
  keywords?: string;
  section?: ActionSection;
  icon?: string | React.ReactElement | React.ReactNode;
  subtitle?: string;
  perform?: (currentActionImpl: ActionImpl) => any;
  /**
   * Batch mode only. Leaf actions that provide this callback can be checked
   * in the command bar and run in check order by `query.runBatch()`.
   * Unlike `perform`, this callback is intentionally not wired into the
   * single-action command/history pipeline.
   */
  batchPerform?: BatchPerform;
  parent?: ActionId;
  priority?: Priority;
};

export type BatchItemStatus =
  | "pending"
  | "running"
  | "success"
  | "failed"
  | "skipped"
  | "canceled";

export interface BatchItemState {
  id: ActionId;
  status: BatchItemStatus;
  error?: unknown;
}

export type ActionStore = Record<ActionId, ActionImpl>;

export type ActionTree = Record<string, ActionImpl>;

export interface ActionGroup {
  name: string;
  actions: ActionImpl[];
}

export interface KBarOptions {
  animations?: {
    enterMs?: number;
    exitMs?: number;
  };
  callbacks?: {
    onOpen?: () => void;
    onClose?: () => void;
    onQueryChange?: (searchQuery: string) => void;
    onSelectAction?: (action: ActionImpl) => void;
  };
  /**
   * `disableScrollBarManagement` ensures that kbar will not
   * manipulate the document's `margin-right` property when open.
   * By default, kbar will add additional margin to the document
   * body when opened in order to prevent any layout shift with
   * the appearance/disappearance of the scrollbar.
   */
  disableScrollbarManagement?: boolean;
  /**
   * `disableDocumentLock` disables the "document lock" functionality
   * of kbar, where the body element's scrollbar is hidden and pointer
   * events are disabled when kbar is open. This is useful if you're using
   * a custom modal component that has its own implementation of this
   * functionality.
   */
  disableDocumentLock?: boolean;
  enableHistory?: boolean;
  /**
   * `toggleShortcut` enables customizing which keyboard shortcut triggers
   * kbar. Defaults to "$mod+k" (cmd+k / ctrl+k)
   */
  toggleShortcut?: string;
  /**
   * Enables batch selection/execution. Defaults to `false`, leaving the
   * command bar's search, shortcuts, single-action execution and
   * undo/redo behavior untouched.
   */
  batchMode?: boolean;
}

export interface KBarProviderProps {
  actions?: Action[];
  options?: KBarOptions;
  /**
   * Enables batch selection/execution. Also accepted via
   * `options.batchMode`. Defaults to `false`.
   */
  batchMode?: boolean;
  /**
   * Controlled checked action ids, in check order. When provided,
   * `onCheckedActionIdsChange` is called with the requested change and the
   * parent's next value wins.
   */
  checkedActionIds?: ActionId[];
  defaultCheckedActionIds?: ActionId[];
  onCheckedActionIdsChange?: (checkedActionIds: ActionId[]) => void;
}

export interface KBarState {
  searchQuery: string;
  visualState: VisualState;
  actions: ActionTree;
  currentRootActionId?: ActionId | null;
  activeIndex: number;
  disabled: boolean;
  batchMode: boolean;
  checkedActionIds: ActionId[];
  batchItems: BatchItemState[];
  batchRunning: boolean;
}

export interface KBarQuery {
  setCurrentRootAction: (actionId?: ActionId | null) => void;
  setVisualState: (
    cb: ((vs: VisualState) => VisualState) | VisualState
  ) => void;
  setSearch: (search: string) => void;
  registerActions: (actions: Action[]) => () => void;
  toggle: () => void;
  setActiveIndex: (cb: number | ((currIndex: number) => number)) => void;
  inputRefSetter: (el: HTMLInputElement) => void;
  getInput: () => HTMLInputElement;
  disable: (disable: boolean) => void;
  /** Toggle an action's checked state (only batch-capable leaf actions). */
  toggleCheckedAction: (actionId: ActionId) => void;
  /** Replace the checked set, in the supplied order. */
  setCheckedActionIds: (actionIds: ActionId[]) => void;
  /** Run the currently checked actions, in check order. */
  runBatch: () => void;
  /**
   * Cancel the current batch (aborts the in-flight callback). Returns `true`
   * when this call cancelled a batch that had not already been cancelled.
   */
  cancelBatch: () => boolean;
}

export interface IKBarContext {
  getState: () => KBarState;
  query: KBarQuery;
  subscribe: (
    collector: <C>(state: KBarState) => C,
    cb: <C>(collected: C) => void
  ) => void;
  options: KBarOptions;
  /**
   * Internal: the flattened results currently rendered by `KBarResults`.
   * `KBarSearch` consults it to resolve the active row for Ctrl+Space
   * without owning the virtualized list.
   */
  activeItemsRef?: { current: any[] };
}

export enum VisualState {
  animatingIn = "animating-in",
  showing = "showing",
  animatingOut = "animating-out",
  hidden = "hidden",
}

export interface HistoryItem {
  perform: () => any;
  negate: () => any;
}

export interface History {
  undoStack: HistoryItem[];
  redoStack: HistoryItem[];
  add: (item: HistoryItem) => HistoryItem;
  remove: (item: HistoryItem) => void;
  undo: (item?: HistoryItem) => void;
  redo: (item?: HistoryItem) => void;
  reset: () => void;
}
