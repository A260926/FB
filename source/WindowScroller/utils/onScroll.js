// @flow

import {
  requestAnimationTimeout,
  cancelAnimationTimeout,
} from '../../utils/requestAnimationTimeout';
import type WindowScroller from '../WindowScroller.js';

/**
 * Each scroll host (window or an element) owns an independent subscription
 * group. A group has its own scroll listener and its own pending
 * "isScrolling" reset, so activity in one host can never extend another
 * host's quiet period.
 *
 * Keeping the state here (rather than in a single global list) is what makes
 * it possible for the same mounted WindowScroller to migrate between hosts
 * without inheriting a timer that was scheduled for its previous host.
 */
const scrollGroups = new Map();

let originalBodyPointerEvents = null;

function isWindowElement(element) {
  return typeof window !== 'undefined' && element === window;
}

function enablePointerEventsIfDisabled() {
  if (originalBodyPointerEvents != null) {
    if (typeof document !== 'undefined' && document.body) {
      document.body.style.pointerEvents = originalBodyPointerEvents;
    }

    originalBodyPointerEvents = null;
  }
}

function disablePointerEvents() {
  if (
    originalBodyPointerEvents == null &&
    typeof document !== 'undefined' &&
    document.body
  ) {
    originalBodyPointerEvents = document.body.style.pointerEvents;
    document.body.style.pointerEvents = 'none';
  }
}

function resetGroup(group) {
  const instances = group.instances.slice();
  instances.forEach(instance => {
    if (typeof instance.__resetIsScrolling === 'function') {
      instance.__resetIsScrolling(group.element);
    }
  });
}

function enableAfterDelayCallback(group) {
  group.disablePointerEventsTimeoutId = null;

  // If this group has been torn down (or replaced by a new group for the same
  // host) then its queued callback must be a no-op.
  if (scrollGroups.get(group.element) !== group) {
    return;
  }

  // Body pointer-events are only owned by the window subscription group.
  // A container group's timer must never restore (or extend) them.
  if (isWindowElement(group.element)) {
    enablePointerEventsIfDisabled();
  }

  resetGroup(group);
}

function enablePointerEventsAfterDelay(group) {
  if (group.disablePointerEventsTimeoutId) {
    cancelAnimationTimeout(group.disablePointerEventsTimeoutId);
  }

  let maximumTimeout = 0;
  group.instances.forEach(instance => {
    maximumTimeout = Math.max(
      maximumTimeout,
      instance.props.scrollingResetTimeInterval,
    );
  });

  group.disablePointerEventsTimeoutId = requestAnimationTimeout(() => {
    enableAfterDelayCallback(group);
  }, maximumTimeout);
}

function onScroll(group, event) {
  // Only a scroll that actually originated from this group's host may start
  // (or restart) this host's quiet period.
  if (isWindowElement(group.element)) {
    disablePointerEvents();
  }

  enablePointerEventsAfterDelay(group);

  const instances = group.instances.slice();
  instances.forEach(instance => {
    if (typeof instance.__handleWindowScrollEvent === 'function') {
      instance.__handleWindowScrollEvent(group.element);
    }
  });
}

function createGroup(element) {
  const group = {
    element,
    instances: [],
    disablePointerEventsTimeoutId: null,
    onScroll: event => onScroll(group, event),
  };

  scrollGroups.set(element, group);
  element.addEventListener('scroll', group.onScroll, false);

  return group;
}

export function registerScrollListener(
  component: WindowScroller,
  element: Element,
) {
  if (!element) {
    return;
  }

  let group = scrollGroups.get(element);
  if (!group) {
    group = createGroup(element);
  }

  if (group.instances.indexOf(component) === -1) {
    group.instances.push(component);
  }
}

export function unregisterScrollListener(
  component: WindowScroller,
  element: Element,
) {
  if (!element) {
    return;
  }

  const group = scrollGroups.get(element);
  if (!group) {
    return;
  }

  const index = group.instances.indexOf(component);
  if (index > -1) {
    group.instances.splice(index, 1);
  }

  if (group.instances.length === 0) {
    // Removing the last subscriber for this host tears down this host only.
    // Other hosts' listeners and pending resets are deliberately untouched.
    if (group.disablePointerEventsTimeoutId) {
      cancelAnimationTimeout(group.disablePointerEventsTimeoutId);
      group.disablePointerEventsTimeoutId = null;
    }

    if (isWindowElement(element)) {
      // Hand the page back immediately. A container subscription that still
      // exists must not keep body pointer-events disabled.
      enablePointerEventsIfDisabled();
    }

    element.removeEventListener('scroll', group.onScroll, false);
    scrollGroups.delete(element);
  }
}
