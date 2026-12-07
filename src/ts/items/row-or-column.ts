import { ComponentItemConfig, ItemConfig, RowOrColumnItemConfig, StackItemConfig } from '../config/config'
import { ResolvedRowOrColumnItemConfig, ResolvedStackItemConfig } from '../config/resolved-config'
import { Splitter } from '../controls/splitter'
import {
    adjacentSplitInterval,
    allocateConstrainedSizes,
    clampSplitBoundary,
    composeLinearConstraints,
    getAxisConstraints,
    SizeConstraints,
} from '../constraints/size-constraints'
import { AssertError } from '../errors/internal-error'
import { LayoutManager } from '../layout-manager'
import { DomConstants } from '../utils/dom-constants'
import { ItemType, JsonValue, SizeUnitEnum, WidthOrHeightPropertyName } from '../utils/types'
import {
    getElementHeight,
    getElementWidth,
    getElementWidthAndHeight,
    numberToPixels,
    pixelsToNumber,
    setElementHeight,
    setElementWidth
} from "../utils/utils"
import { ComponentItem } from './component-item'
import { ContentItem } from './content-item'

/** @public */
export class RowOrColumn extends ContentItem {
    /** @internal */
    private readonly _childElementContainer: HTMLElement;
    /** @internal */
    private readonly _configType: 'row' | 'column';
    /** @internal */
    private readonly _isColumn: boolean;
    /** @internal */
    private readonly _splitterSize: number;
    /** @internal */
    private readonly _splitterGrabSize: number;
    /** @internal */
    private readonly _dimension: WidthOrHeightPropertyName;
    /** @internal */
    private readonly _splitter: Splitter[] = [];
    /** @internal */
    private _splitterPosition: number | null;
    /** @internal */
    private _dragSession: RowOrColumn.SplitterDragSession | null;

    /** @internal */
    constructor(isColumn: boolean, layoutManager: LayoutManager, config: ResolvedRowOrColumnItemConfig,
        /** @internal */
        private _rowOrColumnParent: ContentItem
    ) {
        super(layoutManager, config, _rowOrColumnParent, RowOrColumn.createElement(document, isColumn));

        this.isRow = !isColumn;
        this.isColumn = isColumn;

        this._childElementContainer = this.element;
        this._splitterSize = layoutManager.layoutConfig.dimensions.borderWidth;
        this._splitterGrabSize = layoutManager.layoutConfig.dimensions.borderGrabWidth;
        this._isColumn = isColumn;
        this._dimension = isColumn ? 'height' : 'width';
        this._splitterPosition = null;
        this._dragSession = null;

        switch (config.type) {
            case ItemType.row:
            case ItemType.column:
                this._configType = config.type;
                break;
            default:
                throw new AssertError('ROCCCT00925');
        }
    }

    newComponent(componentType: JsonValue, componentState?: JsonValue, title?: string, index?: number): ComponentItem {
        const itemConfig: ComponentItemConfig = {
            type: 'component',
            componentType,
            componentState,
            title,
        };
        return this.newItem(itemConfig, index) as ComponentItem;
    }

    addComponent(componentType: JsonValue, componentState?: JsonValue, title?: string, index?: number): number {
        const itemConfig: ComponentItemConfig = {
            type: 'component',
            componentType,
            componentState,
            title,
        };
        return this.addItem(itemConfig, index);
    }

    newItem(itemConfig: RowOrColumnItemConfig | StackItemConfig | ComponentItemConfig,  index?: number): ContentItem {
        index = this.addItem(itemConfig, index);
        const createdItem = this.contentItems[index];

        if (ContentItem.isStack(createdItem) && (ItemConfig.isComponent(itemConfig))) {
            // createdItem is a Stack which was created to hold wanted component.  Return component
            return createdItem.contentItems[0];
        } else {
            return createdItem;
        }
    }

