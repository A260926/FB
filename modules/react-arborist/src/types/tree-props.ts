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
   * Select how Shift+Arrow range selection interacts with external data
   * updates. The default ("contiguous") behavior recomputes the range from the
   * current row indices on every keypress.
   *
   * `"session"` keeps a session open across a run of Shift+Arrow presses: the
   * anchor and endpoint are tracked by node id, so a `data` update may reorder,
   * replace, or delete rows and collapse folders mid-preview without losing the
   * selection. The preview is committed when Shift is released and cancelled
   * by Escape or by focus leaving the tree.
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
