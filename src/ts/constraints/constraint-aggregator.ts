import type { ComponentItem } from '../items/component-item';
import type { ContentItem } from '../items/content-item';
import type { RowOrColumn } from '../items/row-or-column';
import type { Stack } from '../items/stack';
import { SizeUnitEnum } from '../utils/types';
import { AxisInterval, intersectIntervals, sumIntervals, UNLIMITED_SIZE } from '../utils/size-constraints';

/**
 * Axis along which constraints are evaluated. `width` is the horizontal axis
 * (the main axis of a row and the cross axis of a column); `height` is the
 * vertical axis (the main axis of a column and the cross axis of a row).
 *
 * @internal
 */
export type ConstraintAxis = 'width' | 'height';

/**
 * Walks the content item tree and combines the pixel constraints reported by
 * the active component containers into intervals for every layout node.
 *
 * Rules implemented here:
 *  - A {@link ComponentItem} contributes the constraints reported by its
 *    {@link ComponentContainer} (defaults `[0, Infinity]`).
 *  - A {@link Stack} only contributes the constraints of its ACTIVE component;
 *    hidden tabs are `display: none` and never participate. The stack header's
 *    real occupancy is added on the axis the header occupies (height for
 *    top/bottom headers, width for left/right headers).
 *  - A {@link RowOrColumn} combines its children along its main axis by
 *    summing intervals plus the actual splitter occupancy, and along its cross
 *    axis by intersecting the children's intervals (all children are stretched
 *    to the same cross size).
 *  - The declarative `minSize` config (and the configured default minimum for
 *    the orientation) is applied as a floor at the RowOrColumn child boundary,
 *    preserving the legacy minimum behaviour.
 *
 * All measurements are read from the live DOM where available and fall back to
 * the resolved `dimensions` config (header height / border width) before the
 * first layout pass has sized the elements.
 *
 * @internal
 */
export class ConstraintAggregator {
    /**
     * Effective outer-box interval of `item` on `axis`, including all nested
     * header and splitter occupancy.
     */
    static getItemAxisInterval(item: ContentItem, axis: ConstraintAxis): AxisInterval {
        if (item.isComponent) {
            const componentItem = item as ComponentItem;
            const constraints = componentItem.container.getSizeConstraints();
            return axis === 'width'
                ? { min: constraints.minWidth, max: constraints.maxWidth }
                : { min: constraints.minHeight, max: constraints.maxHeight };
        }

        if (item.isStack) {
            return ConstraintAggregator.getStackAxisInterval(item as Stack, axis);
        }

        if (item.isRow || item.isColumn) {
            return ConstraintAggregator.getRowOrColumnAxisInterval(item as RowOrColumn, axis);
        }

        // Ground item or any unknown node: no constraint.
        return { min: 0, max: UNLIMITED_SIZE };
    }

    /**
     * Main-axis intervals for the direct children of a RowOrColumn, in child
     * order. These are the intervals used by the allocation solver and by the
     * splitter drag feasible-range calculation.
     */
    static getChildMainIntervals(rowOrColumn: RowOrColumn): AxisInterval[] {
        const axis: ConstraintAxis = rowOrColumn.isColumn ? 'height' : 'width';
        const dimensions = rowOrColumn.layoutManager.layoutConfig.dimensions;

        return rowOrColumn.contentItems.map((child) => {
            const reported = ConstraintAggregator.getItemAxisInterval(child, axis);

            // Legacy declarative minimum: an explicit pixel `minSize` on the
            // child wins; otherwise the orientation default applies.
            let legacyMinimum: number;
            if (child.minSize !== undefined && child.minSizeUnit === SizeUnitEnum.Pixel) {
                legacyMinimum = child.minSize;
            } else {
                legacyMinimum = rowOrColumn.isColumn
                    ? dimensions.defaultMinItemHeight
                    : dimensions.defaultMinItemWidth;
            }

            return {
                min: Math.max(reported.min, legacyMinimum),
                max: reported.max,
            };
        });
    }

    /** Total actual occupancy of the splitters between `rowOrColumn` children. */
    static getSplitterOccupancy(rowOrColumn: RowOrColumn): number {
        const splitterCount = Math.max(rowOrColumn.getSplitterCount(), rowOrColumn.contentItems.length - 1);
        if (splitterCount <= 0) {
            return 0;
        }

        let total = 0;
        const splitters = rowOrColumn.getSplitters();
        for (let i = 0; i < splitterCount; i++) {
            const splitter = splitters[i];
            if (splitter !== undefined) {
                // The splitter's main-axis size is set inline and matches the
                // configured border width; measure it when laid out.
                const measured = rowOrColumn.isColumn
                    ? splitter.element.offsetHeight
                    : splitter.element.offsetWidth;
                total += measured > 0 ? measured : rowOrColumn.getSplitterSize();
            } else {
                total += rowOrColumn.getSplitterSize();
            }
        }
        return total;
    }

    private static getStackAxisInterval(stack: Stack, axis: ConstraintAxis): AxisInterval {
        const activeComponent = stack.getActiveComponentItem();
        const interval: AxisInterval = activeComponent !== undefined
            ? ConstraintAggregator.getItemAxisInterval(activeComponent, axis)
            : { min: 0, max: UNLIMITED_SIZE };

        const headerOccupancy = ConstraintAggregator.getStackHeaderOccupancy(stack, axis);
        return {
            min: interval.min + headerOccupancy,
            max: interval.max === UNLIMITED_SIZE ? UNLIMITED_SIZE : interval.max + headerOccupancy,
        };
    }

    private static getStackHeaderOccupancy(stack: Stack, axis: ConstraintAxis): number {
        const header = stack.header;
        if (!header.show) {
            return 0;
        }

        // A top/bottom header occupies vertical space (height); a left/right
        // header occupies horizontal space (width).
        const headerOccupiesAxis = header.leftRightSided ? 'width' : 'height';
        if (axis !== headerOccupiesAxis) {
            return 0;
        }

        const measured = axis === 'width' ? header.element.offsetWidth : header.element.offsetHeight;
        if (measured > 0) {
            return measured;
        }
        // Before the header has been sized by Header.updateTabSizes() the inline
        // dimension is not set yet; use the same configured thickness that
        // Stack.updateNodeSize() deducts from the content area.
        return stack.layoutManager.layoutConfig.dimensions.headerHeight;
    }

    private static getRowOrColumnAxisInterval(rowOrColumn: RowOrColumn, axis: ConstraintAxis): AxisInterval {
        const mainAxis: ConstraintAxis = rowOrColumn.isColumn ? 'height' : 'width';
        const childIntervals = rowOrColumn.contentItems.map((child) =>
            ConstraintAggregator.getItemAxisInterval(child, axis),
        );

        if (axis === mainAxis) {
            return sumIntervals(childIntervals, ConstraintAggregator.getSplitterOccupancy(rowOrColumn));
        }

        if (childIntervals.length === 0) {
            return { min: 0, max: UNLIMITED_SIZE };
        }
        return intersectIntervals(childIntervals);
    }
}