    addItem(itemConfig: RowOrColumnItemConfig | StackItemConfig | ComponentItemConfig,
        index?: number
    ): number {
        this.layoutManager.checkMinimiseMaximisedStack();
        const resolvedItemConfig = ItemConfig.resolve(itemConfig, false);
        const contentItem = this.layoutManager.createAndInitContentItem(resolvedItemConfig, this);
        return this.addChild(contentItem, index, false);
    }

    /**
     * Add a new contentItem to the Row or Column
     *
     * @param contentItem -
     * @param index - The position of the new item within the Row or Column.
     *                If no index is provided the item will be added to the end
     * @param suspendResize - If true the items won't be resized. This will leave the item in
     *                        an inconsistent state and is only intended to be used if multiple
     *                        children need to be added in one go and resize is called afterwards
     *
     * @returns
     */
    override addChild(contentItem: ContentItem, index?: number, suspendResize?: boolean): number {

        // contentItem = this.layoutManager._$normalizeContentItem(contentItem, this);

        if (index === undefined) {
            index = this.contentItems.length;
        }

        if (this.contentItems.length > 0) {
            const splitterElement = this.createSplitter(Math.max(0, index - 1)).element;

            if (index > 0) {
                this.contentItems[index - 1].element.insertAdjacentElement('afterend', splitterElement);
                splitterElement.insertAdjacentElement('afterend', contentItem.element);
            } else {
                this.contentItems[0].element.insertAdjacentElement('beforebegin', splitterElement);
                splitterElement.insertAdjacentElement('beforebegin', contentItem.element);
            }
        } else {
            this._childElementContainer.appendChild(contentItem.element);
        }

        super.addChild(contentItem, index);

        const newItemSize = (1 / this.contentItems.length) * 100;

        if (suspendResize === true) {
            this.emitBaseBubblingEvent('stateChanged');
            return index;
        }

        for (let i = 0; i < this.contentItems.length; i++) {
            const indexedContentItem = this.contentItems[i];
            if (indexedContentItem === contentItem) {
                contentItem.size = newItemSize;
            } else {
                const itemSize = indexedContentItem.size *= (100 - newItemSize) / 100;
                indexedContentItem.size = itemSize;
            }
        }

        this.updateSize(false);
        this.emitBaseBubblingEvent('stateChanged');

        return index;
    }

    /**
     * Removes a child of this element
     *
     * @param contentItem -
     * @param keepChild - If true the child will be removed, but not destroyed
     *
     */
    override removeChild(contentItem: ContentItem, keepChild: boolean): void {
        const index = this.contentItems.indexOf(contentItem);
        const splitterIndex = Math.max(index - 1, 0);

        if (index === -1) {
            throw new Error('Can\'t remove child. ContentItem is not child of this Row or Column');
        }

        /**
         * Remove the splitter before the item or after if the item happens
         * to be the first in the row/column
         */
        if (this._splitter[splitterIndex]) {
            this._splitter[splitterIndex].destroy();
            this._splitter.splice(splitterIndex, 1);
        }

        super.removeChild(contentItem, keepChild);

        if (this.contentItems.length === 1 && this.isClosable === true) {
            const childItem = this.contentItems[0];
            this.contentItems.length = 0;
            this._rowOrColumnParent.replaceChild(this, childItem, true);
        } else {
            this.updateSize(false);
            this.emitBaseBubblingEvent('stateChanged');
        }
    }

    /**
     * Replaces a child of this Row or Column with another contentItem
     */
    override replaceChild(oldChild: ContentItem, newChild: ContentItem): void {
        const size = oldChild.size;
        super.replaceChild(oldChild, newChild);
        newChild.size = size;
        this.updateSize(false);
        this.emitBaseBubblingEvent('stateChanged');
    }

    /**
     * Called whenever the dimensions of this item or one of its parents change
     */
    override updateSize(force: boolean): void {
        this.layoutManager.beginVirtualSizedContainerAdding();
        try {
            this.updateNodeSize();
            this.updateContentItemsSize(force);
        } finally {
            this.layoutManager.endVirtualSizedContainerAdding();
        }
    }

