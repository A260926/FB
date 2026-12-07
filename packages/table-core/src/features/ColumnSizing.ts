import { _getVisibleLeafColumns } from '..'
import {
  RowData,
  Column,
  Header,
  OnChangeFn,
  Table,
  Updater,
  TableFeature,
} from '../types'
import { getMemoOptions, makeStateUpdater, memo } from '../utils'
import {
  ColumnPinningPosition,
  ColumnPinningState,
} from './ColumnPinning'
import { VisibilityState } from './ColumnVisibility'
import { safelyAccessDocument } from '../utils/document'

//

export interface ColumnSizingTableState {
  columnSizing: ColumnSizingState
  columnSizingInfo: ColumnSizingInfoState
}

export type ColumnSizingState = Record<string, number>

export interface ColumnSizingInfoState {
  columnSizingStart: [string, number][]
  deltaOffset: null | number
  deltaPercentage: null | number
  isResizingColumn: false | string
  startOffset: null | number
  startSize: null | number
}

export type ColumnResizeMode = 'onChange' | 'onEnd'

export type ColumnResizeDirection = 'ltr' | 'rtl'

/**
 * Internal handle for an in-progress resize gesture. A layout restoration
 * cancels the active gesture so any late events from the old mouse/touch
 * interaction become no-ops.
 */
export interface ResizeGesture {
  cancelled: boolean
  cleanup?: () => void
}

/**
 * The one gesture currently in progress for each table instance, if any.
 * Kept outside table state so it never appears in snapshots.
 */
const activeResizeGestures = new WeakMap<Table<any>, ResizeGesture>()

/**
 * A leaf column participating in a group resize. Bound once when the gesture
 * starts, so mid-gesture state changes cannot alter the participant set or
 * the proportional weights.
 */
export interface GroupResizeParticipant {
  id: string
  startSize: number
  minSize: number
  maxSize: number
}

