/** @typedef {'single' | 'double'} SpreadMode */

/**
 * Width (in pixels) of the gutter between the two pages of a spread.
 * The two pages share the viewport width after this gutter is removed.
 */
export const SPREAD_GUTTER = 16;

/**
 * Build the ordered list of visible page groups.
 *
 * In single mode every page is its own group.
 *
 * In double mode page index 0 is a standalone cover, then pages are paired
 * as [1, 2], [3, 4], [5, 6], ... A leftover last page stays on its own.
 *
 * @param {number} numItems
 * @param {SpreadMode} mode
 * @returns {number[][]}
 */
export function buildSpreadGroups(numItems, mode) {
  if (numItems <= 0) {
    return [];
  }

  if (mode !== 'double') {
    return Array.from({ length: numItems }, (_, index) => [index]);
  }

  /** @type {number[][]} */
  const groups = [[0]];
  for (let index = 1; index < numItems; index += 2) {
    groups.push(index + 1 < numItems ? [index, index + 1] : [index]);
  }
  return groups;
}

/**
 * @param {number} pageIndex
 * @param {SpreadMode} mode
 * @returns {number}
 */
export function getGroupIndexForPage(pageIndex, mode) {
  if (mode !== 'double') {
    return pageIndex;
  }
  return pageIndex === 0 ? 0 : 1 + Math.floor((pageIndex - 1) / 2);
}

/**
 * @param {number[][]} groups
 * @param {number} groupIndex
 * @returns {number[]}
 */
export function getGroupPages(groups, groupIndex) {
  return groups[groupIndex] || [];
}

/**
 * Slot (position inside its group) of a page.
 *
 * @param {number[]} pages
 * @param {number} pageIndex
 * @returns {number}
 */
export function getPageSlot(pages, pageIndex) {
  const slot = pages.indexOf(pageIndex);
  return slot > -1 ? slot : 0;
}