    /**
     * Invoked recursively by the layout manager. ContentItem.init appends
     * the contentItem's DOM elements to the container, RowOrColumn init adds splitters
     * in between them
     * @internal
     */
    override init(): void {
        if (this.isInitialised === true) return;

        this.updateNodeSize();

        for (let i = 0; i < this.contentItems.length; i++) {
            this._childElementContainer.appendChild(this.contentItems[i].element);
        }

        super.init();

        for (let i = 0; i < this.contentItems.length - 1; i++) {
            this.contentItems[i].element.insertAdjacentElement('afterend', this.createSplitter(i).element);
        }

        this.initContentItems();
    }

    toConfig(): ResolvedRowOrColumnItemConfig {
        const result: ResolvedRowOrColumnItemConfig = {
            type: this.type as 'row' | 'column',
            content: this.calculateConfigContent() as (ResolvedRowOrColumnItemConfig | ResolvedStackItemConfig)[],
            size: this.size,
            sizeUnit: this.sizeUnit,
            minSize: this.minSize,
            minSizeUnit: this.minSizeUnit,
            id: this.id,
            isClosable: this.isClosable,
        }
        return result;
    }

    /**
     * Composes the reported constraints of all children along both axes.
     * Main-axis intervals are summed together with the real splitter
     * occupancy; cross-axis intervals are intersected because every child is
     * stretched to the cross size.
     * @internal
     */
    override getSizeConstraints(): SizeConstraints {
        const childConstraints = this.contentItems.map((contentItem) => contentItem.getSizeConstraints());
        return composeLinearConstraints({
            mainAxis: this._dimension === 'width' ? 'width' : 'height',
            children: childConstraints,
            splitterThickness: this.getSplitterThickness(),
            splitterCount: Math.max(0, this.contentItems.length - 1),
        });
    }

    /** @internal */
    private getSplitterThickness(): number {
        const firstSplitter = this._splitter[0];
        if (firstSplitter !== undefined) {
            const measured = this._isColumn ? firstSplitter.element.offsetHeight : firstSplitter.element.offsetWidth;
            if (Number.isFinite(measured) && measured > 0) {
                return measured;
            }
        }
        return this._splitterSize;
    }

    /** @internal */
    protected override setParent(parent: ContentItem): void {
        this._rowOrColumnParent = parent;
        super.setParent(parent);
    }

    /** @internal */
    private updateNodeSize(): void {
        if (this.contentItems.length > 0) {
            this.calculateRelativeSizes();
            this.setAbsoluteSizes();
        }
        this.emitBaseBubblingEvent('stateChanged');
        this.emit('resize');
    }

    /**
     * Turns the relative sizes calculated by calculateRelativeSizes into
     * absolute pixel values and applies them to the children's DOM elements.
     *
     * The pixel allocation is constraint-aware: each child keeps its reported
     * minimum/maximum along the main axis while the configured percentages
     * remain the proportional target (and the saved user ratios).
     * @internal
     */
    private setAbsoluteSizes() {
        const absoluteSizes = this.calculateAbsoluteSizes();
        const itemSizes = this.calculateConstraintAwareItemSizes(absoluteSizes.totalSize);

        for (let i = 0; i < this.contentItems.length; i++) {
            if (this._isColumn) {
                setElementWidth(this.contentItems[i].element, absoluteSizes.crossAxisSize);
                setElementHeight(this.contentItems[i].element, itemSizes[i]);
            } else {
                setElementWidth(this.contentItems[i].element, itemSizes[i]);
                setElementHeight(this.contentItems[i].element, absoluteSizes.crossAxisSize);
            }
        }
    }

    /**
     * Allocates the available main-axis pixels among the children using their
     * current relative sizes as weights and their composed constraints as
     * hard bounds.
     * @internal
     */
    private calculateConstraintAwareItemSizes(totalSize: number): number[] {
        const axis: 'width' | 'height' = this._dimension === 'width' ? 'width' : 'height';
        const weights: number[] = [];
        const minimums: number[] = [];
        const maximums: number[] = [];

        for (const contentItem of this.contentItems) {
            weights.push(contentItem.size);
            const axisConstraints = getAxisConstraints(contentItem.getSizeConstraints(), axis);
            minimums.push(axisConstraints.min);
            maximums.push(axisConstraints.max);
        }

        return allocateConstrainedSizes(weights, minimums, maximums, totalSize);
    }