export interface ColumnSizingOptions {
  /**
   * Determines when the columnSizing state is updated. `onChange` updates the state when the user is dragging the resize handle. `onEnd` updates the state when the user releases the resize handle.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#columnresizemode)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  columnResizeMode?: ColumnResizeMode
  /**
   * Enables whole-group resizing. Dragging the resize handle of any segment
   * of a split group header redistributes the delta over every currently
   * visible, resizable leaf column of the group (including columns in the
   * left and right pinning areas), weighted by each column's size at the
   * start of the gesture. Columns saturating their `minSize`/`maxSize` give
   * up their remaining share to the columns that still have room. Defaults
   * to `false`, which preserves the per-leaf resize behavior.
   */
  columnResizeGroupMode?: boolean
  /**
   * Enables or disables column resizing for the column.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#enablecolumnresizing)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  enableColumnResizing?: boolean
  /**
   * Enables or disables right-to-left support for resizing the column. defaults to 'ltr'.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#columnResizeDirection)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  columnResizeDirection?: ColumnResizeDirection
  /**
   * If provided, this function will be called with an `updaterFn` when `state.columnSizing` changes. This overrides the default internal state management, so you will also need to supply `state.columnSizing` from your own managed state.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#oncolumnsizingchange)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  onColumnSizingChange?: OnChangeFn<ColumnSizingState>
  /**
   * If provided, this function will be called with an `updaterFn` when `state.columnSizingInfo` changes. This overrides the default internal state management, so you will also need to supply `state.columnSizingInfo` from your own managed state.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#oncolumnsizinginfochange)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  onColumnSizingInfoChange?: OnChangeFn<ColumnSizingInfoState>
}

export type ColumnSizingDefaultOptions = Pick<
  ColumnSizingOptions,
  | 'columnResizeMode'
  | 'onColumnSizingChange'
  | 'onColumnSizingInfoChange'
  | 'columnResizeDirection'
> &
  Pick<ColumnSizingOptions, 'columnResizeGroupMode'>

export interface ColumnSizingInstance {
  /**
   * If pinning, returns the total size of the center portion of the table by calculating the sum of the sizes of all unpinned/center leaf-columns.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#getcentertotalsize)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  getCenterTotalSize: () => number
  /**
   * Returns the total size of the left portion of the table by calculating the sum of the sizes of all left leaf-columns.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#getlefttotalsize)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  getLeftTotalSize: () => number
  /**
   * Returns the total size of the right portion of the table by calculating the sum of the sizes of all right leaf-columns.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#getrighttotalsize)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  getRightTotalSize: () => number
  /**
   * Returns the total size of the table by calculating the sum of the sizes of all leaf-columns.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#gettotalsize)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  getTotalSize: () => number
  /**
   * Resets column sizing to its initial state. If `defaultState` is `true`, the default state for the table will be used instead of the initialValue provided to the table.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#resetcolumnsizing)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  resetColumnSizing: (defaultState?: boolean) => void
  /**
   * Resets column sizing info to its initial state. If `defaultState` is `true`, the default state for the table will be used instead of the initialValue provided to the table.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#resetheadersizeinfo)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  resetHeaderSizeInfo: (defaultState?: boolean) => void
  /**
   * Sets the column sizing state using an updater function or a value. This will trigger the underlying `onColumnSizingChange` function if one is passed to the table options, otherwise the state will be managed automatically by the table.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#setcolumnsizing)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  setColumnSizing: (updater: Updater<ColumnSizingState>) => void
  /**
   * Sets the column sizing info state using an updater function or a value. This will trigger the underlying `onColumnSizingInfoChange` function if one is passed to the table options, otherwise the state will be managed automatically by the table.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#setcolumnsizinginfo)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  setColumnSizingInfo: (updater: Updater<ColumnSizingInfoState>) => void
  /**
   * Captures the user's current layout (column order, pinning, visibility and
   * committed column sizes) as a versioned snapshot suitable for persistence.
   * In-progress resize state (`columnSizingInfo`) is never included.
   */
  captureLayout: () => TableLayoutSnapshot
  /**
   * Restores a layout snapshot captured with `captureLayout`. Deleted columns
   * are ignored, new columns keep their definition order at the end, and
   * sizes are clamped to the current `minSize`/`maxSize`. Throws on an
   * unknown snapshot version, duplicate order ids, non-finite widths or a
   * column id pinned on both sides, before any state is modified. Cancels any
   * in-progress resize gesture.
   */
  restoreLayout: (snapshot: TableLayoutSnapshot) => void
  /**
   * Cancels the in-progress resize gesture, if any. After this returns,
   * events still delivered to the old gesture's handlers cannot modify
   * column sizing state.
   */
  _cancelActiveResize: () => void
}

export interface ColumnSizingColumnDef {
  /**
   * Enables or disables column resizing for the column.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#enableresizing)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  enableResizing?: boolean
  /**
   * The maximum allowed size for the column
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#maxsize)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  maxSize?: number
  /**
   * The minimum allowed size for the column
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#minsize)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  minSize?: number
  /**
   * The desired size for the column
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#size)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  size?: number
}

export interface ColumnSizingColumn {
  /**
   * Returns `true` if the column can be resized.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#getcanresize)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  getCanResize: () => boolean
  /**
   * Returns `true` if the column is currently being resized.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#getisresizing)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  getIsResizing: () => boolean
  /**
   * Returns the current size of the column.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#getsize)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  getSize: () => number
  /**
   * Returns the offset measurement along the row-axis (usually the x-axis for standard tables) for the header. This is effectively a sum of the offset measurements of all preceding (left) headers in relation to the current column.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#getstart)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  getStart: (position?: ColumnPinningPosition | 'center') => number
  /**
   * Returns the offset measurement along the row-axis (usually the x-axis for standard tables) for the header. This is effectively a sum of the offset measurements of all succeeding (right) headers in relation to the current column.
   */
  getAfter: (position?: ColumnPinningPosition | 'center') => number
  /**
   * Resets the column to its initial size.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#resetsize)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  resetSize: () => void
}

export interface ColumnSizingHeader {
  /**
   * Returns an event handler function that can be used to resize the header. It can be used as an:
   * - `onMouseDown` handler
   * - `onTouchStart` handler
   *
   * The dragging and release events are automatically handled for you.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#getresizehandler)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  getResizeHandler: (context?: Document) => (event: unknown) => void
  /**
   * Returns the current size of the header.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#getsize)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  getSize: () => number
  /**
   * Returns the offset measurement along the row-axis (usually the x-axis for standard tables) for the header. This is effectively a sum of the offset measurements of all preceding headers.
   * @link [API Docs](https://tanstack.com/table/v8/docs/api/features/column-sizing#getstart)
   * @link [Guide](https://tanstack.com/table/v8/docs/guide/column-sizing)
   */
  getStart: (position?: ColumnPinningPosition) => number
}

