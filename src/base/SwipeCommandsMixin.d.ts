// Elix is a JavaScript project, but we define TypeScript declarations so we can
// confirm our code is type safe, and to support TypeScript users.

/// <reference path="../core/shared.d.ts"/>

/**
 * Detail object carried by the `swipecommandrequest` event dispatched by
 * SwipeCommandsMixin when `asyncCommands` is enabled.
 */
export interface SwipeCommandRequestDetail {
  /** The original list item that was swiped. */
  item: ListItemElement;
  /** The swipe direction that reached the commit condition. */
  direction: "left" | "right";
  /** Aborted when the operation is invalidated (item removed or transferred,
   * or the host disconnected). */
  signal: AbortSignal;
  /** Register a confirmation promise. Only callable synchronously while the
   * event is being dispatched; later calls throw an `InvalidStateError`. */
  waitUntil(promise: Promise<unknown>): void;
}

/**
 * The `swipecommandrequest` event. It bubbles, crosses Shadow DOM boundaries
 * (`composed`), and is cancelable.
 */
export type SwipeCommandRequestEvent = CustomEvent<SwipeCommandRequestDetail>;

declare const SwipeCommandsMixin: StateMixin<
  {},
  {},
  {
    /**
     * Whether swipe commands require asynchronous confirmation via the
     * `swipecommandrequest` event. Defaults to false (original synchronous
     * behavior). Reflected to the `async-commands` boolean attribute.
     */
    asyncCommands: boolean;
    /**
     * True while an asynchronous swipe command is waiting for the promises
     * registered through `swipecommandrequest`'s `waitUntil`. Read-only.
     */
    readonly swipePending: boolean;
  },
  {
    asyncCommands: boolean;
    swipeLeftFollowsThrough: boolean;
    swipeLeftRemovesItem: boolean;
    swipeLeftWillCommit: boolean;
    swipePending: boolean;
    swipePendingDirection: "left" | "right" | null;
    swipePendingFraction: number | null;
    swipeRightFollowsThrough: boolean;
    swipeRightRemovesItem: boolean;
    swipeRightWillCommit: boolean;
  }
>;

export default SwipeCommandsMixin;
