import {
  type JointAnchorFragment,
  type JointAnchorFragmentMeasurement,
  type JointAnchorOptions,
  type Derivable as CoreDerivable,
  JointAnchorController,
  jointAnchor as jointAnchorCore,
} from '@floating-ui/core';
import {rectToClientRect} from '@floating-ui/core';
import {getParentNode} from '@floating-ui/utils/dom';

import {getClippingRect} from './platform/getClippingRect';
import type {Middleware as DomMiddleware, VirtualElement} from './types';

/**
 * A real DOM source for a joint anchor fragment: an element (e.g. a
 * `<mark>` highlight), a `Range` (a native selection), a VirtualElement,
 * a plain rectangle, or an explicit descriptor.
 */
export type DomJointAnchorSource =
  | Element
  | Range
  | VirtualElement
  | {x: number; y: number; width: number; height: number}
  | DomJointAnchorDescriptor;

export interface DomJointAnchorDescriptor {
  /** Stable fragment id for tie stability (defaults to the source index). */
  id?: string | number | undefined;
  /** Element/Range/VirtualElement whose line rects and scroll ancestors are measured. */
  target?: Element | Range | VirtualElement | undefined;
  /** Explicit line boxes (overrides measurement of `target`). */
  rects?:
    | Array<{x: number; y: number; width: number; height: number}>
    | undefined;
  /** Explicit clip rect (overrides the scroll-ancestor intersection). */
  clipRect?: {x: number; y: number; width: number; height: number} | undefined;
  /** Element whose scroll/clipping ancestors define the clip. */
  clipElement?: Element | undefined;
  /** Opaque payload carried through to the fragment. */
  source?: unknown;
}

type RectLike = {
  x?: number;
  y?: number;
  left?: number;
  top?: number;
  width: number;
  height: number;
};

function toRect(rect: RectLike): {
  x: number;
  y: number;
  width: number;
  height: number;
} {
  return {
    x: rect.x ?? rect.left ?? 0,
    y: rect.y ?? rect.top ?? 0,
    width: rect.width,
    height: rect.height,
  };
}

function isDescriptor(value: unknown): value is DomJointAnchorDescriptor {
  return (
    typeof value === 'object' &&
    value !== null &&
    ('target' in value ||
      'rects' in value ||
      'clipRect' in value ||
      'clipElement' in value)
  );
}

/** Resolve the element whose scroll ancestors clip a Range/Element source. */
function getClipElement(
  source: Element | Range | VirtualElement,
): Element | undefined {
  if (typeof Element !== 'undefined' && source instanceof Element) {
    return source;
  }
  if (typeof Range !== 'undefined' && source instanceof Range) {
    const node = source.startContainer;
    if (node && node.nodeType === Node.ELEMENT_NODE) {
      return node as Element;
    }
    return getParentNode(node) as Element | undefined;
  }
  const context = (source as VirtualElement).contextElement;
  return context instanceof Element ? context : undefined;
}

/**
 * Measure a single DOM source into line boxes plus the intersection of its
 * actual scroll/clipping ancestors (and the viewport root).
 */
export function measureDomJointAnchorSource(
  source: DomJointAnchorSource,
  strategy: 'absolute' | 'fixed' = 'absolute',
): JointAnchorFragmentMeasurement {
  // Explicit descriptor.
  if (isDescriptor(source)) {
    const target = source.target;
    const rects = source.rects
      ? source.rects.map(toRect)
      : target
        ? measureDomJointAnchorSource(target, strategy).rects
        : undefined;
    const clipRect =
      source.clipRect ??
      (source.clipElement
        ? measureClipForElement(source.clipElement, strategy)
        : target
          ? measureDomJointAnchorSource(target, strategy).clipRect
          : undefined);
    return {
      id: source.id,
      rects,
      rect: rects && rects.length > 0 ? unionRect(rects) : undefined,
      clipRect,
    };
  }

  // Plain rectangle shorthand (a measured ClientRect-like object, not a
  // Element/Range/VirtualElement which exposes measurement methods).
  const rectLike = source as RectLike & {
    getBoundingClientRect?: unknown;
  };
  if (
    typeof rectLike.width === 'number' &&
    typeof rectLike.height === 'number' &&
    typeof rectLike.getBoundingClientRect !== 'function' &&
    !('nodeType' in source)
  ) {
    const rect = toRect(rectLike);
    return {rects: [rect], rect};
  }

  const measurable = source as Element | Range | VirtualElement;
  let lineRects: Array<{x: number; y: number; width: number; height: number}> =
    [];

  if (typeof measurable.getClientRects === 'function') {
    lineRects = Array.from(measurable.getClientRects() as ArrayLike<RectLike>)
      .map(toRect)
      .filter((rect) => rect.width > 0 || rect.height > 0);
  }

  if (
    lineRects.length === 0 &&
    typeof measurable.getBoundingClientRect === 'function'
  ) {
    const box = toRect(measurable.getBoundingClientRect());
    if (box.width > 0 || box.height > 0) {
      lineRects = [box];
    }
  }

  const clipElement = getClipElement(measurable);
  const clipRect = clipElement
    ? measureClipForElement(clipElement, strategy)
    : undefined;

  return {
    rects: lineRects.length > 0 ? lineRects : undefined,
    rect: lineRects.length > 0 ? unionRect(lineRects) : undefined,
    clipRect,
  };
}