    /**
     * Calculates the absolute sizes of all of the children of this Item.
     * @returns Set with absolute sizes and additional pixels.
     * @internal
     */
    private calculateAbsoluteSizes(): RowOrColumn.AbsoluteSizes {
        const totalSplitterSize = (this.contentItems.length - 1) * this._splitterSize;
        const { width: elementWidth, height: elementHeight } = getElementWidthAndHeight(this.element);

        let totalSize: number;
        let crossAxisSize: number;
        if (this._isColumn) {
            totalSize = elementHeight - totalSplitterSize;
            crossAxisSize = elementWidth;
        } else {
            totalSize = elementWidth - totalSplitterSize;
            crossAxisSize = elementHeight;
        }

        let totalAssigned = 0;
        const itemSizes = [];

        for (let i = 0; i < this.contentItems.length; i++) {
            const contentItem = this.contentItems[i];
            let itemSize: number;
            if (contentItem.sizeUnit === SizeUnitEnum.Percent) {
                itemSize = Math.floor(totalSize * (contentItem.size / 100));
            } else {
                throw new AssertError('ROCCAS6692');
            }

            totalAssigned += itemSize;
            itemSizes.push(itemSize);
        }

        const additionalPixel = Math.floor(totalSize - totalAssigned);

        return {
            itemSizes,
            additionalPixel,
            totalSize,
            crossAxisSize,
        };
    }

    /**
     * Calculates the relative sizes of all children of this Item. The logic
     * is as follows:
     *
     * - Add up the total size of all items that have a configured size
     *
     * - If the total == 100 (check for floating point errors)
     *        Excellent, job done
     *
     * - If the total is \> 100,
     *        set the size of items without set dimensions to 1/3 and add this to the total
     *        set the size off all items so that the total is hundred relative to their original size
     *
     * - If the total is \< 100
     *        If there are items without set dimensions, distribute the remainder to 100 evenly between them
     *        If there are no items without set dimensions, increase all items sizes relative to
     *        their original size so that they add up to 100
     *
     * @internal
     */
    private calculateRelativeSizes() {

        let total = 0;
        const itemsWithFractionalSize: ContentItem[] = [];
        let totalFractionalSize = 0;

        for (let i = 0; i < this.contentItems.length; i++) {
            const contentItem = this.contentItems[i];
            const sizeUnit = contentItem.sizeUnit;
            switch (sizeUnit) {
                case SizeUnitEnum.Percent: {
                    total += contentItem.size;
                    break;
                }
                case SizeUnitEnum.Fractional: {
                    itemsWithFractionalSize.push(contentItem);
                    totalFractionalSize += contentItem.size;
                    break;
                }
                default:
                    throw new AssertError('ROCCRS49110', JSON.stringify(contentItem));
            }
        }

        /**
         * Everything adds up to hundred, all good :-)
         */
        if (Math.round(total) === 100) {
            this.respectMinItemSize();
            return;
        } else {
            /**
             * Allocate the remaining size to the items with a fractional size
             */
            if (Math.round(total) < 100 && itemsWithFractionalSize.length > 0) {
                const fractionalAllocatedSize = 100 - total;
                for (let i = 0; i < itemsWithFractionalSize.length; i++) {
                    const contentItem = itemsWithFractionalSize[i];
                    contentItem.size = fractionalAllocatedSize * (contentItem.size / totalFractionalSize);
                    contentItem.sizeUnit = SizeUnitEnum.Percent;
                }
                this.respectMinItemSize();
                return;
            } else {

                /**
                 * If the total is > 100, but there are also items with a fractional size, assign another 50%
                 * to the fractional items
                 *
                 * This will be reset in the next step
                 */
                if (Math.round(total) > 100 && itemsWithFractionalSize.length > 0) {
                    for (let i = 0; i < itemsWithFractionalSize.length; i++) {
                        const contentItem = itemsWithFractionalSize[i];
                        contentItem.size = 50 * (contentItem.size / totalFractionalSize);
                        contentItem.sizeUnit = SizeUnitEnum.Percent;
                    }
                    total += 50;
                }

                /**
                 * Set every items size relative to 100 relative to its size to total
                 */
                for (let i = 0; i < this.contentItems.length; i++) {
                    const contentItem = this.contentItems[i];
                    contentItem.size = (contentItem.size / total) * 100;
                }

                this.respectMinItemSize();
            }
        }
    }

