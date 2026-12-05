import type { ComponentType, CSSProperties, LegacyRef, ReactNode } from "react";

export type ViewportComponentAttributes = Omit<
  React.HTMLAttributes<HTMLDivElement>,
  "children" | "onScroll" | "onScrollEnd" | "onResize"
>;

export interface CustomContainerComponentProps {
  style: CSSProperties;
  children: ReactNode;
  /**
   * only available after React 19
   */
  ref?: LegacyRef<any>;
}

export type CustomContainerComponent =
  ComponentType<CustomContainerComponentProps>;

/**
 * Props of customized item component for {@link Virtualizer} or {@link WindowVirtualizer}.
 */
export interface CustomItemComponentProps {
  style: CSSProperties;
  index: number;
  children: ReactNode;
  /**
   * only available after React 19
   */
  ref?: LegacyRef<any>;
}

export type CustomItemComponent = ComponentType<CustomItemComponentProps>;

/**
 * Options for the logical Tab navigation across the rows of {@link Virtualizer} or {@link VList}.
 */
export interface TabNavigationOptions {
  /**
   * Return `false` to exclude the row at the given index from Tab navigation.
   *
   * A disabled row is skipped, and the navigation continues to the next (or previous) enabled row in the logical order.
   * @defaultValue `() => true`
   */
  isRowEnabled?: (index: number) => boolean;
}

/**
 * Configuration of the logical Tab navigation. `true` enables it with the default options.
 */
export type TabNavigationConfig = boolean | TabNavigationOptions;
