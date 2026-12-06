import { BoolFunc } from "./utils.js";
import type * as handlers from "./handlers.js";
import type * as renderers from "./renderers.js";
import { ElementType, MouseEventHandler } from "react";
import { ListOnScrollProps, CommonProps as ReactWindowCommonProps } from "react-window";
import type { NodeApi } from "../interfaces/node-api.js";
import type { OpenMap } from "../state/open-slice.js";
import type { DndContextProps, SensorDescriptor, SensorOptions } from "@dnd-kit/core";

/** Returns the height in pixels for a given node's row. */
export type RowHeightAccessor<T> = (node: NodeApi<T>) => number;

export interface TreeProps<T> {
  /* Data Options */
  data?: readonly T[];
  initialData?: readonly T[];

  /* Data Handlers */
  onCreate?: handlers.CreateHandler<T>;
  onMove?: handlers.MoveHandler<T>;
  onRename?: handlers.RenameHandler<T>;
  onDelete?: handlers.DeleteHandler<T>;

  /* Renderers*/
  children?: ElementType<renderers.NodeRendererProps<T>>;
  renderRow?: ElementType<renderers.RowRendererProps<T>>;
  renderDragPreview?: ElementType<renderers.DragPreviewProps>;
  renderCursor?: ElementType<renderers.CursorProps>;
  renderContainer?: ElementType<{}>;

  /* Sizes */
  rowHeight?: number | RowHeightAccessor<T>;
  overscanCount?: number;
  width?: number | string;
  height?: number;
  indent?: number;
  paddingTop?: number;
  paddingBottom?: number;
  padding?: number;

  /* Config */
  childrenAccessor?: string | ((d: T) => readonly T[] | null);
  idAccessor?: string | ((d: T) => string);
  openByDefault?: boolean;
  selectionFollowsFocus?: boolean;
  disableMultiSelection?: boolean;
  disableDeselectOnClick?: boolean;
  /**
   * How Shift+ArrowDown/ArrowUp build a multi-row selection. The default
   * ("legacy") extends immediately against the current store selection. Set to
   * "session" to treat one Shift-hold as a live preview: the first Shift+Arrow
   * snapshots the selection and focus, each further arrow recomputes the range
   * from a fixed anchor against the tree as it currently is, Shift-release
   * commits, and Escape (or focus leaving the tree) restores the snapshot.
   * The session tolerates `data` being replaced, reordered, or deleted while
   * it is open and never depends on stale row indices.
   */
  rangeSelection?: "session";
  disableSelect?: string | boolean | BoolFunc<T>;
  disableEdit?: string | boolean | BoolFunc<T>;
  disableDrag?: string | boolean | BoolFunc<T>;
  disableDrop?:
    | string
    | boolean
    | ((args: { parentNode: NodeApi<T>; dragNodes: NodeApi<T>[]; index: number }) => boolean);

  /* Event Handlers */
  onActivate?: (node: NodeApi<T>) => void;
  onSelect?: (nodes: NodeApi<T>[]) => void;
  onScroll?: (props: ListOnScrollProps) => void;
  onToggle?: (id: string) => void;
  onFocus?: (node: NodeApi<T>) => void;

  /* Selection */
  selection?: string;

  /* Open State */
  initialOpenState?: OpenMap;

  /* Search */
  searchTerm?: string;
  searchMatch?: (node: NodeApi<T>, searchTerm: string) => boolean;

  /* Accessibility */
  "aria-label"?: string;
  "aria-labelledby"?: string;

  /* Extra */
  className?: string | undefined;
  rowClassName?: string | undefined;

  onClick?: MouseEventHandler;
  onContextMenu?: MouseEventHandler;
  /** Pointer-based sensors for @dnd-kit DndContext (e.g. MouseSensor, TouchSensor, PointerSensor).
   * Non-pointer sensors such as KeyboardSensor are not supported because hover targeting and collision
   * detection measure live pointer coordinates. Defaults to MouseSensor and a delayed TouchSensor. */
  sensors?: SensorDescriptor<SensorOptions>[];
  /** Custom @dnd-kit screen-reader instructions and announcements. Defaults to pointer-only instructions and node names. */
  accessibility?: DndContextProps["accessibility"];

  /* Custom react-window outer/inner elements */
  outerElementType?: ReactWindowCommonProps["outerElementType"];
  innerElementType?: ReactWindowCommonProps["innerElementType"];
}
