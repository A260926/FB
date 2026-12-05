import tippy from '..';
import {div, getOwnerDocument} from '../dom-utils';
import {
  CreateSingleton,
  Plugin,
  CreateSingletonProps,
  ReferenceElement,
  CreateSingletonInstance,
  Instance,
  Props,
} from '../types';
import {normalizeToArray, removeProperties} from '../utils';
import {errorWhen} from '../validation';
import {applyStyles, Modifier} from '@popperjs/core';

// The default `applyStyles` modifier has a cleanup function that gets called
// every time the popper is destroyed (i.e. a new target), removing the styles
// and causing transitions to break for singletons when the console is open, but
// most notably for non-transform styles being used, `gpuAcceleration: false`.
const applyStylesModifier: Modifier<'applyStyles', Record<string, unknown>> = {
  ...applyStyles,
  effect({state}) {
    const initialStyles = {
      popper: {
        position: state.options.strategy,
        left: '0',
        top: '0',
        margin: '0',
      },
      arrow: {
        position: 'absolute',
      },
      reference: {},
    };

    Object.assign(state.elements.popper.style, initialStyles.popper);
    state.styles = initialStyles;

    if (state.elements.arrow) {
      Object.assign(state.elements.arrow.style, initialStyles.arrow);
    }

    // intentionally return no cleanup function
    // return () => { ... }
  },
};

interface PendingRequest {
  instance: Instance;
  target: Element;
}

// Events that can ask the singleton to switch to another source instance.
const TRIGGER_EVENT_TYPES = ['mouseenter', 'focus', 'focusin', 'click'];

// Events that can hide (or start hiding) the shared tippy.
const HIDE_EVENT_TYPES = [
  'mouseleave',
  'blur',
  'focusout',
  'mousemove',
  'mousedown',
  'touchstart',
  'touchmove',
  'touchend',
];