//

export const defaultColumnSizing = {
  size: 150,
  minSize: 20,
  maxSize: Number.MAX_SAFE_INTEGER,
}

export const TABLE_LAYOUT_SNAPSHOT_VERSION = 1

export interface TableLayoutSnapshot {
  version: 1
  columnOrder: string[]
  columnPinning: {
    left?: string[]
    right?: string[]
  }
  columnVisibility: Record<string, boolean>
  columnSizing: Record<string, number>
}

const roundToHundredth = (value: number) => Math.round(value * 100) / 100

/**
 * Distributes a target width delta over the gesture participants weighted by
 * their sizes at the start of the gesture. When a column reaches its
 * `minSize`/`maxSize`, the remainder keeps flowing to columns that still have
 * room. Returns the absolute size every participant should have. Hidden
 * columns, non-resizable columns and columns outside the group never appear
 * in `participants` and are therefore left untouched.
 */
export function distributeGroupResize(
  participants: GroupResizeParticipant[],
  delta: number
): Record<string, number> {
  const totalStartSize = participants.reduce(
    (sum, participant) => sum + participant.startSize,
    0
  )

  if (totalStartSize <= 0) {
    return participants.reduce(
      (acc, participant) => {
        acc[participant.id] = participant.startSize
        return acc
      },
      {} as Record<string, number>
    )
  }

  const sizes = participants.map(participant => participant.startSize)
  // A column is "open" while it can still absorb part of the remaining delta.
  const open = participants.map(() => true)
  let remaining = delta

  for (let guard = 0; guard < participants.length; guard++) {
    const openParticipants: GroupResizeParticipant[] = []
    const openIndices: number[] = []
    let openWeight = 0

    participants.forEach((participant, index) => {
      if (open[index]) {
        openParticipants.push(participant)
        openIndices.push(index)
        openWeight += participant.startSize
      }
    })

    if (!openParticipants.length || openWeight <= 0 || remaining === 0) {
      break
    }

    let saturated = 0

    openParticipants.forEach((participant, openIndex) => {
      const index = openIndices[openIndex]!
      const share = (remaining * participant.startSize) / openWeight
      const next = sizes[index]! + share
      const limit = remaining > 0 ? participant.maxSize : participant.minSize

      if (remaining > 0 ? next >= participant.maxSize : next <= participant.minSize) {
        sizes[index] = limit
        open[index] = false
        saturated++
      } else {
        sizes[index] = roundToHundredth(next)
      }
    })

    if (!saturated) {
      // No column hit a boundary: the full remaining delta was distributed.
      break
    }

    remaining =
      delta -
      participants.reduce(
        (sum, participant, index) => sum + (sizes[index]! - participant.startSize),
        0
      )
  }

  return participants.reduce(
    (acc, participant, index) => {
      acc[participant.id] = sizes[index]!
      return acc
    },
    {} as Record<string, number>
  )
}

const getDefaultColumnSizingInfoState = (): ColumnSizingInfoState => ({
  startOffset: null,
  startSize: null,
  deltaOffset: null,
  deltaPercentage: null,
  isResizingColumn: false,
  columnSizingStart: [],
})