    /**
     * Adjusts the column widths to respect the dimensions minItemWidth if set.
     * @internal
     */
    private respectMinItemSize() {
        interface Entry {
            size: number;
        }

        const minItemSize = this.calculateContentItemMinSize(this);

        if (minItemSize <= 0 || this.contentItems.length <= 1) {
            return;
        } else {
            let totalOverMin = 0;
            let totalUnderMin = 0;
            const entriesOverMin: Entry[] = [];
            const allEntries: Entry[] = [];

            const absoluteSizes = this.calculateAbsoluteSizes();

            /**
             * Figure out how much we are under the min item size total and how much room we have to use.
             */
            for (let i = 0; i < absoluteSizes.itemSizes.length; i++) {
                const itemSize = absoluteSizes.itemSizes[i];

                let entry: Entry;
                if (itemSize < minItemSize) {
                    totalUnderMin += minItemSize - itemSize;
                    entry = {
                        size: minItemSize
                    };

                } else {
                    totalOverMin += itemSize - minItemSize;
                    entry = {
                        size: itemSize
                    };
                    entriesOverMin.push(entry);
                }

                allEntries.push(entry);
            }

            /**
             * If there is nothing under min, or there is not enough over to make up the difference, do nothing.
             */
            if (totalUnderMin === 0 || totalUnderMin > totalOverMin) {
                return;
            } else {
                /**
                 * Evenly reduce all columns that are over the min item width to make up the difference.
                 */
                const reducePercent = totalUnderMin / totalOverMin;
                let remainingSize = totalUnderMin;
                for (let i = 0; i < entriesOverMin.length; i++) {
                    const entry = entriesOverMin[i];
                    const reducedSize = Math.round((entry.size - minItemSize) * reducePercent);
                    remainingSize -= reducedSize;
                    entry.size -= reducedSize;
                }

                /**
                 * Take anything remaining from the last item.
                 */
                if (remainingSize !== 0) {
                    allEntries[allEntries.length - 1].size -= remainingSize;
                }

                /**
                 * Set every items size relative to 100 relative to its size to total
                 */
                for (let i = 0; i < this.contentItems.length; i++) {
                    const contentItem = this.contentItems[i];
                    contentItem.size = (allEntries[i].size / absoluteSizes.totalSize) * 100;
                }
            }
        }
    }

    /**
     * Instantiates a new Splitter, binds events to it and adds
     * it to the array of splitters at the position specified as the index argument
     *
     * What it doesn't do though is append the splitter to the DOM
     *
     * @param index - The position of the splitter
     *
     * @returns
     * @internal
     */
    private createSplitter(index: number): Splitter {
        const splitter = new Splitter(this._isColumn, this._splitterSize, this._splitterGrabSize);
        splitter.on('drag', (offsetX, offsetY) => this.onSplitterDrag(splitter, offsetX, offsetY));
        splitter.on('dragStop', () => this.onSplitterDragStop(splitter));
        splitter.on('dragStart', () => this.onSplitterDragStart(splitter));
        this._splitter.splice(index, 0, splitter);
        return splitter;
    }

    /**
     * Locates the instance of Splitter in the array of
     * registered splitters and returns a map containing the contentItem
     * before and after the splitters, both of which are affected if the
     * splitter is moved
     *
     * @returns A map of contentItems that the splitter affects
     * @internal
     */
    private getSplitItems(splitter: Splitter) {
        const index = this._splitter.indexOf(splitter);

        return {
            before: this.contentItems[index],
            after: this.contentItems[index + 1]
        };
    }