function unionRect(
  rects: Array<{x: number; y: number; width: number; height: number}>,
) {
  let left = rects[0].x;
  let top = rects[0].y;
  let right = rects[0].x + rects[0].width;
  let bottom = rects[0].y + rects[0].height;
  for (const rect of rects.slice(1)) {
    left = Math.min(left, rect.x);
    top = Math.min(top, rect.y);
    right = Math.max(right, rect.x + rect.width);
    bottom = Math.max(bottom, rect.y + rect.height);
  }
  return {x: left, y: top, width: right - left, height: bottom - top};
}

function measureClipForElement(
  element: Element,
  strategy: 'absolute' | 'fixed',
): {x: number; y: number; width: number; height: number} {
  // The standalone clipping rect helper only needs a per-call ancestor cache.
  const rect = getClippingRect.call({_c: new Map()} as any, {
    element,
    boundary: 'clippingAncestors',
    rootBoundary: 'viewport',
    strategy,
  });
  return {x: rect.x, y: rect.y, width: rect.width, height: rect.height};
}

/** Stable id for a real DOM source: explicit data attribute / element id. */
function getDomSourceId(
  source: DomJointAnchorSource,
): string | number | undefined {
  if (source instanceof Element) {
    return (
      source.getAttribute('data-fragment-id') ??
      source.getAttribute('data-anchor-id') ??
      (source.id || undefined)
    );
  }
  if (isDescriptor(source) && source.target instanceof Element) {
    return (
      source.target.getAttribute('data-fragment-id') ??
      source.target.getAttribute('data-anchor-id') ??
      (source.target.id || undefined)
    );
  }
  return undefined;
}

/**
 * Turn real Elements/Ranges (or descriptors) into core joint anchor
 * fragments. Each fragment re-measures its DOM source on every positioning
 * run (so scrolling updates geometry), while the initial static rects keep
 * the controller's virtual reference well-defined before the first compute.
 */
export function createDomJointAnchorFragments(
  sources: Array<DomJointAnchorSource>,
  options: {strategy?: 'absolute' | 'fixed'} = {},
): Array<JointAnchorFragment> {
  const strategy = options.strategy ?? 'absolute';
  return sources.map((source, index) => {
    const initial = measureDomJointAnchorSource(source, strategy);
    const explicitId = isDescriptor(source) ? source.id : undefined;
    return {
      id: explicitId ?? getDomSourceId(source) ?? index,
      rect: initial.rect,
      rects: initial.rects,
      clipRect: initial.clipRect,
      source,
      measure: () => measureDomJointAnchorSource(source, strategy),
    } satisfies JointAnchorFragment;
  });
}

/**
 * DOM-flavoured `jointAnchor` middleware. The core middleware is platform
 * agnostic; this re-export keeps the DOM package's middleware types uniform
 * and allows the DOM fragment builder to be used with the default DOM platform.
 */
export const jointAnchor: (
  options?: JointAnchorOptions | CoreDerivable<JointAnchorOptions>,
) => DomMiddleware = jointAnchorCore as unknown as (
  options?: JointAnchorOptions | CoreDerivable<JointAnchorOptions>,
) => DomMiddleware;

export {JointAnchorController};
export type {
  JointAnchorCandidate,
  JointAnchorCandidateScore,
  JointAnchorFragment,
  JointAnchorFragmentInput,
  JointAnchorFragmentMeasurement,
  JointAnchorHiddenFragment,
  JointAnchorMiddlewareData,
  JointAnchorOptions,
  JointAnchorPlacementScore,
  JointAnchorRect,
  JointAnchorSelectOptions,
  JointAnchorSelection,
} from '@floating-ui/core';
export {rectToClientRect};