/**
 * Structural validation for a layout snapshot. Throws before any state change
 * when the snapshot cannot be applied safely.
 */
function validateLayoutSnapshot(snapshot: unknown): asserts snapshot is TableLayoutSnapshot {
  if (
    snapshot === null ||
    typeof snapshot !== 'object'
  ) {
    throw new Error('Invalid table layout snapshot: expected an object')
  }

  const candidate = snapshot as Record<string, unknown>

  if (candidate.version !== TABLE_LAYOUT_SNAPSHOT_VERSION) {
    throw new Error(
      `Unsupported table layout snapshot version: ${String(candidate.version)}`
    )
  }

  if (!Array.isArray(candidate.columnOrder)) {
    throw new Error('Invalid table layout snapshot: columnOrder must be an array')
  }
  const orderIds = new Set<string>()
  for (const id of candidate.columnOrder) {
    if (typeof id !== 'string') {
      throw new Error(
        'Invalid table layout snapshot: columnOrder entries must be strings'
      )
    }
    if (orderIds.has(id)) {
      throw new Error(
        `Invalid table layout snapshot: duplicate columnOrder id '${id}'`
      )
    }
    orderIds.add(id)
  }

  if (
    candidate.columnPinning === null ||
    typeof candidate.columnPinning !== 'object'
  ) {
    throw new Error(
      'Invalid table layout snapshot: columnPinning must be an object'
    )
  }
  const pinning = candidate.columnPinning as Record<string, unknown>
  const checkPinList = (side: 'left' | 'right') => {
    const list = pinning[side]
    if (list === undefined) {
      return [] as string[]
    }
    if (!Array.isArray(list) || !list.every(id => typeof id === 'string')) {
      throw new Error(
        `Invalid table layout snapshot: columnPinning.${side} must be an array of strings`
      )
    }
    return list as string[]
  }
  const leftPins = checkPinList('left')
  const rightPins = checkPinList('right')
  const rightPinSet = new Set(rightPins)
  for (const id of leftPins) {
    if (rightPinSet.has(id)) {
      throw new Error(
        `Invalid table layout snapshot: column '${id}' is pinned to both left and right`
      )
    }
  }

  if (
    candidate.columnVisibility === null ||
    typeof candidate.columnVisibility !== 'object'
  ) {
    throw new Error(
      'Invalid table layout snapshot: columnVisibility must be an object'
    )
  }
  for (const visible of Object.values(
    candidate.columnVisibility as Record<string, unknown>
  )) {
    if (typeof visible !== 'boolean') {
      throw new Error(
        'Invalid table layout snapshot: columnVisibility values must be booleans'
      )
    }
  }

  if (
    candidate.columnSizing === null ||
    typeof candidate.columnSizing !== 'object'
  ) {
    throw new Error(
      'Invalid table layout snapshot: columnSizing must be an object'
    )
  }
  for (const [id, width] of Object.entries(
    candidate.columnSizing as Record<string, unknown>
  )) {
    if (typeof width !== 'number' || !Number.isFinite(width)) {
      throw new Error(
        `Invalid table layout snapshot: columnSizing.${id} must be a finite number`
      )
    }
  }
}