const createSingleton: CreateSingleton = (
  tippyInstances,
  optionalProps = {}
) => {
  /* istanbul ignore else */
  if (__DEV__) {
    errorWhen(
      !Array.isArray(tippyInstances),
      [
        'The first argument passed to createSingleton() must be an array of',
        'tippy instances. The passed value was',
        String(tippyInstances),
      ].join(' ')
    );
  }

  let individualInstances = tippyInstances;
  let references: Array<ReferenceElement> = [];
  let triggerTargets: Array<Element> = [];
  let currentTarget: Element | null;
  let overrides = optionalProps.overrides;
  let interceptSetPropsCleanups: Array<() => void> = [];
  let shownOnCreate = false;

  // `retainFocus` state machine. Once focus enters the popper, the displayed
  // source instance occupies the shared tippy. Every switch request received
  // while it is occupied is deferred until focus leaves the popper, so edits
  // in progress are never replaced or hidden.
  let retainFocus = !!optionalProps.retainFocus;
  let isOccupied = false;
  let pendingRequest: PendingRequest | null = null;
  let focusCheckScheduled = false;
  let isDestroyed = false;

  // Assigned once the singleton instance has been created.
  let originalHide: () => void = (): void => {};

  // Remembered across `setInstances()` calls so member state can be restored.
  const previousEnabledStates: WeakMap<Instance, boolean> = new WeakMap();
  const lastTriggerElements: WeakMap<Instance, Element> = new WeakMap();

  function setTriggerTargets(): void {
    triggerTargets = individualInstances
      .map((instance) =>
        normalizeToArray(instance.props.triggerTarget || instance.reference)
      )
      .reduce((acc, item) => acc.concat(item), []);
  }

  function setReferences(): void {
    references = individualInstances.map((instance) => instance.reference);
  }

  function enableInstances(isEnabled: boolean): void {
    individualInstances.forEach((instance) => {
      if (isEnabled) {
        instance.enable();
      } else {
        instance.disable();
      }
    });
  }

  // Wraps member instances while the singleton owns them: restores the
  // instance's previous enabled state and wrapped methods on cleanup.
  function interceptSetProps(singleton: Instance): Array<() => void> {
    return individualInstances.map((instance) => {
      const originalSetProps = instance.setProps;
      const originalDestroy = instance.destroy;

      instance.setProps = (props): void => {
        originalSetProps(props);

        if (instance.reference === currentTarget) {
          singleton.setProps(props);
        }
      };

      instance.destroy = (): void => {
        originalDestroy();
        handleMemberDestroyed(instance, singleton);
      };

      return (): void => {
        instance.setProps = originalSetProps;
        instance.destroy = originalDestroy;

        if (previousEnabledStates.get(instance)) {
          instance.enable();
        } else {
          instance.disable();
        }

        previousEnabledStates.delete(instance);
        lastTriggerElements.delete(instance);
      };
    });
  }

  // Memorizes the natural enabled state of members before the singleton
  // disables them, so releasing them later restores exactly that state.
  function rememberEnabledStates(instances: Instance[]): void {
    instances.forEach((instance) => {
      if (!previousEnabledStates.has(instance)) {
        previousEnabledStates.set(instance, instance.state.isEnabled);
      }
    });
  }

  function getInstanceIndex(instance: Instance): number {
    return individualInstances.indexOf(instance);
  }

  function getTriggerNodes(instance: Instance): Element[] {
    return normalizeToArray(
      instance.props.triggerTarget || instance.reference
    ) as Element[];
  }

  // Maps any trigger element (a `triggerTarget` or the reference itself) back
  // to the source instance that owns it.
  function getInstanceForTarget(target: Element): Instance | null {
    for (let i = 0; i < individualInstances.length; i++) {
      const instance = individualInstances[i];

      if (getTriggerNodes(instance).indexOf(target) >= 0) {
        return instance;
      }
    }

    return null;
  }

  // The element representing a programmatic request: the last element that
  // actually triggered the instance, or the first configured trigger target,
  // falling back to its reference.
  function getRequestTarget(instance: Instance): Element {
    return (
      lastTriggerElements.get(instance) ||
      getTriggerNodes(instance)[0] ||
      instance.reference
    );
  }

  function isTargetStillValid(instance: Instance, target: Element): boolean {
    if (getInstanceIndex(instance) < 0 || instance.state.isDestroyed) {
      return false;
    }

    if (!target.isConnected) {
      return false;
    }

    return getTriggerNodes(instance).indexOf(target) >= 0;
  }

  function isTriggerTarget(node: Node | null): boolean {
    return !!node && triggerTargets.indexOf(node as Element) >= 0;
  }

  // Only the events the underlying instance actually listens for need to be
  // intercepted; everything else is left untouched for other document users.
  function shouldInterceptEvent(
    singleton: Instance,
    eventType: string
  ): boolean {
    const {trigger} = singleton.props;

    switch (eventType) {
      case 'mouseenter':
      case 'mouseleave':
      case 'mousemove':
        return trigger.indexOf('mouseenter') >= 0;
      case 'focus':
      case 'blur':
        return trigger.indexOf('focus') >= 0;
      case 'focusin':
      case 'focusout':
        return trigger.indexOf('focusin') >= 0;
      case 'click':
        return trigger.indexOf('click') >= 0;
      case 'mousedown':
      case 'touchstart':
      case 'touchmove':
      case 'touchend':
        return true;
      default:
        return false;
    }
  }

  // have to pass singleton, as it maybe undefined on first call
  function prepareInstance(
    singleton: Instance,
    target: ReferenceElement
  ): void {
    const instance = getInstanceForTarget(target);

    // bail-out for unknown / removed elements
    if (!instance || instance.state.isDestroyed) {
      return;
    }

    const index = getInstanceIndex(instance);

    // bail-out
    if (target === currentTarget) {
      return;
    }

    currentTarget = target;

    const overrideProps: Partial<Props> = (overrides || [])
      .concat('content')
      .reduce((acc, prop) => {
        (acc as any)[prop] = individualInstances[index].props[prop];
        return acc;
      }, {});

    singleton.setProps({
      ...overrideProps,
      getReferenceClientRect:
        typeof overrideProps.getReferenceClientRect === 'function'
          ? overrideProps.getReferenceClientRect
          : (): ClientRect => references[index]?.getBoundingClientRect(),
    });

    syncAria(singleton);
  }

  function clearPendingRequest(): void {
    pendingRequest = null;
  }

  // Records the last valid switch request without touching the displayed
  // content while the popper is occupied.
  function recordPendingRequest(instance: Instance, target: Element): void {
    if (isTargetStillValid(instance, target) && target !== currentTarget) {
      pendingRequest = {instance, target};
    }
  }

  // Switches to a deferred request, reading the source instance's latest props
  // and position reference rather than a stale snapshot.
  function applyPendingRequest(singleton: Instance): void {
    const request = pendingRequest;
    pendingRequest = null;

    if (!request || isDestroyed) {
      return;
    }

    const {instance, target} = request;

    if (!isTargetStillValid(instance, target)) {
      return;
    }

    prepareInstance(singleton, target as ReferenceElement);
  }

  function releaseOccupation(singleton: Instance): void {
    isOccupied = false;

    if (pendingRequest) {
      if (isTargetStillValid(pendingRequest.instance, pendingRequest.target)) {
        applyPendingRequest(singleton);
      } else {
        clearPendingRequest();
      }
    }
  }

  function scheduleFocusCheck(singleton: Instance): void {
    if (focusCheckScheduled) {
      return;
    }

    focusCheckScheduled = true;

    Promise.resolve().then(() => {
      focusCheckScheduled = false;

      if (isDestroyed || !isOccupied) {
        return;
      }

      const doc = singleton.popper.ownerDocument;
      const activeElement = doc.activeElement;

      // Focus moved between the popper's inputs (or briefly left and returned
      // within the same checkpoint): keep holding the occupation.
      if (activeElement && singleton.popper.contains(activeElement)) {
        return;
      }

      releaseOccupation(singleton);
    });
  }

  // ---------------------------------------------------------------------------
  // Manual ARIA management (only used with `retainFocus`): the built-in ARIA
  // logic cannot express that only the actual trigger of the current source
  // owns the shared popper, while alias triggers and other members stay silent.
  // ---------------------------------------------------------------------------
  let ariaExpandedEnabled = false;
  let ariaContentAttr: 'aria-describedby' | 'aria-labelledby' | null = null;
  // The ARIA config the singleton had before the retainFocus takeover, so it
  // can be restored when the option is turned off again.
  let originalAria: Props['aria'] | null = null;

  function syncAria(singleton: Instance): void {
    if (!retainFocus) {
      return;
    }

    triggerTargets.forEach((node) => {
      if (ariaExpandedEnabled) {
        node.setAttribute(
          'aria-expanded',
          node === currentTarget && singleton.state.isVisible ? 'true' : 'false'
        );
      }

      if (ariaContentAttr) {
        const id = singleton.popper.id;

        if (node === currentTarget && singleton.state.isVisible) {
          node.setAttribute(ariaContentAttr, id);
        } else {
          node.removeAttribute(ariaContentAttr);
        }
      }
    });
  }

  function clearAria(): void {
    triggerTargets.forEach((node) => {
      node.removeAttribute('aria-expanded');
      if (ariaContentAttr) {
        node.removeAttribute(ariaContentAttr);
      }
    });
  }

  // Switches the built-in ARIA handling off and derives the manual management
  // settings from the currently resolved ARIA props.
  function takeOverAria(singleton: Instance): void {
    if (originalAria) {
      return;
    }

    originalAria = {...singleton.props.aria};
    ariaExpandedEnabled = !!singleton.props.aria.expanded;
    ariaContentAttr = singleton.props.aria.content
      ? (`aria-${singleton.props.aria.content}` as
          | 'aria-describedby'
          | 'aria-labelledby')
      : null;

    singleton.setProps({
      aria: {content: null, expanded: false},
    });
  }

  // Hands ARIA handling back to the built-in logic and clears manual attrs.
  function restoreAria(singleton: Instance): void {
    clearAria();

    if (originalAria) {
      singleton.setProps({aria: originalAria});
      originalAria = null;
    }

    ariaExpandedEnabled = false;
    ariaContentAttr = null;
  }

  function forceEndDisplay(singleton: Instance, hide: () => void): void {
    // The current source instance disappeared: bypass a vetoing `onHide`, the
    // shared popper must not stay bound to a destroyed/removed source.
    const previousOnHide = singleton.props.onHide;
    singleton.props.onHide = (): void => {};
    hide();
    singleton.props.onHide = previousOnHide;

    isOccupied = false;
    clearPendingRequest();
    currentTarget = null;
    syncAria(singleton);
  }

  function handleMemberDestroyed(
    instance: Instance,
    singleton: Instance
  ): void {
    if (pendingRequest && pendingRequest.instance === instance) {
      clearPendingRequest();
    }

    const currentInstance = currentTarget
      ? getInstanceForTarget(currentTarget)
      : null;

    if (currentInstance === instance && singleton.state.isVisible) {
      singleton.clearDelayTimeouts();
      forceEndDisplay(singleton, originalHide);
    }
  }

  // Remember each member's enabled state before the first takeover disables
  // it, so the exact state can be restored on release.
  rememberEnabledStates(tippyInstances);

  enableInstances(false);
  setReferences();
  setTriggerTargets();

  const plugin: Plugin = {
    fn() {
      return {
        onHidden(): void {
          currentTarget = null;
        },
        onMount(instance): void {
          if (retainFocus) {
            syncAria(instance);
          }
        },
        onClickOutside(instance): void {
          if (instance.props.showOnCreate && !shownOnCreate) {
            shownOnCreate = true;
            currentTarget = null;
          }
        },
        onShow(instance): void {
          if (instance.props.showOnCreate && !shownOnCreate) {
            shownOnCreate = true;
            prepareInstance(instance, references[0]);
          }
        },
        onTrigger(instance, event): void {
          if (retainFocus && isOccupied) {
            // The document-level capture listener already recorded the request
            // and prevented the regular show/hide flow from running.
            return;
          }

          const target = event.currentTarget as Element;
          const sourceInstance = getInstanceForTarget(target);

          if (sourceInstance) {
            lastTriggerElements.set(sourceInstance, target);
            prepareInstance(instance, target as ReferenceElement);
          }
        },
      };
    },
  };

  const singleton = tippy(div(), {
    ...removeProperties(optionalProps, ['overrides', 'retainFocus']),
    plugins: [plugin, ...(optionalProps.plugins || [])],
    triggerTarget: triggerTargets,
    popperOptions: {
      ...optionalProps.popperOptions,
      modifiers: [
        ...(optionalProps.popperOptions?.modifiers || []),
        applyStylesModifier,
      ],
    },
  }) as CreateSingletonInstance<CreateSingletonProps>;

  // Take over ARIA completely so the built-in logic does not fight the manual
  // ownership tracking.
  if (retainFocus) {
    takeOverAria(singleton);
  }

  // ---------------------------------------------------------------------------
  // Occupation listeners
  // ---------------------------------------------------------------------------
  const ownerDocument = getOwnerDocument(
    references[0] || singleton.popper
  ) as Document;

  function onPopperFocusIn(): void {
    if (singleton.state.isVisible || singleton.state.isMounted) {
      if (!isOccupied) {
        // Cancel any delayed hide scheduled just before focus moved in (e.g.
        // a pointer leave whose hide timer has not fired yet).
        singleton.clearDelayTimeouts();
      }

      isOccupied = true;
    }
  }

  function onPopperFocusOut(): void {
    if (isOccupied) {
      scheduleFocusCheck(singleton);
    }
  }

  // Registered in the capture phase on the document: capture reaches the
  // target before its own bubble-phase (and non-bubbling) listeners, so the
  // regular untrigger / click-outside / mousemove hide machinery never runs
  // while the popper is occupied.
  function onDocumentCaptureEvent(event: Event): void {
    if (
      !retainFocus ||
      !isOccupied ||
      isDestroyed ||
      !shouldInterceptEvent(singleton, event.type)
    ) {
      return;
    }

    const target = event.target as Node | null;

    // The interactive hide machinery listens for `mousemove` on the document,
    // so it is intercepted regardless of which node is under the cursor. When
    // the cursor is inside the popper its own handler bails anyway, so the
    // event keeps propagating for other document listeners.
    if (event.type === 'mousemove') {
      if (!(target && singleton.popper.contains(target))) {
        event.stopImmediatePropagation();
      }

      singleton.clearDelayTimeouts();
      return;
    }

    // Never intercept anything happening inside the popper itself: focus
    // moving between its inputs has to reach the popper listeners.
    if (target && singleton.popper.contains(target)) {
      return;
    }

    if (
      TRIGGER_EVENT_TYPES.indexOf(event.type) >= 0 &&
      isTriggerTarget(target)
    ) {
      const sourceInstance = getInstanceForTarget(target as Element);

      if (sourceInstance) {
        lastTriggerElements.set(sourceInstance, target as Element);
        recordPendingRequest(sourceInstance, target as Element);
      }

      event.stopImmediatePropagation();
      return;
    }

    if (
      event.type === 'mousedown' ||
      event.type === 'touchstart' ||
      event.type === 'touchmove' ||
      event.type === 'touchend'
    ) {
      // Pressing outside the popper while occupied must not trigger the
      // click-outside hide machinery. Presses inside the popper already bail
      // out of that machinery, so they keep propagating.
      if (!(target && singleton.popper.contains(target))) {
        event.stopImmediatePropagation();
      }

      return;
    }

    // Element-level untrigger listeners only exist on the trigger elements, so
    // events on unrelated nodes are left alone for other document users.
    if (!isTriggerTarget(target)) {
      return;
    }

    if (event.type === 'focusout') {
      event.stopImmediatePropagation();
      scheduleFocusCheck(singleton);
      return;
    }

    // mouseleave and blur on a trigger element must never hide the occupied
    // popper.
    event.stopImmediatePropagation();
  }

  let occupationListenersAttached = false;

  function addOccupationListeners(): void {
    if (occupationListenersAttached) {
      return;
    }

    occupationListenersAttached = true;
    singleton.popper.addEventListener('focusin', onPopperFocusIn);
    singleton.popper.addEventListener('focusout', onPopperFocusOut);

    TRIGGER_EVENT_TYPES.concat(HIDE_EVENT_TYPES).forEach((eventType) => {
      ownerDocument.addEventListener(eventType, onDocumentCaptureEvent, true);
    });
  }

  function removeOccupationListeners(): void {
    if (!occupationListenersAttached) {
      return;
    }

    occupationListenersAttached = false;
    singleton.popper.removeEventListener('focusin', onPopperFocusIn);
    singleton.popper.removeEventListener('focusout', onPopperFocusOut);

    TRIGGER_EVENT_TYPES.concat(HIDE_EVENT_TYPES).forEach((eventType) => {
      ownerDocument.removeEventListener(
        eventType,
        onDocumentCaptureEvent,
        true
      );
    });
  }

  if (retainFocus) {
    addOccupationListeners();
  }

  const originalShow = singleton.show;
  originalHide = singleton.hide;

  singleton.show = (target?: ReferenceElement | Instance | number): void => {
    originalShow();

    // first time, showOnCreate or programmatic call with no params
    // default to showing first instance
    if (!currentTarget && target == null) {
      const firstInstance = individualInstances[0];

      if (!firstInstance) {
        return;
      }

      const firstTarget = getRequestTarget(firstInstance);

      if (retainFocus && isOccupied) {
        recordPendingRequest(firstInstance, firstTarget);
        return;
      }

      return prepareInstance(singleton, firstTarget as ReferenceElement);
    }

    // triggered from event (do nothing as prepareInstance already called by onTrigger)
    // programmatic call with no params when already visible (do nothing again)
    if (currentTarget && target == null) {
      return;
    }

    // target is index of instance. Resolve the instance at call time: later
    // reordering must not make the request point at a different member.
    if (typeof target === 'number') {
      const instance = individualInstances[target];

      if (!instance) {
        return;
      }

      const nextTarget = getRequestTarget(instance);

      if (retainFocus && isOccupied) {
        recordPendingRequest(instance, nextTarget);
        return;
      }

      return prepareInstance(singleton, nextTarget as ReferenceElement);
    }

    // target is a child tippy instance
    const instanceIndex = getInstanceIndex(target as Instance);

    if (instanceIndex >= 0) {
      const instance = individualInstances[instanceIndex];
      const nextTarget = getRequestTarget(instance);

      if (retainFocus && isOccupied) {
        recordPendingRequest(instance, nextTarget);
        return;
      }

      return prepareInstance(singleton, nextTarget as ReferenceElement);
    }

    // target is a trigger element (triggerTarget or reference)
    const sourceInstance = getInstanceForTarget(target as Element);

    if (sourceInstance) {
      if (retainFocus && isOccupied) {
        recordPendingRequest(sourceInstance, target as Element);
        return;
      }

      return prepareInstance(singleton, target as ReferenceElement);
    }
  };

  singleton.showNext = (): void => {
    if (!currentTarget) {
      return singleton.show(0);
    }

    const currentInstance = getInstanceForTarget(currentTarget);

    if (!currentInstance) {
      return singleton.show(0);
    }

    // Adjacency is computed from the member's position in the latest array.
    const index = getInstanceIndex(currentInstance);
    const nextIndex = (index + 1) % individualInstances.length;
    const nextInstance = individualInstances[nextIndex];

    if (!nextInstance) {
      return;
    }

    const nextTarget = getRequestTarget(nextInstance);

    if (retainFocus && isOccupied) {
      recordPendingRequest(nextInstance, nextTarget);
      return;
    }

    singleton.show(nextInstance);
  };

  singleton.showPrevious = (): void => {
    const last = individualInstances.length - 1;

    if (!currentTarget) {
      return singleton.show(last);
    }

    const currentInstance = getInstanceForTarget(currentTarget);

    if (!currentInstance) {
      return singleton.show(last);
    }

    const index = getInstanceIndex(currentInstance);
    const prevIndex =
      (index - 1 + individualInstances.length) % individualInstances.length;
    const prevInstance = individualInstances[prevIndex];

    if (!prevInstance) {
      return;
    }

    const prevTarget = getRequestTarget(prevInstance);

    if (retainFocus && isOccupied) {
      recordPendingRequest(prevInstance, prevTarget);
      return;
    }

    singleton.show(prevInstance);
  };

  singleton.hide = (): void => {
    const wasVisible = singleton.state.isVisible;

    originalHide();

    // The occupation and pending request are only released once the hide
    // actually succeeded; a rejected `onHide` keeps everything intact.
    if (wasVisible && !singleton.state.isVisible) {
      isOccupied = false;
      clearPendingRequest();
      singleton.clearDelayTimeouts();
      syncAria(singleton);
    }
  };

  const originalSetProps = singleton.setProps;

  singleton.setProps = (props): void => {
    if (props.overrides) {
      overrides = props.overrides;
    }

    const nextRetainFocus =
      props.retainFocus === undefined ? retainFocus : !!props.retainFocus;
    const retainFocusChanged = nextRetainFocus !== retainFocus;

    retainFocus = nextRetainFocus;

    if (retainFocusChanged && !retainFocus) {
      isOccupied = false;
      clearPendingRequest();
      removeOccupationListeners();
      restoreAria(singleton);
      originalSetProps(removeProperties(props, ['retainFocus']));
      return;
    }

    if (retainFocus) {
      if (retainFocusChanged) {
        addOccupationListeners();
        takeOverAria(singleton);
      }

      if (props.aria) {
        const nextExpanded =
          props.aria.expanded === undefined
            ? ariaExpandedEnabled
            : !!props.aria.expanded;

        // Expanded management was turned off: remove attributes that the
        // manual management had set previously.
        if (ariaExpandedEnabled && !nextExpanded) {
          triggerTargets.forEach((node) =>
            node.removeAttribute('aria-expanded')
          );
        }

        ariaExpandedEnabled = nextExpanded;

        ariaContentAttr = props.aria.content
          ? (`aria-${props.aria.content}` as
              | 'aria-describedby'
              | 'aria-labelledby')
          : null;
      }

      // ARIA is managed manually so ownership follows the active trigger.
      originalSetProps({
        ...removeProperties(props, ['retainFocus']),
        ...(props.aria ? {aria: {content: null, expanded: false}} : {}),
      });

      syncAria(singleton);
      return;
    }

    originalSetProps(removeProperties(props, ['retainFocus']));
  };

  singleton.setInstances = (nextInstances): void => {
    const currentInstance = currentTarget
      ? getInstanceForTarget(currentTarget)
      : null;
    const currentStillPresent =
      !!currentInstance && nextInstances.indexOf(currentInstance) >= 0;
    const pendingInstance = pendingRequest?.instance;
    const pendingStillPresent =
      !!pendingInstance && nextInstances.indexOf(pendingInstance) >= 0;

    // A pending request whose member left the collection is dropped rather than
    // being confused with the member that took its array position.
    if (pendingRequest && !pendingStillPresent) {
      clearPendingRequest();
    }

    const previousTriggerTargets = triggerTargets;

    // New members must have their natural enabled state captured before the
    // takeover disables them.
    rememberEnabledStates(nextInstances);

    enableInstances(true);
    interceptSetPropsCleanups.forEach((fn) => fn());

    individualInstances = nextInstances;

    enableInstances(false);
    setReferences();
    setTriggerTargets();
    interceptSetPropsCleanups = interceptSetProps(singleton);

    singleton.setProps({triggerTarget: triggerTargets});

    // Clean ARIA ownership from trigger elements that left the collection.
    if (retainFocus) {
      previousTriggerTargets.forEach((node) => {
        if (triggerTargets.indexOf(node) < 0) {
          node.removeAttribute('aria-expanded');
          if (ariaContentAttr) {
            node.removeAttribute(ariaContentAttr);
          }
        }
      });
    }

    // The displayed source instance left the collection: end the shared display
    // immediately even if `onHide` would normally reject it.
    if (singleton.state.isVisible && currentInstance && !currentStillPresent) {
      singleton.clearDelayTimeouts();
      forceEndDisplay(singleton, originalHide);
    } else if (
      pendingRequest &&
      pendingStillPresent &&
      !isTargetStillValid(pendingRequest.instance, pendingRequest.target)
    ) {
      clearPendingRequest();
    } else if (retainFocus) {
      syncAria(singleton);
    }
  };

  const originalDestroy = singleton.destroy;

  singleton.destroy = (): void => {
    if (isDestroyed) {
      return;
    }

    isDestroyed = true;
    isOccupied = false;
    clearPendingRequest();
    singleton.clearDelayTimeouts();
    removeOccupationListeners();
    clearAria();
    interceptSetPropsCleanups.forEach((fn) => fn());

    originalDestroy();
  };

  interceptSetPropsCleanups = interceptSetProps(singleton);

  return singleton;
};

export default createSingleton;