    private calculateContentItemMinSize(contentItem: ContentItem) {
        const minSize = contentItem.minSize;
        if (minSize !== undefined) {
            if (contentItem.minSizeUnit === SizeUnitEnum.Pixel) {
                return minSize;
            } else {
                throw new AssertError('ROCGMD98831', JSON.stringify(contentItem));
            }
        } else {
            const dimensions = this.layoutManager.layoutConfig.dimensions;
            return this._isColumn ? dimensions.defaultMinItemHeight : dimensions.defaultMinItemWidth;
        }
    }

    /**
     * Gets the minimum dimensions for the given item configuration array
     * @internal
     */
    private calculateContentItemsTotalMinSize(contentItems: readonly ContentItem[]) {
        let totalMinSize = 0;

        for (const contentItem of contentItems) {
            totalMinSize += this.calculateContentItemMinSize(contentItem);
        }

        return totalMinSize;
    }

    /**
     * Invoked when a splitter's dragListener fires dragStart. Opens a gesture
     * session anchored on the sizes currently applied to the two affected
     * items. Feasible intervals are recomputed on every move from the current
     * constraints, so a tab switch or a new size report arriving mid-gesture
     * is picked up without falling back to the drag-start ratio.
     * @internal
     */
    private onSplitterDragStart(splitter: Splitter) {
        const items = this.getSplitItems(splitter);

        this._dragSession = {
            splitter,
            startBeforeSize: this.readItemMainSize(items.before),
            startAfterSize: this.readItemMainSize(items.after),
            lastRawDelta: 0,
            lastClampedBoundary: this.readItemMainSize(items.before),
        };
        this._splitterPosition = 0;
    }

    /**
     * Reads the currently applied main-axis pixel size of an item from its
     * inline style (the layout writes explicit px there), falling back to the
     * measured DOM size.
     * @internal
     */
    private readItemMainSize(contentItem: ContentItem): number {
        const inlineSize = pixelsToNumber(contentItem.element.style[this._dimension]);
        if (Number.isFinite(inlineSize) && inlineSize > 0) {
            return inlineSize;
        }
        return this._dimension === 'width' ? getElementWidth(contentItem.element) : getElementHeight(contentItem.element);
    }

    /**
     * Invoked when a splitter's DragListener fires drag. Updates the
     * splitter's DOM position only (item sizes are committed on dragStop) so
     * resize events stay minimized. The feasible interval is recomputed from
     * the current item sizes and the composed constraints of both sides; the
     * gesture is re-anchored to the current frame and clamped, never writing
     * negative sizes.
     *
     * @param splitter -
     * @param offsetX - Cumulative pointer pixel delta from drag start (x axis)
     * @param offsetY - Cumulative pointer pixel delta from drag start (y axis)
     * @internal
     */
    private onSplitterDrag(splitter: Splitter, offsetX: number, offsetY: number) {
        const session = this._dragSession;
        if (session === null || session.splitter !== splitter) {
            return;
        }

        const rawDelta = this._isColumn ? offsetY : offsetX;
        session.lastRawDelta = rawDelta;

        const clampedOffset = this.computeClampedDragOffset(session, rawDelta);
        this._splitterPosition = clampedOffset;

        const offsetPixels = numberToPixels(clampedOffset);
        if (this._isColumn) {
            splitter.element.style.top = offsetPixels;
        } else {
            splitter.element.style.left = offsetPixels;
        }
    }

