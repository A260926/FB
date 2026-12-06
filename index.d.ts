type FocusableElement = HTMLElement | SVGElement;

export type CheckOptions = {
  displayCheck?:
    'full' | 'full-native' | 'legacy-full' | 'non-zero-area' | 'none';
  getShadowRoot?:
    boolean | ((node: FocusableElement) => ShadowRoot | boolean | undefined);
};

export type TabbableOptions = {
  includeContainer?: boolean;
};

export type NavigationRootCollectHandler = (
  root: Node,
  kind: 'container' | 'shadow' | 'shadow-light' | 'slot',
  collectionCount: number
) => void;

export type TabbableNavigationIndexOptions = TabbableOptions &
  CheckOptions & {
    /**
     * When true, `next()`/`previous()` wrap around at the ends of the index.
     * Defaults to false (navigation returns `null` at the boundary).
     */
    wrap?: boolean;
    /**
     * Telemetry hook invoked after each per-root candidate collection with
     * the collection root node, its unit kind and the running collection
     * count for that root.
     */
    onRootCollect?: NavigationRootCollectHandler;
  };

export declare class TabbableNavigationIndex {
  constructor(container: Element, options?: TabbableNavigationIndexOptions);

  /** The current ordered tabbable nodes (same order as `tabbable()`). */
  readonly items: FocusableElement[];

  /** The node the cursor most recently returned, or `null`. */
  readonly current: FocusableElement | null;

  /** The cursor position in the latest ordering (`-1` before first navigation). */
  readonly currentIndex: number;

  /** Per-root candidate collection counts keyed by collection root node. */
  readonly collectionCounts: Map<Node, number>;

  /** The current ordered tabbable nodes. */
  getItems(): FocusableElement[];

  /** Per-root candidate collection counts. */
  getCollectionCounts(): Map<Node, number>;

  /**
   * Reconcile invalidated scopes and rebuild the ordered list. Returns the
   * index for chaining.
   */
  refresh(): this;

  /** Return the next tabbable node in Tab order and advance the cursor. */
  next(): FocusableElement | null;

  /** Return the previous tabbable node in Tab order and move the cursor. */
  previous(): FocusableElement | null;

  /** Release the MutationObserver, slotchange listeners and cached state. */
  dispose(): void;
}

/**
 * Create a lifecycle-aware navigation index whose `next()`/`previous()` walk
 * the real Tab order and which incrementally tracks DOM mutations.
 */
export declare function createTabbableIndex(
  container: Element,
  options?: TabbableNavigationIndexOptions
): TabbableNavigationIndex;

/** Alias for {@link createTabbableIndex}. */
export declare const createNavigationIndex: typeof createTabbableIndex;

/** Alias for {@link createTabbableIndex}. */
export declare const createTabbableNavigation: typeof createTabbableIndex;

/** Short alias for {@link createTabbableIndex}. */
export declare const createIndex: typeof createTabbableIndex;

/** Alias for the navigation index class. */
export declare const NavigationIndex: typeof TabbableNavigationIndex;

/** The primary `tabbable` query function with the navigation-index factory attached. */
export interface TabbableFunction {
  (
    container: Element,
    options?: TabbableOptions & CheckOptions
  ): FocusableElement[];

  /** Create a lifecycle-aware navigation index (see {@link createTabbableIndex}). */
  createIndex(
    container: Element,
    options?: TabbableNavigationIndexOptions
  ): TabbableNavigationIndex;

  /** Descriptive alias for `createIndex`. */
  createNavigationIndex(
    container: Element,
    options?: TabbableNavigationIndexOptions
  ): TabbableNavigationIndex;

  /** Descriptive alias for `createIndex`. */
  createTabbableIndex(
    container: Element,
    options?: TabbableNavigationIndexOptions
  ): TabbableNavigationIndex;

  /** The navigation index class. */
  TabbableNavigationIndex: typeof TabbableNavigationIndex;
}

export declare const tabbable: TabbableFunction;

export declare function focusable(
  container: Element,
  options?: TabbableOptions & CheckOptions
): FocusableElement[];

export declare function isTabbable(
  node: Element,
  options?: CheckOptions
): boolean;

export declare function isFocusable(
  node: Element,
  options?: CheckOptions
): boolean;

export declare function getTabIndex(node: Element): number;