export const ColumnSizing: TableFeature = {
  getDefaultColumnDef: (): ColumnSizingColumnDef => {
    return defaultColumnSizing
  },
  getInitialState: (state): ColumnSizingTableState => {
    return {
      columnSizing: {},
      columnSizingInfo: getDefaultColumnSizingInfoState(),
      ...state,
    }
  },

  getDefaultOptions: <TData extends RowData>(
    table: Table<TData>
  ): ColumnSizingDefaultOptions => {
    return {
      columnResizeMode: 'onEnd',
      columnResizeDirection: 'ltr',
      columnResizeGroupMode: false,
      onColumnSizingChange: makeStateUpdater('columnSizing', table),
      onColumnSizingInfoChange: makeStateUpdater('columnSizingInfo', table),
    }
  },

  createColumn: <TData extends RowData, TValue>(
    column: Column<TData, TValue>,
    table: Table<TData>
  ): void => {
    column.getSize = () => {
      const columnSize = table.getState().columnSizing[column.id]

      return Math.min(
        Math.max(
          column.columnDef.minSize ?? defaultColumnSizing.minSize,
          columnSize ?? column.columnDef.size ?? defaultColumnSizing.size
        ),
        column.columnDef.maxSize ?? defaultColumnSizing.maxSize
      )
    }

    column.getStart = memo(
      position => [
        position,
        _getVisibleLeafColumns(table, position),
        table.getState().columnSizing,
      ],
      (position, columns) =>
        columns
          .slice(0, column.getIndex(position))
          .reduce((sum, column) => sum + column.getSize(), 0),
      getMemoOptions(table.options, 'debugColumns', 'getStart')
    )

    column.getAfter = memo(
      position => [
        position,
        _getVisibleLeafColumns(table, position),
        table.getState().columnSizing,
      ],
      (position, columns) =>
        columns
          .slice(column.getIndex(position) + 1)
          .reduce((sum, column) => sum + column.getSize(), 0),
      getMemoOptions(table.options, 'debugColumns', 'getAfter')
    )

    column.resetSize = () => {
      table.setColumnSizing(({ [column.id]: _, ...rest }) => {
        return rest
      })
    }
    column.getCanResize = () => {
      return (
        (column.columnDef.enableResizing ?? true) &&
        (table.options.enableColumnResizing ?? true)
      )
    }
    column.getIsResizing = () => {
      return table.getState().columnSizingInfo.isResizingColumn === column.id
    }
  },

  createHeader: <TData extends RowData, TValue>(
    header: Header<TData, TValue>,
    table: Table<TData>
  ): void => {
    header.getSize = () => {
      let sum = 0

      const recurse = (header: Header<TData, TValue>) => {
        if (header.subHeaders.length) {
          header.subHeaders.forEach(recurse)
        } else {
          sum += header.column.getSize() ?? 0
        }
      }

      recurse(header)

      return sum
    }
    header.getStart = () => {
      if (header.index > 0) {
        const prevSiblingHeader = header.headerGroup.headers[header.index - 1]!
        return prevSiblingHeader.getStart() + prevSiblingHeader.getSize()
      }

      return 0
    }
    header.getResizeHandler = _contextDocument => {
      const column = table.getColumn(header.column.id)
      const canResize = column?.getCanResize()

      return (e: unknown) => {
        if (!column || !canResize) {
          return
        }

        ;(e as any).persist?.()

        if (isTouchStartEvent(e)) {
          // lets not respond to multiple touches (e.g. 2 or 3 fingers)
          if (e.touches && e.touches.length > 1) {
            return
          }
        }

        const clientX = isTouchStartEvent(e)
          ? Math.round(e.touches[0]!.clientX)
          : (e as MouseEvent).clientX

        // Whole-group resize mode: dragging any segment of a (possibly split)
        // group header resizes every visible, resizable leaf of the whole
        // group once, across the left/center/right pinning areas.
        const isGroupResize =
          !!table.options.columnResizeGroupMode && header.subHeaders.length > 0

        let groupParticipants: GroupResizeParticipant[] | null = null
        let startSize: number
        let columnSizingStart: [string, number][]

        if (isGroupResize) {
          const seen = new Set<string>()
          groupParticipants = header.column
            .getLeafColumns()
            .filter(leafColumn => {
              if (seen.has(leafColumn.id)) {
                return false
              }
              seen.add(leafColumn.id)
              return leafColumn.getIsVisible() && leafColumn.getCanResize()
            })
            .map(leafColumn => ({
              id: leafColumn.id,
              startSize: leafColumn.getSize(),
              minSize:
                leafColumn.columnDef.minSize ?? defaultColumnSizing.minSize,
              maxSize:
                leafColumn.columnDef.maxSize ?? defaultColumnSizing.maxSize,
            }))

          if (!groupParticipants.length) {
            return
          }

          startSize = groupParticipants.reduce(
            (sum, participant) => sum + participant.startSize,
            0
          )
          columnSizingStart = groupParticipants.map(participant => [
            participant.id,
            participant.startSize,
          ])
        } else {
          startSize = header.getSize()

          columnSizingStart = header
            ? header.getLeafHeaders().map(d => [d.column.id, d.column.getSize()])
            : [[column.id, column.getSize()]]
        }

        // Bound at gesture start so mid-gesture state changes (including a
        // layout restore) cannot change the participant set or weights.
        const gesture: ResizeGesture = { cancelled: false }
        activeResizeGestures.set(table, gesture)

        const newColumnSizing: ColumnSizingState = {}

        const updateOffset = (
          eventType: 'move' | 'end',
          clientXPos?: number
        ) => {
          if (typeof clientXPos !== 'number' || gesture.cancelled) {
            return
          }

          if (isGroupResize && groupParticipants) {
            const deltaDirection =
              table.options.columnResizeDirection === 'rtl' ? -1 : 1
            const deltaOffset = (clientXPos - clientX) * deltaDirection

            const distributed = distributeGroupResize(
              groupParticipants,
              deltaOffset
            )

            Object.keys(distributed).forEach(columnId => {
              newColumnSizing[columnId] = distributed[columnId]!
            })

            table.setColumnSizingInfo(old => ({
              ...old,
              deltaOffset,
              deltaPercentage: startSize ? deltaOffset / startSize : 0,
            }))

            if (
              table.options.columnResizeMode === 'onChange' ||
              eventType === 'end'
            ) {
              // Only clamped, in-limit sizes are ever committed.
              table.setColumnSizing(old => ({
                ...old,
                ...newColumnSizing,
              }))
            }

            return
          }

          table.setColumnSizingInfo(old => {
            const deltaDirection =
              table.options.columnResizeDirection === 'rtl' ? -1 : 1
            const deltaOffset =
              (clientXPos - (old?.startOffset ?? 0)) * deltaDirection
            const deltaPercentage = Math.max(
              deltaOffset / (old?.startSize ?? 0),
              -0.999999
            )

            old.columnSizingStart.forEach(([columnId, headerSize]) => {
              newColumnSizing[columnId] =
                Math.round(
                  Math.max(headerSize + headerSize * deltaPercentage, 0) * 100
                ) / 100
            })

            return {
              ...old,
              deltaOffset,
              deltaPercentage,
            }
          })

          if (
            table.options.columnResizeMode === 'onChange' ||
            eventType === 'end'
          ) {
            table.setColumnSizing(old => ({
              ...old,
              ...newColumnSizing,
            }))
          }
        }

        const onMove = (clientXPos?: number) => updateOffset('move', clientXPos)

        const finishGesture = () => {
          gesture.cancelled = true
          activeResizeGestures.delete(table)
        }

        const onEnd = (clientXPos?: number) => {
          if (gesture.cancelled) {
            return
          }

          updateOffset('end', clientXPos)

          table.setColumnSizingInfo(old => ({
            ...old,
            isResizingColumn: false,
            startOffset: null,
            startSize: null,
            deltaOffset: null,
            deltaPercentage: null,
            columnSizingStart: [],
          }))

          finishGesture()
        }

        const contextDocument = safelyAccessDocument(_contextDocument)

        const mouseEvents = {
          moveHandler: (e: MouseEvent) => onMove(e.clientX),
          upHandler: (e: MouseEvent) => {
            contextDocument?.removeEventListener(
              'mousemove',
              mouseEvents.moveHandler
            )
            contextDocument?.removeEventListener(
              'mouseup',
              mouseEvents.upHandler
            )
            onEnd(e.clientX)
          },
        }

        const touchEvents = {
          moveHandler: (e: TouchEvent) => {
            if (e.cancelable) {
              e.preventDefault()
              e.stopPropagation()
            }
            onMove(e.touches[0]!.clientX)
            return false
          },
          upHandler: (e: TouchEvent) => {
            contextDocument?.removeEventListener(
              'touchmove',
              touchEvents.moveHandler
            )
            contextDocument?.removeEventListener(
              'touchend',
              touchEvents.upHandler
            )
            if (e.cancelable) {
              e.preventDefault()
              e.stopPropagation()
            }
            onEnd(e.touches[0]?.clientX)
          },
        }

        gesture.cleanup = () => {
          if (isTouchStartEvent(e)) {
            contextDocument?.removeEventListener(
              'touchmove',
              touchEvents.moveHandler
            )
            contextDocument?.removeEventListener(
              'touchend',
              touchEvents.upHandler
            )
          } else {
            contextDocument?.removeEventListener(
              'mousemove',
              mouseEvents.moveHandler
            )
            contextDocument?.removeEventListener(
              'mouseup',
              mouseEvents.upHandler
            )
          }
        }

        const passiveIfSupported = passiveEventSupported()
          ? { passive: false }
          : false

        if (isTouchStartEvent(e)) {
          contextDocument?.addEventListener(
            'touchmove',
            touchEvents.moveHandler,
            passiveIfSupported
          )
          contextDocument?.addEventListener(
            'touchend',
            touchEvents.upHandler,
            passiveIfSupported
          )
        } else {
          contextDocument?.addEventListener(
            'mousemove',
            mouseEvents.moveHandler,
            passiveIfSupported
          )
          contextDocument?.addEventListener(
            'mouseup',
            mouseEvents.upHandler,
            passiveIfSupported
          )
        }

        table.setColumnSizingInfo(old => ({
          ...old,
          startOffset: clientX,
          startSize,
          deltaOffset: 0,
          deltaPercentage: 0,
          columnSizingStart,
          isResizingColumn: column.id,
        }))
      }
    }
  },

  createTable: <TData extends RowData>(table: Table<TData>): void => {
    table.setColumnSizing = updater =>
      table.options.onColumnSizingChange?.(updater)
    table.setColumnSizingInfo = updater =>
      table.options.onColumnSizingInfoChange?.(updater)
    table.resetColumnSizing = defaultState => {
      table.setColumnSizing(
        defaultState ? {} : table.initialState.columnSizing ?? {}
      )
    }
    table.resetHeaderSizeInfo = defaultState => {
      table.setColumnSizingInfo(
        defaultState
          ? getDefaultColumnSizingInfoState()
          : table.initialState.columnSizingInfo ??
              getDefaultColumnSizingInfoState()
      )
    }
    table._cancelActiveResize = () => {
      const gesture = activeResizeGestures.get(table)
      if (gesture) {
        gesture.cancelled = true
        gesture.cleanup?.()
        activeResizeGestures.delete(table)
      }
    }
    table.captureLayout = (): TableLayoutSnapshot => {
      const state = table.getState()
      return {
        version: TABLE_LAYOUT_SNAPSHOT_VERSION,
        columnOrder: [...(state.columnOrder ?? [])],
        columnPinning: {
          left: [...(state.columnPinning?.left ?? [])],
          right: [...(state.columnPinning?.right ?? [])],
        },
        columnVisibility: { ...(state.columnVisibility ?? {}) },
        // Only committed sizes exist in columnSizing; drag-in-progress values
        // live in columnSizingInfo and are deliberately not captured.
        columnSizing: { ...(state.columnSizing ?? {}) },
      }
    }
    table.restoreLayout = (snapshot: TableLayoutSnapshot) => {
      // Validate everything first: an invalid snapshot must never leave the
      // table with a half-restored layout.
      validateLayoutSnapshot(snapshot)

      // End any in-progress gesture before touching state so its late events
      // cannot overwrite the restored layout.
      table._cancelActiveResize()

      const state = table.getState()
      const currentLeafIds = table.getAllLeafColumns().map(column => column.id)
      const currentLeafIdSet = new Set(currentLeafIds)

      // Order: keep the snapshot order for columns that still exist, then
      // append new columns in their current definition order.
      const orderedExisting = snapshot.columnOrder.filter(id =>
        currentLeafIdSet.has(id)
      )
      const orderedExistingSet = new Set(orderedExisting)
      const nextColumnOrder = [
        ...orderedExisting,
        ...currentLeafIds.filter(id => !orderedExistingSet.has(id)),
      ]

      // Pinning: drop deleted columns, keep each surviving side exactly as
      // saved (no re-pinning / reordering).
      const nextColumnPinning: ColumnPinningState = {
        left: (snapshot.columnPinning.left ?? []).filter(id =>
          currentLeafIdSet.has(id)
        ),
        right: (snapshot.columnPinning.right ?? []).filter(id =>
          currentLeafIdSet.has(id)
        ),
      }

      // Visibility: current configuration is the base; snapshot entries for
      // surviving columns override it. Entries belonging to deleted columns
      // are dropped.
      const nextColumnVisibility: VisibilityState = {}
      Object.entries(state.columnVisibility ?? {}).forEach(([id, visible]) => {
        if (currentLeafIdSet.has(id)) {
          nextColumnVisibility[id] = visible
        }
      })
      Object.entries(snapshot.columnVisibility).forEach(([id, visible]) => {
        if (currentLeafIdSet.has(id)) {
          nextColumnVisibility[id] = visible
        }
      })

      // Sizes: start from the current committed sizes for columns that still
      // exist (missing snapshot entries keep the current configuration) and
      // clamp every restored width to the column's current min/max. Only
      // in-limit values are written, so columnSizing never holds
      // out-of-range raw values. Sizes for deleted columns are discarded.
      const nextColumnSizing: ColumnSizingState = {}
      Object.entries(state.columnSizing ?? {}).forEach(([id, width]) => {
        if (currentLeafIdSet.has(id)) {
          nextColumnSizing[id] = width
        }
      })
      Object.entries(snapshot.columnSizing).forEach(([id, rawWidth]) => {
        if (!currentLeafIdSet.has(id)) {
          return
        }
        const column = table.getColumn(id)
        if (!column) {
          return
        }
        const minSize =
          column.columnDef.minSize ?? defaultColumnSizing.minSize
        const maxSize =
          column.columnDef.maxSize ?? defaultColumnSizing.maxSize
        nextColumnSizing[id] = Math.min(
          Math.max(rawWidth, minSize),
          maxSize
        )
      })

      // One state update carrying the complete restored layout.
      table.setState(old => ({
        ...old,
        columnOrder: nextColumnOrder,
        columnPinning: nextColumnPinning,
        columnVisibility: nextColumnVisibility,
        columnSizing: nextColumnSizing,
        columnSizingInfo: getDefaultColumnSizingInfoState(),
      }))
    }
    table.getTotalSize = () =>
      table.getHeaderGroups()[0]?.headers.reduce((sum, header) => {
        return sum + header.getSize()
      }, 0) ?? 0
    table.getLeftTotalSize = () =>
      table.getLeftHeaderGroups()[0]?.headers.reduce((sum, header) => {
        return sum + header.getSize()
      }, 0) ?? 0
    table.getCenterTotalSize = () =>
      table.getCenterHeaderGroups()[0]?.headers.reduce((sum, header) => {
        return sum + header.getSize()
      }, 0) ?? 0
    table.getRightTotalSize = () =>
      table.getRightHeaderGroups()[0]?.headers.reduce((sum, header) => {
        return sum + header.getSize()
      }, 0) ?? 0
  },
}

let passiveSupported: boolean | null = null
export function passiveEventSupported() {
  if (typeof passiveSupported === 'boolean') return passiveSupported

  let supported = false
  try {
    const options = {
      get passive() {
        supported = true
        return false
      },
    }

    const noop = () => {}

    window.addEventListener('test', noop, options)
    window.removeEventListener('test', noop)
  } catch (err) {
    supported = false
  }
  passiveSupported = supported
  return passiveSupported
}

function isTouchStartEvent(e: unknown): e is TouchEvent {
  return (e as TouchEvent).type === 'touchstart'
}
