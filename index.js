import {
  tabbable,
  focusable,
  isFocusable,
  isTabbable,
  getTabIndex,
} from 'tabbable';

// A delayed return must not override a newer focus-trap interaction. Keep this
// per document so separate stacks share ownership while iframes remain independent.
const documentInteractions = new WeakMap();

// Pending activations may temporarily share an unisolated previous trap.
const pendingIsolation = new WeakMap();
const releasePendingIsolation = (activation) => {
  const previous = activation?.preexistingTrap;
  if (!previous) return;
  const count = pendingIsolation.get(previous);
  if (count === 1) pendingIsolation.delete(previous);
  else pendingIsolation.set(previous, count - 1);
  activation.preexistingTrap = undefined;
};

const activeFocusTraps = {
  // Returns the trap from the top of the stack.
  getActiveTrap(trapStack) {
    if (trapStack?.length > 0) {
      return trapStack[trapStack.length - 1];
    }
    return null;
  },

  // Pauses the currently active trap, then adds a new trap to the stack.
  activateTrap(trapStack, trap) {
    const activeTrap = activeFocusTraps.getActiveTrap(trapStack);

    if (trap !== activeTrap) {
      activeFocusTraps.pauseTrap(trapStack);
    }

    const trapIndex = trapStack.indexOf(trap);
    if (trapIndex === -1) {
      trapStack.push(trap);
    } else {
      // move this existing trap to the front of the queue
      trapStack.splice(trapIndex, 1);
      trapStack.push(trap);
    }
  },

  // Removes the trap from the top of the stack, then unpauses the next trap down.
  deactivateTrap(trapStack, trap) {
    const trapIndex = trapStack.indexOf(trap);
    if (trapIndex !== -1) {
      trapStack.splice(trapIndex, 1);
    }

    activeFocusTraps.unpauseTrap(trapStack);
  },

  // Pauses the trap at the top of the stack.
  pauseTrap(trapStack) {
    const activeTrap = activeFocusTraps.getActiveTrap(trapStack);
    activeTrap?._setPausedState(true);
  },

  // Unpauses the trap at the top of the stack.
  unpauseTrap(trapStack) {
    const activeTrap = activeFocusTraps.getActiveTrap(trapStack);

    if (activeTrap && !activeTrap._isManuallyPaused()) {
      activeTrap._setPausedState(false);
    }
  },
};

const isSelectableInput = function (node) {
  return (
    node.tagName &&
    node.tagName.toLowerCase() === 'input' &&
    typeof node.select === 'function'
  );
};

const isEscapeEvent = function (e) {
  return e?.key === 'Escape' || e?.key === 'Esc' || e?.keyCode === 27;
};

const isTabEvent = function (e) {
  return e?.key === 'Tab' || e?.keyCode === 9;
};

// checks for TAB by default
const isKeyForward = function (e) {
  return isTabEvent(e) && !e.shiftKey;
};

// checks for SHIFT+TAB by default
const isKeyBackward = function (e) {
  return isTabEvent(e) && e.shiftKey;
};

const delay = function (fn) {
  return setTimeout(fn, 0);
};

/**
 * Get an option's value when it could be a plain value, or a handler that provides
 *  the value.
 * @param {*} value Option's value to check.
 * @param {...*} [params] Any parameters to pass to the handler, if `value` is a function.
 * @returns {*} The `value`, or the handler's returned value.
 */
const valueOrHandler = function (value, ...params) {
  return typeof value === 'function' ? value(...params) : value;
};

const isDocumentNode = function (node) {
  return (
    !!node &&
    typeof node === 'object' &&
    node.nodeType === 9 &&
    typeof node.createElement === 'function'
  );
};

/**
 * Normalizes the flexible argument shapes accepted by `trap.migrate()`:
 *
 * - `migrate(containers)`
 * - `migrate(containers, options)` (an `options.document` may name the target)
 * - `migrate(targetDocument, containers)`
 * - `migrate(targetDocument, containers, options)`
 * - `migrate({ containers | containerElements, document, ...options })`
 *
 * Selector strings are resolved against an explicit target document when one
 * was given, otherwise against the trap's current document.
 *
 * @param {Array<*>} args The raw `migrate()` arguments.
 * @param {Document} currentDoc The trap's document before migration.
 * @returns {{ containers: Array<HTMLElement>, explicitDoc: Document|undefined, options: Object }}
 */
const normalizeMigrateArguments = function (args, currentDoc) {
  let containerInput = args[0];
  let options = args[1];
  let explicitDoc;

  if (isDocumentNode(containerInput)) {
    // migrate(targetDocument, containers[, options])
    explicitDoc = containerInput;
    containerInput = args[1];
    options = args[2];
  } else if (
    containerInput &&
    !Array.isArray(containerInput) &&
    typeof containerInput === 'object' &&
    !containerInput.nodeType &&
    (containerInput.containers || containerInput.containerElements)
  ) {
    // migrate({ containers|containerElements, document, ...options })
    options = containerInput;
    containerInput = options.containers || options.containerElements;
    explicitDoc = options.document;
  }

  if (isDocumentNode(options)) {
    // migrate(containers, targetDocument)
    explicitDoc = options;
    options = undefined;
  } else if (
    options &&
    typeof options === 'object' &&
    !Array.isArray(options)
  ) {
    if (options.document) {
      explicitDoc = options.document;
    }
  } else if (options !== undefined && options !== null) {
    options = undefined;
  }

  const rawContainers = [].concat(containerInput).filter(Boolean);
  const containers = rawContainers.map((container) =>
    typeof container === 'string'
      ? (explicitDoc || currentDoc).querySelector(container)
      : container
  );

  return {
    containers: containers.filter(Boolean),
    explicitDoc: explicitDoc || undefined,
    options: options || {},
  };
};

/**
 * Enforces the invariant that one trap's containers all belong to the same
 * document (same-origin iframes each have their own Document). Throws before
 * any trap state is mutated so a mixed-document migration can never be
 * partially applied.
 *
 * @param {Array<HTMLElement>} containers Resolved container elements.
 * @param {Document|undefined} explicitDoc An explicitly provided target document.
 * @returns {Document} The single document the migration targets.
 * @throws {Error} If the input spans more than one document.
 */
const assertContainersShareDocument = function (containers, explicitDoc) {
  const documents = new Set();

  for (const container of containers) {
    documents.add(
      isDocumentNode(container) ? container : container.ownerDocument
    );
  }
  if (explicitDoc) {
    documents.add(explicitDoc);
  }
  documents.delete(undefined);
  documents.delete(null);

  if (documents.size > 1) {
    throw new Error(
      "A focus-trap's containers must all belong to the same document. " +
        'The migration input mixes nodes from different documents (for example the main document and a same-origin iframe). ' +
        'Move every container into the target document before migrating, or migrate a container set that lives in a single document.'
    );
  }

  return Array.from(documents)[0];
};

const getActualTarget = function (event) {
  // NOTE: If the trap is _inside_ a shadow DOM, event.target will always be the
  //  shadow host. However, event.target.composedPath() will be an array of
  //  nodes "clicked" from inner-most (the actual element inside the shadow) to
  //  outer-most (the host HTML document). If we have access to composedPath(),
  //  then use its first element; otherwise, fall back to event.target (and
  //  this only works for an _open_ shadow DOM; otherwise,
  //  composedPath()[0] === event.target always).
  return event.target.shadowRoot && typeof event.composedPath === 'function'
    ? event.composedPath()[0]
    : event.target;
};

// NOTE: this must be _outside_ `createFocusTrap()` to make sure all traps in this
//  current instance use the same stack if `userOptions.trapStack` isn't specified
const internalTrapStack = [];