    /**
     * Recomputes the feasible split interval from the current geometry and
     * constraints and returns the clamped splitter offset (relative to its
     * normal flow position in the current layout frame).
     * @internal
     */
    private computeClampedDragOffset(session: RowOrColumn.SplitterDragSession, rawDelta: number): number {
        const items = this.getSplitItems(session.splitter);
        const beforeSize = this.readItemMainSize(items.before);
        const afterSize = this.readItemMainSize(items.after);
        const total = beforeSize + afterSize;

        const axis: 'width' | 'height' = this._dimension === 'width' ? 'width' : 'height';
        const beforeAxis = getAxisConstraints(items.before.getSizeConstraints(), axis);
        const afterAxis = getAxisConstraints(items.after.getSizeConstraints(), axis);
        const interval = adjacentSplitInterval(beforeAxis, afterAxis, total);

        // Pointer deltas are measured from the drag-start frame. If a
        // constraint change/tab switch triggered a relayout that moved the
        // before item's flow edge, shift the candidate into the current frame
        // so the indicator follows the current gesture instead of jumping.
        const frameShift = beforeSize - session.startBeforeSize;
        const candidateBoundary = beforeSize + (rawDelta - frameShift);
        const clampedBoundary = clampSplitBoundary(candidateBoundary, interval, total);

        session.lastClampedBoundary = clampedBoundary;
        return clampedBoundary - beforeSize;
    }

    /**
     * Invoked when a splitter's DragListener fires dragStop. Converts the
     * clamped current boundary into relative sizes (preserving the pair's
     * percentage total), resets the splitter's DOM offset and applies the new
     * sizes on the next animation frame.
     * @internal
     */
    private onSplitterDragStop(splitter: Splitter) {
        const session = this._dragSession;

        // Always reset the indicator, even if the session was lost (e.g. the
        // drag listener was cancelled).
        splitter.element.style.top = numberToPixels(0);
        splitter.element.style.left = numberToPixels(0);
        this._splitterPosition = null;

        if (session !== null && session.splitter === splitter) {
            const items = this.getSplitItems(splitter);
            const sizeBefore = this.readItemMainSize(items.before);
            const sizeAfter = this.readItemMainSize(items.after);
            const totalPixel = sizeBefore + sizeAfter;

            // Re-clamp against the latest constraints in case a report or tab
            // switch landed immediately before pointer-up.
            const clampedOffset = this.computeClampedDragOffset(session, session.lastRawDelta);
            const clampedBoundary = sizeBefore + clampedOffset;
            const boundaryRatio = totalPixel > 0
                ? Math.max(0, Math.min(1, clampedBoundary / totalPixel))
                : 0.5;

            const totalRelativeSize = items.before.size + items.after.size;
            items.before.size = boundaryRatio * totalRelativeSize;
            items.after.size = (1 - boundaryRatio) * totalRelativeSize;

            this._dragSession = null;

            globalThis.requestAnimationFrame(() => this.updateSize(false));
        }
    }
}

/** @public */
export namespace RowOrColumn {
    /** @internal */
    export interface AbsoluteSizes {
        itemSizes: number[],
        additionalPixel: number,
        totalSize: number,
        crossAxisSize: number
    }

    /**
     * State of an active splitter gesture. The session keeps the drag-start
     * geometry as the reference frame while every move recomputes the feasible
     * interval from the current geometry and constraints.
     * @internal
     */
    export interface SplitterDragSession {
        splitter: Splitter;
        startBeforeSize: number;
        startAfterSize: number;
        lastRawDelta: number;
        lastClampedBoundary: number;
    }

    /** @internal */
    export function getElementDimensionSize(element: HTMLElement, dimension: WidthOrHeightPropertyName): number {
        if (dimension === 'width') {
            return getElementWidth(element);
        } else {
            return getElementHeight(element);
        }
    }

    /** @internal */
    export function setElementDimensionSize(element: HTMLElement, dimension: WidthOrHeightPropertyName, value: number): void {
        if (dimension === 'width') {
            return setElementWidth(element, value);
        } else {
            return setElementHeight(element, value);
        }
    }

    /** @internal */
    export function createElement(document: Document, isColumn: boolean): HTMLDivElement {
        const element = document.createElement('div');
        element.classList.add(DomConstants.ClassName.Item);
        if (isColumn) {
            element.classList.add(DomConstants.ClassName.Column);
        } else {
            element.classList.add(DomConstants.ClassName.Row);
        }
        return element;
    }
}