const createFocusTrap = function (elements, userOptions) {
  // SSR: a live trap shouldn't be created in this type of environment so this
  //  should be safe code to execute if the `document` option isn't specified
  // `let` because `trap.migrate()` can switch the trap to another same-origin
  //  document (e.g. an iframe) without recreating the trap; every closure below
  //  reads this binding so listeners, active-element queries, selector
  //  resolution, and return-focus all follow the current document.
  let doc = userOptions?.document || document;

  const trapStack = userOptions?.trapStack || internalTrapStack;

  const config = {
    returnFocusOnDeactivate: true,
    escapeDeactivates: true,
    delayInitialFocus: true,
    delayReturnFocus: true,
    isolateSubtrees: false,
    isKeyForward,
    isKeyBackward,
    ...userOptions,
  };

  const state = {
    // containers given to createFocusTrap()
    /** @type {Array<HTMLElement>} */
    containers: [],

    // list of objects identifying tabbable nodes in `containers` in the trap
    // NOTE: it's possible that a group has no tabbable nodes if nodes get removed while the trap
    //  is active, but the trap should never get to a state where there isn't at least one group
    //  with at least one tabbable node in it (that would lead to an error condition that would
    //  result in an error being thrown)
    /** @type {Array<{
     *    container: HTMLElement,
     *    tabbableNodes: Array<HTMLElement>, // empty if none
     *    focusableNodes: Array<HTMLElement>, // empty if none
     *    posTabIndexesFound: boolean,
     *    firstTabbableNode: HTMLElement|undefined,
     *    lastTabbableNode: HTMLElement|undefined,
     *    firstDomTabbableNode: HTMLElement|undefined,
     *    lastDomTabbableNode: HTMLElement|undefined,
     *    nextTabbableNode: (node: HTMLElement, forward: boolean) => HTMLElement|undefined
     *  }>}
     */
    containerGroups: [], // same order/length as `containers` list

    // references to objects in `containerGroups`, but only those that actually have
    //  tabbable nodes in them
    // NOTE: same order as `containers` and `containerGroups`, but __not necessarily__
    //  the same length
    tabbableGroups: [],

    // references to nodes that are siblings to the ancestors of this trap's containers.
    /** @type {Set<HTMLElement>} */
    adjacentElements: new Set(),

    // references to nodes that were inert or aria-hidden before the trap was activated.
    /** @type {Set<HTMLElement>} */
    alreadySilent: new Set(),
    subtreeIsolated: false,
    // Tracks the current activation and any prior trap whose isolation it suspended.
    activation: undefined,
    nodeFocusedBeforeActivation: null,
    // Set when the document that owned the activation trigger is unloaded
    // (e.g. its iframe was removed) before deactivation, so return focus can
    // use the explicit fallback instead of a dead trigger.
    activationDocumentUnloaded: false,
    mostRecentlyFocusedNode: null,
    active: false,
    paused: false,
    manuallyPaused: false,

    // timer ID for when delayInitialFocus is true and initial focus in this trap
    //  has been delayed during activation
    delayInitialFocusTimer: undefined,

    // unique token for the unpause in progress, if any, so a cancelled unpause (e.g. the trap
    //  was deactivated or paused again before it finished) doesn't finish later
    unpausing: undefined,

    // the most recent KeyboardEvent for the configured nav key (typically [SHIFT+]TAB), if any
    recentNavEvent: undefined,

    // Token/context for the cross-document migration currently in progress (see
    // `trap.migrate()`). Each migration creates a fresh context object; an async
    // continuation compares its own context against this and bails out when it
    // was superseded by another migration, cancelled by `deactivate()`, or
    // invalidated by its target document being unloaded. `undefined` when no
    // migration is pending.
    migration: undefined,
  };

  let trap; // eslint-disable-line prefer-const -- some private functions reference it, and its methods reference private functions, so we must declare here and define later

  // Watcher for the document that owned the trigger at activation time. A
  // migration may move the trap to another document while the original trigger
  // stays behind in (say) an iframe that later gets unloaded; the flag lets
  // deactivation switch to the explicit return-focus fallback.
  let activationUnloadWatch = undefined;

  const stopActivationDocumentUnloadWatch = function () {
    if (activationUnloadWatch) {
      const { win, handler } = activationUnloadWatch;
      win.removeEventListener?.('pagehide', handler);
      win.removeEventListener?.('unload', handler);
      activationUnloadWatch = undefined;
    }
  };

  const startActivationDocumentUnloadWatch = function (activationDoc) {
    stopActivationDocumentUnloadWatch();
    const win = activationDoc?.defaultView;
    if (!win || typeof win.addEventListener !== 'function') {
      return;
    }
    const handler = () => {
      state.activationDocumentUnloaded = true;
    };
    activationUnloadWatch = { win, handler };
    win.addEventListener('pagehide', handler);
    win.addEventListener('unload', handler);
  };

  /**
   * Gets a configuration option value.
   * @param {Object|undefined} configOverrideOptions If true, and option is defined in this set,
   *  value will be taken from this object. Otherwise, value will be taken from base configuration.
   * @param {string} optionName Name of the option whose value is sought.
   * @param {string|undefined} [configOptionName] Name of option to use __instead of__ `optionName`
   *  IIF `configOverrideOptions` is not defined. Otherwise, `optionName` is used.
   */
  const getOption = (configOverrideOptions, optionName, configOptionName) => {
    return configOverrideOptions &&
      configOverrideOptions[optionName] !== undefined
      ? configOverrideOptions[optionName]
      : config[configOptionName || optionName];
  };

  /**
   * Finds the index of the container that contains the element.
   * @param {HTMLElement} element
   * @param {Event} [event] If available, and `element` isn't directly found in any container,
   *  the event's composed path is used to see if includes any known trap containers in the
   *  case where the element is inside a Shadow DOM.
   * @returns {number} Index of the container in either `state.containers` or
   *  `state.containerGroups` (the order/length of these lists are the same); -1
   *  if the element isn't found.
   */
  const findContainerIndex = function (element, event) {
    const composedPath =
      typeof event?.composedPath === 'function'
        ? event.composedPath()
        : undefined;
    // NOTE: search `containerGroups` because it's possible a group contains no tabbable
    //  nodes, but still contains focusable nodes (e.g. if they all have `tabindex=-1`)
    //  and we still need to find the element in there
    return state.containerGroups.findIndex(
      ({ container, tabbableNodes }) =>
        container.contains(element) ||
        // fall back to explicit tabbable search which will take into consideration any
        //  web components if the `tabbableOptions.getShadowRoot` option was used for
        //  the trap, enabling shadow DOM support in tabbable (`Node.contains()` doesn't
        //  look inside web components even if open)
        composedPath?.includes(container) ||
        tabbableNodes.find((node) => node === element)
    );
  };

  /**
   * Gets the node for the given option, which is expected to be an option that
   *  can be either a DOM node, a string that is a selector to get a node, `false`
   *  (if a node is explicitly NOT given), or a function that returns any of these
   *  values.
   * @param {string} optionName
   * @param {Object} options
   * @param {boolean} [options.hasFallback] True if the option could be a selector string
   *  and the option allows for a fallback scenario in the case where the selector is
   *  valid but does not match a node (i.e. the queried node doesn't exist in the DOM).
   * @param {Array} [options.params] Params to pass to the option if it's a function.
   * @returns {undefined | null | false | HTMLElement | SVGElement} Returns
   *  `undefined` if the option is not specified; `null` if the option didn't resolve
   *  to a node but `options.hasFallback=true`, `false` if the option resolved to `false`
   *  (node explicitly not given); otherwise, the resolved DOM node.
   * @throws {Error} If the option is set, not `false`, and is not, or does not
   *  resolve to a node, unless the option is a selector string and `options.hasFallback=true`.
   */
  const getNodeForOption = function (
    optionName,
    { hasFallback = false, params = [] } = {}
  ) {
    let optionValue = config[optionName];

    if (typeof optionValue === 'function') {
      optionValue = optionValue(...params);
    }

    if (optionValue === true) {
      optionValue = undefined; // use default value
    }

    if (!optionValue) {
      if (optionValue === undefined || optionValue === false) {
        return optionValue;
      }
      // else, empty string (invalid), null (invalid), 0 (invalid)

      throw new Error(
        `\`${optionName}\` was specified but was not a node, or did not return a node`
      );
    }

    let node = optionValue; // could be HTMLElement, SVGElement, or non-empty string at this point

    if (typeof optionValue === 'string') {
      try {
        node = doc.querySelector(optionValue); // resolve to node, or null if fails
      } catch (err) {
        throw new Error(
          `\`${optionName}\` appears to be an invalid selector; error="${err.message}"`,
          { cause: err }
        );
      }

      if (!node) {
        if (!hasFallback) {
          throw new Error(
            `\`${optionName}\` as selector refers to no known node`
          );
        }
        // else, `node` MUST be `null` because that's what `Document.querySelector()` returns
        //  if the selector is valid but doesn't match anything
      }
    }

    return node;
  };

  /**
   * Gets the current activeElement. If it's a web-component and has open shadow-root
   * it will recursively search inside shadow roots for the "true" activeElement.
   *
   * @param {Document | ShadowRoot} el
   *
   * @returns {HTMLElement|null} The element that currently has the focus. `null` if a focused element isn't found.
   **/
  const getActiveElement = function (el) {
    const activeElement = el.activeElement;

    if (!activeElement) {
      return null;
    }

    if (
      activeElement.shadowRoot &&
      activeElement.shadowRoot.activeElement !== null
    ) {
      return getActiveElement(activeElement.shadowRoot);
    }

    return activeElement;
  };

  const getInitialFocusNode = function () {
    let node = getNodeForOption('initialFocus', { hasFallback: true });

    // false explicitly indicates we want no initialFocus at all
    if (node === false) {
      return false;
    }

    if (
      node === undefined ||
      (node && !isFocusable(node, config.tabbableOptions))
    ) {
      const activeElement = getActiveElement(doc);

      // option not specified nor focusable: use fallback options
      if (findContainerIndex(activeElement) >= 0) {
        node = activeElement;
      } else {
        const firstTabbableGroup = state.tabbableGroups[0];
        const firstTabbableNode =
          firstTabbableGroup && firstTabbableGroup.firstTabbableNode;

        // NOTE: `fallbackFocus` option function cannot return `false` (not supported)
        node = firstTabbableNode || getNodeForOption('fallbackFocus');
      }
    } else if (node === null) {
      // option is a VALID selector string that doesn't yield a node: use the `fallbackFocus`
      //  option instead of the default behavior when the option isn't specified at all
      node = getNodeForOption('fallbackFocus');
    }

    if (!node) {
      throw new Error(
        'Your focus-trap needs to have at least one focusable element'
      );
    }

    return node;
  };

  const updateTabbableNodes = function () {
    state.containerGroups = state.containers.map((container) => {
      const tabbableNodes = tabbable(container, config.tabbableOptions);

      // NOTE: if we have tabbable nodes, we must have focusable nodes; focusable nodes
      //  are a superset of tabbable nodes since nodes with negative `tabindex` attributes
      //  are focusable but not tabbable
      const focusableNodes = focusable(container, config.tabbableOptions);

      const firstTabbableNode =
        tabbableNodes.length > 0 ? tabbableNodes[0] : undefined;
      const lastTabbableNode =
        tabbableNodes.length > 0
          ? tabbableNodes[tabbableNodes.length - 1]
          : undefined;

      const firstDomTabbableNode = focusableNodes.find((node) =>
        isTabbable(node)
      );
      const lastDomTabbableNode = focusableNodes
        .slice()
        .reverse()
        .find((node) => isTabbable(node));

      const posTabIndexesFound = !!tabbableNodes.find(
        (node) => getTabIndex(node) > 0
      );

      return {
        container,
        tabbableNodes,
        focusableNodes,

        /** True if at least one node with positive `tabindex` was found in this container. */
        posTabIndexesFound,

        /** First tabbable node in container, __tabindex__ order; `undefined` if none. */
        firstTabbableNode,
        /** Last tabbable node in container, __tabindex__ order; `undefined` if none. */
        lastTabbableNode,

        // NOTE: DOM order is NOT NECESSARILY "document position" order, but figuring that out
        //  would require more than just https://developer.mozilla.org/en-US/docs/Web/API/Node/compareDocumentPosition
        //  because that API doesn't work with Shadow DOM as well as it should (@see
        //  https://github.com/whatwg/dom/issues/320) and since this first/last is only needed, so far,
        //  to address an edge case related to positive tabindex support, this seems like a much easier,
        //  "close enough most of the time" alternative for positive tabindexes which should generally
        //  be avoided anyway...
        /** First tabbable node in container, __DOM__ order; `undefined` if none. */
        firstDomTabbableNode,
        /** Last tabbable node in container, __DOM__ order; `undefined` if none. */
        lastDomTabbableNode,

        /**
         * Finds the __tabbable__ node that follows the given node in the specified direction,
         *  in this container, if any.
         * @param {HTMLElement} node
         * @param {boolean} [forward] True if going in forward tab order; false if going
         *  in reverse.
         * @returns {HTMLElement|undefined} The next tabbable node, if any.
         */
        nextTabbableNode(node, forward = true) {
          const nodeIdx = tabbableNodes.indexOf(node);
          if (nodeIdx < 0) {
            // either not tabbable nor focusable, or was focused but not tabbable (negative tabindex):
            //  since `node` should at least have been focusable, we assume that's the case and mimic
            //  what browsers do, which is set focus to the next node in __document position order__,
            //  regardless of positive tabindexes, if any -- and for reasons explained in the NOTE
            //  above related to `firstDomTabbable` and `lastDomTabbable` properties, we fall back to
            //  basic DOM order
            if (forward) {
              return focusableNodes
                .slice(focusableNodes.indexOf(node) + 1)
                .find((el) => isTabbable(el));
            }

            return focusableNodes
              .slice(0, focusableNodes.indexOf(node))
              .reverse()
              .find((el) => isTabbable(el));
          }

          return tabbableNodes[nodeIdx + (forward ? 1 : -1)];
        },
      };
    });

    state.tabbableGroups = state.containerGroups.filter(
      (group) => group.tabbableNodes.length > 0
    );

    // throw if no groups have tabbable nodes and we don't have a fallback focus node either
    if (
      state.tabbableGroups.length <= 0 &&
      !getNodeForOption('fallbackFocus') // returning false not supported for this option
    ) {
      throw new Error(
        'Your focus-trap must have at least one container with at least one tabbable node in it at all times'
      );
    }

    // NOTE: Positive tabindexes are only properly supported in single-container traps because
    //  doing it across multiple containers where tabindexes could be all over the place
    //  would require Tabbable to support multiple containers, would require additional
    //  specialized Shadow DOM support, and would require Tabbable's multi-container support
    //  to look at those containers in document position order rather than user-provided
    //  order (as they are treated in Focus-trap, for legacy reasons). See discussion on
    //  https://github.com/focus-trap/focus-trap/issues/375 for more details.
    if (
      state.containerGroups.find((g) => g.posTabIndexesFound) &&
      state.containerGroups.length > 1
    ) {
      throw new Error(
        "At least one node with a positive tabindex was found in one of your focus-trap's multiple containers. Positive tabindexes are only supported in single-container focus-traps."
      );
    }
  };

  const tryFocus = function (node) {
    if (node === false) {
      return;
    }

    if (node === getActiveElement(doc)) {
      state.mostRecentlyFocusedNode = node;
      return;
    }

    if (!node || !node.focus) {
      tryFocus(getInitialFocusNode());
      return;
    }

    node.focus({ preventScroll: !!config.preventScroll });
    // NOTE: focus() API does not trigger focusIn event so set MRU node manually
    state.mostRecentlyFocusedNode = node;

    if (isSelectableInput(node)) {
      node.select();
    }
  };

  const getReturnFocusNode = function (previousActiveElement) {
    const node = getNodeForOption('setReturnFocus', {
      params: [previousActiveElement],
    });
    return node ? node : node === false ? false : previousActiveElement;
  };

  /**
   * Whether a return target is still usable. A node inside an iframe document
   * whose owning <iframe> was removed is not focusable even though the node
   * itself may still report `isConnected` within its orphaned document, so also
   * check the document's owning frame element.
   * @param {Node|false|undefined} node
   * @returns {boolean}
   */
  const isReturnNodeAvailable = function (node) {
    if (!node || node === false) {
      return true;
    }
    if (typeof node.isConnected === 'boolean' && !node.isConnected) {
      return false;
    }
    const ownerDocument = node.ownerDocument;
    const frameElement = ownerDocument?.defaultView?.frameElement;
    if (
      frameElement &&
      typeof frameElement.isConnected === 'boolean' &&
      !frameElement.isConnected
    ) {
      return false;
    }
    return true;
  };

  /**
   * Resolves the node focus should return to on deactivation. When the
   * preferred target (normally the trigger focused before activation, or the
   * `setReturnFocus` result) is no longer connected — typically because its
   * document (an iframe) was unloaded while the trap had migrated elsewhere —
   * an explicit fallback is used instead of focusing a detached node.
   *
   * Fallback sources, in order: a `returnFocusFallback` option passed to
   * `deactivate()`/`migrate()` or configured at creation, then the legacy
   * aliases `fallbackReturnFocus` and `fallbackFocus`. Values may be a node, a
   * selector resolved against the trap's current document, or a handler.
   *
   * @param {Object|undefined} [deactivateOptions] Merged deactivation options.
   * @returns {Node|false|undefined} The return target, or `false`/`undefined`.
   */
  const resolveReturnFocusNode = function (deactivateOptions) {
    const node = getReturnFocusNode(state.nodeFocusedBeforeActivation);

    if (node === false || node === undefined || node === null) {
      return node;
    }

    const activationTriggerDocumentGone =
      node === state.nodeFocusedBeforeActivation &&
      state.activationDocumentUnloaded === true;

    if (!isReturnNodeAvailable(node) || activationTriggerDocumentGone) {
      let fallbackValue = getOption(deactivateOptions, 'returnFocusFallback');
      if (fallbackValue === undefined) {
        fallbackValue =
          config.returnFocusFallback ??
          config.fallbackReturnFocus ??
          config.fallbackFocus;
      }

      const fallback = valueOrHandler(fallbackValue);
      if (fallback) {
        if (typeof fallback === 'string') {
          try {
            const matched = doc.querySelector(fallback);
            if (matched) {
              return matched;
            }
          } catch (err) {
            throw new Error(
              `\`returnFocusFallback\` appears to be an invalid selector; error="${err.message}"`,
              { cause: err }
            );
          }
        } else {
          return fallback;
        }
      }
    }

    return node;
  };

  /**
   * Finds the next node (in either direction) where focus should move according to a
   *  keyboard focus-in event.
   * @param {Object} params
   * @param {Node} [params.target] Known target __from which__ to navigate, if any.
   * @param {KeyboardEvent|FocusEvent} [params.event] Event to use if `target` isn't known (event
   *  will be used to determine the `target`). Ignored if `target` is specified.
   * @param {boolean} [params.isBackward] True if focus should move backward.
   * @returns {Node|undefined} The next node, or `undefined` if a next node couldn't be
   *  determined given the current state of the trap.
   */
  const findNextNavNode = function ({ target, event, isBackward = false }) {
    target = target || getActualTarget(event);
    updateTabbableNodes();

    let destinationNode = null;

    if (state.tabbableGroups.length > 0) {
      // make sure the target is actually contained in a group
      // NOTE: the target may also be the container itself if it's focusable
      //  with tabIndex='-1' and was given initial focus
      const containerIndex = findContainerIndex(target, event);
      const containerGroup =
        containerIndex >= 0 ? state.containerGroups[containerIndex] : undefined;

      if (containerIndex < 0) {
        // target not found in any group: quite possible focus has escaped the trap,
        //  so bring it back into...
        if (isBackward) {
          // ...the last node in the last group
          destinationNode =
            state.tabbableGroups[state.tabbableGroups.length - 1]
              .lastTabbableNode;
        } else {
          // ...the first node in the first group
          destinationNode = state.tabbableGroups[0].firstTabbableNode;
        }
      } else if (isBackward) {
        // REVERSE

        // is the target the first tabbable node in a group?
        let startOfGroupIndex = state.tabbableGroups.findIndex(
          ({ firstTabbableNode }) => target === firstTabbableNode
        );

        if (
          startOfGroupIndex < 0 &&
          (containerGroup.container === target ||
            (isFocusable(target, config.tabbableOptions) &&
              !isTabbable(target, config.tabbableOptions) &&
              !containerGroup.nextTabbableNode(target, false)))
        ) {
          // an exception case where the target is either the container itself, or
          //  a non-tabbable node that was given focus (i.e. tabindex is negative
          //  and user clicked on it or node was programmatically given focus)
          //  and is not followed by any other tabbable node, in which
          //  case, we should handle shift+tab as if focus were on the container's
          //  first tabbable node, and go to the last tabbable node of the LAST group
          // NOTE: `containerIndex` is an index into `state.containerGroups`, which
          //  `state.tabbableGroups` doesn't match when some containers have no tabbable
          //  nodes, so use the first tabbable group at or after the target's container
          //  (i.e. its own group, if it has one), wrapping around to the FIRST group
          startOfGroupIndex = Math.max(
            0,
            state.tabbableGroups.findIndex(
              (group) => state.containerGroups.indexOf(group) >= containerIndex
            )
          );
        }

        if (startOfGroupIndex >= 0) {
          // YES: then shift+tab should go to the last tabbable node in the
          //  previous group (and wrap around to the last tabbable node of
          //  the LAST group if it's the first tabbable node of the FIRST group)
          const destinationGroupIndex =
            startOfGroupIndex === 0
              ? state.tabbableGroups.length - 1
              : startOfGroupIndex - 1;

          const destinationGroup = state.tabbableGroups[destinationGroupIndex];

          destinationNode =
            getTabIndex(target) >= 0
              ? destinationGroup.lastTabbableNode
              : destinationGroup.lastDomTabbableNode;
        } else if (!isTabEvent(event)) {
          // user must have customized the nav keys so we have to move focus manually _within_
          //  the active group: do this based on the order determined by tabbable()
          destinationNode = containerGroup.nextTabbableNode(target, false);
        }
      } else {
        // FORWARD

        // is the target the last tabbable node in a group?
        let lastOfGroupIndex = state.tabbableGroups.findIndex(
          ({ lastTabbableNode }) => target === lastTabbableNode
        );

        if (
          lastOfGroupIndex < 0 &&
          (containerGroup.container === target ||
            (isFocusable(target, config.tabbableOptions) &&
              !isTabbable(target, config.tabbableOptions) &&
              !containerGroup.nextTabbableNode(target)))
        ) {
          // an exception case where the target is the container itself, or
          //  a non-tabbable node that was given focus (i.e. tabindex is negative
          //  and user clicked on it or node was programmatically given focus)
          //  and is not followed by any other tabbable node, in which
          //  case, we should handle tab as if focus were on the container's
          //  last tabbable node, and go to the first tabbable node of the FIRST group
          // NOTE: `containerIndex` is an index into `state.containerGroups`, which
          //  `state.tabbableGroups` doesn't match when some containers have no tabbable
          //  nodes, so use the last tabbable group at or before the target's container
          //  (i.e. its own group, if it has one), wrapping around to the LAST group
          const nextGroupIndex = state.tabbableGroups.findIndex(
            (group) => state.containerGroups.indexOf(group) > containerIndex
          );
          lastOfGroupIndex =
            nextGroupIndex > 0
              ? nextGroupIndex - 1
              : state.tabbableGroups.length - 1;
        }

        if (lastOfGroupIndex >= 0) {
          // YES: then tab should go to the first tabbable node in the next
          //  group (and wrap around to the first tabbable node of the FIRST
          //  group if it's the last tabbable node of the LAST group)
          const destinationGroupIndex =
            lastOfGroupIndex === state.tabbableGroups.length - 1
              ? 0
              : lastOfGroupIndex + 1;

          const destinationGroup = state.tabbableGroups[destinationGroupIndex];

          destinationNode =
            getTabIndex(target) >= 0
              ? destinationGroup.firstTabbableNode
              : destinationGroup.firstDomTabbableNode;
        } else if (!isTabEvent(event)) {
          // user must have customized the nav keys so we have to move focus manually _within_
          //  the active group: do this based on the order determined by tabbable()
          destinationNode = containerGroup.nextTabbableNode(target);
        }
      }
    } else {
      // no groups available
      // NOTE: the fallbackFocus option does not support returning false to opt-out
      destinationNode = getNodeForOption('fallbackFocus');
    }

    return destinationNode;
  };

  // This needs to be done on mousedown and touchstart instead of click
  // so that it precedes the focus event.
  const checkPointerDown = function (e) {
    const target = getActualTarget(e);

    if (findContainerIndex(target, e) >= 0) {
      // allow the click since it occurred inside the trap
      return;
    }

    if (valueOrHandler(config.clickOutsideDeactivates, e)) {
      // immediately deactivate the trap
      trap.deactivate({
        // NOTE: by setting `returnFocus: false`, deactivate() will do nothing,
        //  which will result in the outside click setting focus to the node
        //  that was clicked (and if not focusable, to "nothing"); by setting
        //  `returnFocus: true`, we'll attempt to re-focus the node originally-focused
        //  on activation (or the configured `setReturnFocus` node), whether the
        //  outside click was on a focusable node or not
        returnFocus: config.returnFocusOnDeactivate,
      });
      return;
    }

    // This is needed for mobile devices.
    // (If we'll only let `click` events through,
    // then on mobile they will be blocked anyways if `touchstart` is blocked.)
    if (valueOrHandler(config.allowOutsideClick, e)) {
      // allow the click outside the trap to take place
      return;
    }

    // otherwise, prevent the click
    e.preventDefault();
  };

  // In case focus escapes the trap for some strange reason, pull it back in.
  // NOTE: the focusIn event is NOT cancelable, so if focus escapes, it may cause unexpected
  //  scrolling if the node that got focused was out of view; there's nothing we can do to
  //  prevent that from happening by the time we discover that focus escaped
  const checkFocusIn = function (event) {
    const target = getActualTarget(event);
    const targetContained = findContainerIndex(target, event) >= 0;

    // In Firefox when you Tab out of an iframe the Document is briefly focused.
    if (targetContained || target instanceof Document) {
      if (targetContained) {
        state.mostRecentlyFocusedNode = target;
      }
    } else {
      // escaped! pull it back in to where it just left
      event.stopImmediatePropagation();

      // focus will escape if the MRU node had a positive tab index and user tried to nav forward;
      //  it will also escape if the MRU node had a 0 tab index and user tried to nav backward
      //  toward a node with a positive tab index
      let nextNode; // next node to focus, if we find one
      let navAcrossContainers = true;
      if (state.mostRecentlyFocusedNode) {
        if (getTabIndex(state.mostRecentlyFocusedNode) > 0) {
          // MRU container index must be >=0 otherwise we wouldn't have it as an MRU node...
          const mruContainerIdx = findContainerIndex(
            state.mostRecentlyFocusedNode
          );
          // there MAY not be any tabbable nodes in the container if there are at least 2 containers
          //  and the MRU node is focusable but not tabbable (focus-trap requires at least 1 container
          //  with at least one tabbable node in order to function, so this could be the other container
          //  with nothing tabbable in it)
          const { tabbableNodes } = state.containerGroups[mruContainerIdx];
          if (tabbableNodes.length > 0) {
            // MRU tab index MAY not be found if the MRU node is focusable but not tabbable
            const mruTabIdx = tabbableNodes.findIndex(
              (node) => node === state.mostRecentlyFocusedNode
            );
            if (mruTabIdx >= 0) {
              if (config.isKeyForward(state.recentNavEvent)) {
                if (mruTabIdx + 1 < tabbableNodes.length) {
                  nextNode = tabbableNodes[mruTabIdx + 1];
                  navAcrossContainers = false;
                }
                // else, don't wrap within the container as focus should move to next/previous
                //  container
              } else {
                if (mruTabIdx - 1 >= 0) {
                  nextNode = tabbableNodes[mruTabIdx - 1];
                  navAcrossContainers = false;
                }
                // else, don't wrap within the container as focus should move to next/previous
                //  container
              }
              // else, don't find in container order without considering direction too
            }
          }
          // else, no tabbable nodes in that container (which means we must have at least one other
          //  container with at least one tabbable node in it, otherwise focus-trap would've thrown
          //  an error the last time updateTabbableNodes() was run): find next node among all known
          //  containers
        } else {
          // check to see if there's at least one tabbable node with a positive tab index inside
          //  the trap because focus seems to escape when navigating backward from a tabbable node
          //  with tabindex=0 when this is the case (instead of wrapping to the tabbable node with
          //  the greatest positive tab index like it should)
          if (
            !state.containerGroups.some((g) =>
              g.tabbableNodes.some((n) => getTabIndex(n) > 0)
            )
          ) {
            // no containers with tabbable nodes with positive tab indexes which means the focus
            //  escaped for some other reason and we should just execute the fallback to the
            //  MRU node or initial focus node, if any
            navAcrossContainers = false;
          }
        }
      } else {
        // no MRU node means we're likely in some initial condition when the trap has just
        //  been activated and initial focus hasn't been given yet, in which case we should
        //  fall through to trying to focus the initial focus node, which is what should
        //  happen below at this point in the logic
        navAcrossContainers = false;
      }

      if (navAcrossContainers) {
        nextNode = findNextNavNode({
          // move FROM the MRU node, not event-related node (which will be the node that is
          //  outside the trap causing the focus escape we're trying to fix)
          target: state.mostRecentlyFocusedNode,
          isBackward: config.isKeyBackward(state.recentNavEvent),
        });
      }

      if (nextNode) {
        tryFocus(nextNode);
      } else {
        tryFocus(state.mostRecentlyFocusedNode || getInitialFocusNode());
      }
    }

    state.recentNavEvent = undefined; // clear
  };

  // Hijack key nav events on the first and last focusable nodes of the trap,
  // in order to prevent focus from escaping. If it escapes for even a
  // moment it can end up scrolling the page and causing confusion so we
  // kind of need to capture the action at the keydown phase.
  const checkKeyNav = function (event, isBackward = false) {
    state.recentNavEvent = event;

    const destinationNode = findNextNavNode({ event, isBackward });
    if (destinationNode) {
      if (isTabEvent(event)) {
        // since tab natively moves focus, we wouldn't have a destination node unless we
        //  were on the edge of a container and had to move to the next/previous edge, in
        //  which case we want to prevent default to keep the browser from moving focus
        //  to where it normally would
        event.preventDefault();
      }
      tryFocus(destinationNode);
    }
    // else, let the browser take care of [shift+]tab and move the focus
  };

  const checkTabKey = function (event) {
    if (config.isKeyForward(event) || config.isKeyBackward(event)) {
      checkKeyNav(event, config.isKeyBackward(event));
    }
  };

  // we use a different event phase for the Escape key to allow canceling the event and checking for this in escapeDeactivates
  const checkEscapeKey = function (event) {
    if (
      isEscapeEvent(event) &&
      valueOrHandler(config.escapeDeactivates, event) !== false
    ) {
      event.preventDefault();
      trap.deactivate();
    }
  };

  const checkClick = function (e) {
    const target = getActualTarget(e);

    if (findContainerIndex(target, e) >= 0) {
      return;
    }

    if (valueOrHandler(config.clickOutsideDeactivates, e)) {
      return;
    }

    if (valueOrHandler(config.allowOutsideClick, e)) {
      return;
    }

    e.preventDefault();
    e.stopImmediatePropagation();
  };

  //
  // EVENT LISTENERS
  //

  /**
   * Adds listeners to the document necessary for trapping focus and attempts to set focus
   *  to the configured initial focus node. Does nothing if the trap isn't active.
   * @param {HTMLElement|SVGElement|false} [initialFocusNode] Optional node to focus
   *  instead of resolving the configured initial focus (used by cross-document
   *  migration to preserve the node the user was interacting with).
   * @returns {Promise<void> | undefined} A promise resolved once the initial focus node has
   *  been focused when `delayInitialFocus=true`; `undefined` when focus is set synchronously
   *  or the trap isn't active.
   */
  const addListeners = function (initialFocusNode) {
    if (!state.active) {
      return;
    }

    // There can be only one listening focus trap at a time
    activeFocusTraps.activateTrap(trapStack, trap);
    if (state.paused) {
      return;
    }

    // Delay ensures that the focused element doesn't capture the event
    // that caused the focus trap activation.
    /** @type {Promise<void> | undefined} */
    let promise;
    if (config.delayInitialFocus) {
      // NOTE: Promise constructor callback is called synchronously, which is what we want
      //  since we need to capture the timer ID immediately
      promise = new Promise((resolve) => {
        state.delayInitialFocusTimer = delay(function () {
          tryFocus(initialFocusNode || getInitialFocusNode());
          resolve();
        });
      });
    } else {
      tryFocus(initialFocusNode || getInitialFocusNode());
      if (!state.active || state.paused) {
        return;
      }
    }

    doc.addEventListener('focusin', checkFocusIn, true);
    doc.addEventListener('mousedown', checkPointerDown, {
      capture: true,
      passive: false,
    });
    doc.addEventListener('touchstart', checkPointerDown, {
      capture: true,
      passive: false,
    });
    doc.addEventListener('click', checkClick, {
      capture: true,
      passive: false,
    });
    doc.addEventListener('keydown', checkTabKey, {
      capture: true,
      passive: false,
    });
    doc.addEventListener('keydown', checkEscapeKey);

    return promise;
  };

  /**
   * Traverses up the DOM from each of `containers`, collecting references to
   * the elements that are siblings to `container` or an ancestor of `container`.
   * @param {Array<HTMLElement>} containers
   */
  const collectAdjacentElements = function (containers) {
    // Re-activate all adjacent elements & clear previous collection.
    if (state.active && !state.paused) {
      trap._setSubtreeIsolation(false);
    }
    state.adjacentElements.clear();
    state.alreadySilent.clear();

    // Collect all ancestors of all containers to avoid redundant processing.
    const containerAncestors = new Set();

    const adjacentElements = new Set();

    // Compile all elements adjacent to the focus trap containers & lineage.
    for (const container of containers) {
      containerAncestors.add(container);
      let insideShadowRoot =
        typeof ShadowRoot !== 'undefined' &&
        container.getRootNode() instanceof ShadowRoot;
      let current = container;
      while (current) {
        containerAncestors.add(current);

        let parent = current.parentElement;
        let siblings = [];
        if (parent) {
          siblings = parent.children;
        } else if (!parent && insideShadowRoot) {
          siblings = current.getRootNode().children;
          parent = current.getRootNode().host;
          insideShadowRoot =
            typeof ShadowRoot !== 'undefined' &&
            parent.getRootNode() instanceof ShadowRoot;
        }

        // Add all the children, we'll remove container lineage later.
        for (const child of siblings) {
          adjacentElements.add(child);
        }

        current = parent;
      }
    }

    // Multi-container traps may overlap.
    // Remove elements within container lineages.
    containerAncestors.forEach((el) => {
      adjacentElements.delete(el);
    });

    state.adjacentElements = adjacentElements;
  };

  const removeListeners = function () {
    if (!state.active) {
      return;
    }

    doc.removeEventListener('focusin', checkFocusIn, true);
    doc.removeEventListener('mousedown', checkPointerDown, true);
    doc.removeEventListener('touchstart', checkPointerDown, true);
    doc.removeEventListener('click', checkClick, true);
    doc.removeEventListener('keydown', checkTabKey, true);
    doc.removeEventListener('keydown', checkEscapeKey);

    return trap;
  };

  //
  // MUTATION OBSERVER
  //

  const checkDomRemoval = function (mutations) {
    const focusedNode = state.mostRecentlyFocusedNode;
    if (!focusedNode) {
      return;
    }
    const isFocusedNodeRemoved = mutations.some(function (mutation) {
      const removedNodes = Array.from(mutation.removedNodes);
      return removedNodes.some(function (node) {
        return (
          node === focusedNode ||
          (typeof node.contains === 'function' && node.contains(focusedNode))
        );
      });
    });

    // If the currently focused node is removed then browsers will move focus to the
    // <body> element. If this happens, try to move focus back into the trap.
    if (
      isFocusedNodeRemoved &&
      state.containers.some(function (container) {
        return container?.isConnected;
      })
    ) {
      // Refresh tabbable state before resolving initial focus because
      // getInitialFocusNode() may fall back to the first tabbable node in the trap.
      updateTabbableNodes();
      const initialFocusNode = getInitialFocusNode();
      tryFocus(initialFocusNode);
    }
  };

  // Use MutationObserver - if supported - to detect if focused node is removed
  // from the DOM.
  const mutationObserver =
    typeof window !== 'undefined' && 'MutationObserver' in window
      ? new MutationObserver(checkDomRemoval)
      : undefined;

  const updateObservedNodes = function () {
    if (!mutationObserver) {
      return;
    }

    mutationObserver.disconnect();
    if (state.active && !state.paused) {
      state.containers.map(function (container) {
        mutationObserver.observe(container, {
          subtree: true,
          childList: true,
        });
      });
    }
  };

  //
  // TRAP DEFINITION
  //

  trap = {
    get active() {
      return state.active;
    },

    get paused() {
      return state.paused;
    },

    /**
     * True while a cross-document migration started by `migrate()` is waiting
     * for the new container to become focusable (or for its readiness gate).
     */
    get migrating() {
      return state.migration !== undefined;
    },

    activate(activateOptions) {
      if (state.active) {
        return this;
      }

      const activation = {};
      state.activation = activation;
      documentInteractions.set(doc, {});

      const onActivate = getOption(activateOptions, 'onActivate');
      const onPostActivate = getOption(activateOptions, 'onPostActivate');
      const checkCanFocusTrap = getOption(activateOptions, 'checkCanFocusTrap');

      // If a currently-active trap is isolating its subtree, we need to remove
      // that isolation to allow the new trap to find tabbable nodes.
      const preexistingTrap = activeFocusTraps.getActiveTrap(trapStack);
      let revertState = false;
      if (preexistingTrap && !preexistingTrap.paused) {
        // [#1729] method MAY not exist if using `trapStack` option to share stack with older
        //  versions of Focus-trap in the same DOM so use optional chaining here just in case
        //  since this is a trap we may not have created from this instance of the library
        preexistingTrap._setSubtreeIsolation?.(false);
        revertState = true;
        activation.preexistingTrap = preexistingTrap;
        pendingIsolation.set(
          preexistingTrap,
          (pendingIsolation.get(preexistingTrap) || 0) + 1
        );
      }

      try {
        if (!checkCanFocusTrap) {
          updateTabbableNodes();
        }

        state.active = true;
        state.paused = false;
        state.nodeFocusedBeforeActivation = getActiveElement(doc);
        state.activationDocumentUnloaded = false;
        startActivationDocumentUnloadWatch(doc);

        onActivate?.({ trap });

        const finishActivation = () => {
          if (!state.active || state.activation !== activation) {
            return;
          }
          if (checkCanFocusTrap) {
            updateTabbableNodes();
          }

          const afterListeners = () => {
            if (!state.active || state.activation !== activation) {
              return;
            }
            if (!state.paused) {
              trap._setSubtreeIsolation(true);
            }
            updateObservedNodes();
            onPostActivate?.({ trap });
          };

          // NOTE: wait for initial focus node to get focused (whether activation is fully,
          //  partially, or not asynchronous) before we potentially isolate the subtrees
          //  with aria-hidden while focus is still in some other subtree and not yet in
          //  the trap, resulting in some browsers (e.g. Chrome) logging to the console that
          //  they, "Blocked aria-hidden on an element because its descendant retained focus..."
          releasePendingIsolation(activation);
          const listenersPromise = addListeners();
          if (listenersPromise) {
            listenersPromise.then(afterListeners);
          } else {
            afterListeners();
          }
        };

        if (checkCanFocusTrap) {
          checkCanFocusTrap(state.containers.concat()).then(
            finishActivation,
            finishActivation
          );
          return this;
        }

        finishActivation();
      } catch (error) {
        releasePendingIsolation(activation);
        // If our activation throws an exception and the stack hasn't changed,
        // we need to re-enable the prior trap's subtree isolation.
        if (
          preexistingTrap === activeFocusTraps.getActiveTrap(trapStack) &&
          revertState &&
          !pendingIsolation.has(preexistingTrap)
        ) {
          // [#1729] method MAY not exist if using `trapStack` option to share stack with older
          //  versions of Focus-trap in the same DOM so use optional chaining here just in case
          //  since this is a trap we may not have created from this instance of the library
          preexistingTrap._setSubtreeIsolation?.(true);
        }
        throw error;
      }
      return this;
    },

    deactivate(deactivateOptions) {
      if (!state.active) {
        return this;
      }

      const options = {
        onDeactivate: config.onDeactivate,
        onPostDeactivate: config.onPostDeactivate,
        checkCanReturnFocus: config.checkCanReturnFocus,
        ...deactivateOptions,
      };

      clearTimeout(state.delayInitialFocusTimer); // noop if undefined
      state.delayInitialFocusTimer = undefined;
      state.unpausing = undefined; // cancel any unpause still in progress

      // Cancel any cross-document migration still waiting for the new container
      // to become focusable. Its stale continuation is token-guarded and will not
      // re-add listeners or move focus once this state is gone.
      if (state.migration) {
        state.migration.detachUnloadWatch?.();
        state.migration.resolve?.(this);
        state.migration = undefined;
      }

      // Prior to removing this trap from the trapStack, we need to remove any applications of `inert`.
      // This allows the next trap down to update its tabbable nodes properly.
      //
      // If this trap is not top of the stack, don't change any current isolation.
      if (!state.paused) {
        trap._setSubtreeIsolation(false);
      }
      state.alreadySilent.clear();
      removeListeners();
      stopActivationDocumentUnloadWatch();
      state.active = false;
      state.paused = false;
      updateObservedNodes();

      // Automatic parent resumption is part of this interaction. Capture before
      // its callbacks can start a new interaction (including reopening this trap).
      const activation = state.activation;
      const interaction = {};
      documentInteractions.set(doc, interaction);
      activeFocusTraps.deactivateTrap(trapStack, trap);

      // Pending activation has not joined the stack, so unpause did not restore isolation.
      const preexistingTrap = state.activation?.preexistingTrap;
      releasePendingIsolation(state.activation);
      if (
        !pendingIsolation.has(preexistingTrap) &&
        preexistingTrap === activeFocusTraps.getActiveTrap(trapStack) &&
        preexistingTrap?.active &&
        !preexistingTrap.paused
      ) {
        preexistingTrap._setSubtreeIsolation?.(true);
      }

      const onDeactivate = getOption(options, 'onDeactivate');
      const onPostDeactivate = getOption(options, 'onPostDeactivate');
      const checkCanReturnFocus = getOption(options, 'checkCanReturnFocus');
      const delayReturnFocus = getOption(options, 'delayReturnFocus');
      const returnFocus = getOption(
        options,
        'returnFocus',
        'returnFocusOnDeactivate'
      );

      onDeactivate?.({ trap });
      const completeDeactivation = () => {
        if (
          returnFocus &&
          state.activation === activation &&
          documentInteractions.get(doc) === interaction
        ) {
          const returnNode = resolveReturnFocusNode(options);
          // A custom resolver may activate a trap, including this one.
          // Recheck ownership before focusing its returned target.
          if (
            state.activation === activation &&
            documentInteractions.get(doc) === interaction
          ) {
            tryFocus(returnNode);
          }
        }
        onPostDeactivate?.({ trap });
      };

      const finishDeactivation = () => {
        if (delayReturnFocus && returnFocus) {
          delay(completeDeactivation);
        } else {
          completeDeactivation();
        }
      };

      if (returnFocus && checkCanReturnFocus) {
        checkCanReturnFocus(resolveReturnFocusNode(options)).then(
          finishDeactivation,
          finishDeactivation
        );
        return this;
      }

      finishDeactivation();
      return this;
    },

    pause(pauseOptions) {
      if (!state.active) {
        return this;
      }

      state.manuallyPaused = true;

      return this._setPausedState(true, pauseOptions);
    },

    unpause(unpauseOptions) {
      if (!state.active) {
        return this;
      }

      state.manuallyPaused = false;

      if (trapStack[trapStack.length - 1] !== this) {
        return this;
      }

      // Only an unpause that actually resumes this trap starts a new interaction.
      if (state.paused) {
        documentInteractions.set(doc, {});
      }

      return this._setPausedState(false, unpauseOptions);
    },

    updateContainerElements(containerElements) {
      const elementsAsArray = [].concat(containerElements).filter(Boolean);

      state.containers = elementsAsArray.map((element) =>
        typeof element === 'string' ? doc.querySelector(element) : element
      );

      if (config.isolateSubtrees) {
        collectAdjacentElements(state.containers);
      }

      if (state.active) {
        updateTabbableNodes();

        if (!state.paused) {
          trap._setSubtreeIsolation(true);
        }
      }

      updateObservedNodes();

      return this;
    },

    /**
     * Migrates this trap to a new set of containers living in another document
     * (typically a same-origin iframe) without deactivating and recreating the
     * trap. The same trap instance keeps its stack position, activation state,
     * and captured return-focus trigger; only the document-bound machinery
     * moves: event listeners are removed from the old document and installed on
     * the new one, active-element queries and selector resolution use the new
     * document, and deactivation returns focus to the original trigger when it
     * is still connected (with an explicit fallback if its document was unloaded).
     *
     * The old document's interception is suspended synchronously. When a
     * readiness gate is provided (`checkCanFocusTrap` in the migrate options or
     * at creation, mirroring activation), resuming waits for its settlement.
     * Any continuation made stale by a newer migration, by `deactivate()`, or by
     * the target document being unloaded is a no-op: it never reinstalls
     * listeners and never moves focus.
     *
     * @param {HTMLElement|SVGElement|string|Array<HTMLElement|SVGElement|string>|Object} containerElements
     *  New container(s), usually the same panel node(s) after being moved into
     *  the target iframe document. May also be an options bag containing
     *  `containers`/`containerElements`.
     * @param {Object} [migrateOptions]
     * @param {Document} [migrateOptions.document] Explicit target document (also
     *  accepted as the first argument or as `options.document`).
     * @param {(containers: Array<HTMLElement|SVGElement>) => Promise<unknown>} [migrateOptions.checkCanFocusTrap]
     *  Readiness gate; the migration resumes once it settles (resolve or reject).
     * @param {(params: LifecycleParameters) => void} [migrateOptions.onMigrate]
     *  Called immediately after the old interception is suspended and the new
     *  document identity is adopted.
     * @param {(params: LifecycleParameters) => void} [migrateOptions.onPostMigrate]
     *  Called after listeners are installed on the new document and the trap is
     *  resumed (or after the migration is cancelled/skipped while paused).
     * @param {FocusTargetOrFalse} [migrateOptions.returnFocusFallback] Explicit
     *  focus target used on deactivation when the original return target is no
     *  longer connected (its document/iframe was unloaded).
     * @returns {Promise<FocusTrap>} Resolves with this trap once the migration
     *  has resumed or was cancelled. Validation errors are thrown synchronously
     *  before any state changes.
     */
    migrate(containerElements, migrateOptions) {
      const parsed = normalizeMigrateArguments(
        [containerElements, migrateOptions],
        doc
      );
      let nextContainers = parsed.containers;
      const migrateOpts = parsed.options;
      const explicitDoc = parsed.explicitDoc;

      if (nextContainers.length === 0) {
        // `migrate(targetDocument)` (or `migrate()`): the trap's existing
        // container reference(s) were already moved/adopted into the new
        // document by the application, so reuse them.
        nextContainers = state.containers.filter(Boolean);
      }

      // Enforce the single-document invariant BEFORE mutating anything. A
      // mixed-document input throws and leaves the active trap exactly as it was.
      const nextDoc = assertContainersShareDocument(
        nextContainers,
        explicitDoc
      );

      if (!nextDoc || nextContainers.length === 0) {
        throw new Error(
          '`migrate()` requires at least one container element that belongs to a single document'
        );
      }

      const gate = getOption(migrateOpts, 'checkCanFocusTrap');
      const onMigrate = getOption(migrateOpts, 'onMigrate');
      const onPostMigrate = getOption(migrateOpts, 'onPostMigrate');
      const returnFocusFallback = getOption(migrateOpts, 'returnFocusFallback');
      if (returnFocusFallback !== undefined) {
        // Remember the explicit fallback so a later `deactivate()` resolves it
        // even when deactivate options don't repeat it.
        config.returnFocusFallback = returnFocusFallback;
      }

      // An inactive trap has no listeners or interception to move: adopt the new
      // identity/container set immediately so a subsequent activate() binds to
      // the new document. Match updateContainerElements(): tabbable validation
      // happens on activation, not here, so a not-yet-populated container does
      // not make the migration throw.
      if (!state.active) {
        state.containers = nextContainers;
        doc = nextDoc;
        if (config.isolateSubtrees) {
          collectAdjacentElements(state.containers);
        }
        updateObservedNodes();
        onMigrate?.({ trap });
        onPostMigrate?.({ trap });
        return Promise.resolve(this);
      }

      // A previous migration still waiting is superseded. Its own continuation
      // is token-guarded; settle its returned promise so callers don't hang.
      if (state.migration) {
        state.migration.detachUnloadWatch?.();
        state.migration.resolve?.(this);
      }

      const migration = {
        resolve: null,
        reject: null,
        detachUnloadWatch: undefined,
      };
      const migrationPromise = new Promise((resolve, reject) => {
        migration.resolve = resolve;
        migration.reject = reject;
      });
      state.migration = migration;

      // Cancel lifecycle continuations (delayed initial focus / unpause) that
      // could otherwise re-attach listeners or focus against the old document.
      clearTimeout(state.delayInitialFocusTimer);
      state.delayInitialFocusTimer = undefined;
      state.unpausing = undefined;

      // 1) Suspend the original document's interception. `doc` still points at
      //    the old document here, so removeListeners() detaches the right set.
      removeListeners();
      if (state.subtreeIsolated) {
        trap._setSubtreeIsolation(false);
      }
      if (mutationObserver) {
        mutationObserver.disconnect();
      }

      // 2) Switch the trap's document identity and container set. Every closure
      //    below reads the mutable `doc` binding from this point on.
      state.containers = nextContainers;
      doc = nextDoc;

      onMigrate?.({ trap });

      // 3) Watch the target document's browsing context: if its iframe is
      //    unloaded while the readiness gate is pending, invalidate this
      //    migration so the settling result can't install listeners or focus.
      const targetWindow = nextDoc.defaultView || null;
      const handleTargetUnload = () => {
        if (state.migration === migration) {
          state.migration = undefined;
          migration.resolve(this);
        }
      };
      const detachUnloadWatch = () => {
        targetWindow?.removeEventListener?.('pagehide', handleTargetUnload);
        targetWindow?.removeEventListener?.('unload', handleTargetUnload);
      };
      migration.detachUnloadWatch = detachUnloadWatch;
      targetWindow?.addEventListener?.('pagehide', handleTargetUnload);
      targetWindow?.addEventListener?.('unload', handleTargetUnload);

      // `frameElement` is the owning <iframe> for a framed document (null for
      //    the top-level document). After the iframe is removed it is either
      //    detached (jsdom keeps the reference) or the browsing context is gone
      //    (browsers report null); the pagehide/unload watch covers the latter.
      const isTargetDocumentAvailable = () => {
        const frameElement = targetWindow?.frameElement;
        return !frameElement || frameElement.isConnected;
      };

      const completeResume = () => {
        if (state.migration !== migration || !state.active) {
          detachUnloadWatch();
          migration.resolve(this);
          return;
        }

        detachUnloadWatch();

        // The trap may have been paused while migrating (a nested trap took the
        // top of the shared stack, or pause() was called). The normal unpause
        // path re-adds listeners against the new document; don't fight it.
        if (state.paused) {
          updateObservedNodes();
          state.migration = undefined;
          onPostMigrate?.({ trap });
          migration.resolve(this);
          return;
        }

        if (!pendingIsolation.has(trap)) {
          trap._setSubtreeIsolation(true);
        }
        updateObservedNodes();
        state.migration = undefined;
        onPostMigrate?.({ trap });
        migration.resolve(this);
      };

      const finishMigration = () => {
        // Stale wait result: a newer migration replaced the token, deactivate()
        // cleared it, or the target document was unloaded. Do nothing.
        if (state.migration !== migration || !state.active) {
          detachUnloadWatch();
          migration.resolve(this);
          return;
        }

        if (!isTargetDocumentAvailable()) {
          state.migration = undefined;
          detachUnloadWatch();
          migration.resolve(this);
          return;
        }

        try {
          updateTabbableNodes();
        } catch (error) {
          state.migration = undefined;
          detachUnloadWatch();
          migration.reject(error);
          return;
        }

        if (config.isolateSubtrees) {
          collectAdjacentElements(state.containers);
        }

        // Preserve focus on the node the user was interacting with when it
        // travelled with the moved panel; otherwise fall back to the normal
        // initial-focus resolution for the new document/container set.
        let preservedFocusNode;
        const mostRecent = state.mostRecentlyFocusedNode;
        if (
          mostRecent &&
          mostRecent.isConnected &&
          state.containers.some((container) =>
            container.contains(mostRecent)
          ) &&
          isFocusable(mostRecent, config.tabbableOptions)
        ) {
          preservedFocusNode = mostRecent;
        }

        if (state.paused) {
          // Paused during the wait (see completeResume's paused branch).
          detachUnloadWatch();
          updateObservedNodes();
          state.migration = undefined;
          onPostMigrate?.({ trap });
          migration.resolve(this);
          return;
        }

        // Re-install the document listeners (now on the new document) and focus
        // the appropriate node. addListeners() also re-asserts the trap's place
        // in the shared stack, preserving nested pause relationships.
        const listenersPromise = addListeners(preservedFocusNode);
        if (listenersPromise) {
          listenersPromise.then(completeResume, completeResume);
        } else {
          completeResume();
        }
      };

      if (gate) {
        // Wrapping in a microtask also turns a synchronously-throwing gate into
        // a settled rejection, matching activate()'s settle-regardless behavior.
        Promise.resolve()
          .then(() => gate(state.containers.concat()))
          .then(finishMigration, finishMigration);
      } else {
        finishMigration();
      }

      return migrationPromise;
    },
  };

  Object.defineProperties(trap, {
    _isManuallyPaused: {
      value() {
        return state.manuallyPaused;
      },
    },
    _setPausedState: {
      value(paused, options) {
        if (state.paused === paused) {
          return this;
        }

        state.paused = paused;

        if (paused) {
          const onPause = getOption(options, 'onPause');
          const onPostPause = getOption(options, 'onPostPause');
          onPause?.({ trap });

          state.unpausing = undefined; // cancel any unpause still in progress
          removeListeners();
          trap._setSubtreeIsolation(false);
          updateObservedNodes();

          onPostPause?.({ trap });
        } else {
          const onUnpause = getOption(options, 'onUnpause');
          const onPostUnpause = getOption(options, 'onPostUnpause');

          // NOTE: register this unpause __before__ calling `onUnpause()` so that it gets
          //  cancelled if the handler deactivates or pauses the trap
          const unpausing = {};
          state.unpausing = unpausing;

          onUnpause?.({ trap });

          if (state.unpausing !== unpausing) {
            return this; // cancelled by `onUnpause()`
          }

          const finishUnpause = () => {
            if (!state.active || state.paused) {
              return;
            }
            updateTabbableNodes();

            const afterListeners = () => {
              // NOTE: the trap may have been deactivated (and even reactivated), or paused
              //  again, while unpausing (e.g. by a focus handler on the initial focus node)
              //  in which case this unpause has been cancelled and there's nothing to finish
              if (state.unpausing !== unpausing) {
                return;
              }

              // NOTE: don't re-isolate while another trap's activation is still pending
              //  since it needs this trap's isolation removed to find its tabbable nodes;
              //  it gets restored once that activation completes or is cancelled
              if (!pendingIsolation.has(trap)) {
                trap._setSubtreeIsolation(true);
              }
              updateObservedNodes();
              onPostUnpause?.({ trap });
            };

            // NOTE: wait for initial focus node to get focused (whether activation is fully,
            //  partially, or not asynchronous) before we potentially isolate the subtrees
            //  with aria-hidden while focus is still in some other subtree and not yet in
            //  the trap, resulting in some browsers (e.g. Chrome) logging to the console that
            //  they, "Blocked aria-hidden on an element because its descendant retained focus..."
            const listenersPromise = addListeners();
            if (listenersPromise) {
              listenersPromise.then(afterListeners);
            } else {
              afterListeners();
            }
          };

          finishUnpause();
        }

        return this;
      },
    },
    _setSubtreeIsolation: {
      value(isEnabled) {
        if (config.isolateSubtrees) {
          if (state.subtreeIsolated === isEnabled) {
            return;
          }
          state.subtreeIsolated = isEnabled;
          state.adjacentElements.forEach((el) => {
            if (isEnabled) {
              switch (config.isolateSubtrees) {
                case 'aria-hidden':
                  // check both attribute and property to ensure initial state is captured
                  // correctly across different browsers and test environments (like JSDOM)
                  if (
                    el.ariaHidden === 'true' ||
                    el.getAttribute('aria-hidden')?.toLowerCase() === 'true'
                  ) {
                    state.alreadySilent.add(el);
                  }

                  el.setAttribute('aria-hidden', 'true');
                  break;

                default:
                  // check both attribute and property to ensure initial state is captured
                  // correctly across different browsers and test environments (like JSDOM)
                  if (el.inert || el.hasAttribute('inert')) {
                    state.alreadySilent.add(el);
                  }
                  el.setAttribute('inert', true);
                  break;
              }
            } else {
              if (state.alreadySilent.has(el)) {
                // do nothing
              } else {
                switch (config.isolateSubtrees) {
                  case 'aria-hidden':
                    el.removeAttribute('aria-hidden');
                    break;

                  default:
                    el.removeAttribute('inert');
                    break;
                }
              }
            }
          });
        }
      },
    },
  });

  // Alternative names for the explicit cross-document migration operation.
  // The canonical, documented API is `trap.migrate()`; these aliases accept
  // the same arguments and keep the operation discoverable under the other
  // common "move/change document" vocabularies.
  trap.migrateTo = trap.migrate;
  trap.migrateToDocument = trap.migrate;
  trap.migrateContainers = trap.migrate;
  trap.moveTo = trap.migrate;
  trap.moveToDocument = trap.migrate;
  trap.moveContainers = trap.migrate;
  trap.changeDocument = trap.migrate;
  trap.switchDocument = trap.migrate;

  // initialize container elements
  trap.updateContainerElements(elements);

  return trap;
};

export { createFocusTrap };
