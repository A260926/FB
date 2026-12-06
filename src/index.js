// NOTE: separate `:not()` selectors has broader browser support than the newer
//  `:not([inert], [inert] *)` (Feb 2023)
const candidateSelectors = [
  'input:not([inert]):not([inert] *)',
  'select:not([inert]):not([inert] *)',
  'textarea:not([inert]):not([inert] *)',
  'a[href]:not([inert]):not([inert] *)',
  'area[href]:not([inert]):not([inert] *)',
  'button:not([inert]):not([inert] *)',
  '[tabindex]:not(slot):not([inert]):not([inert] *)',
  'audio[controls]:not([inert]):not([inert] *)',
  'video[controls]:not([inert]):not([inert] *)',
  '[contenteditable]:not([contenteditable="false"]):not([inert]):not([inert] *)',
  'details>summary:first-of-type:not([inert]):not([inert] *)',
  'details:not([inert]):not([inert] *)',
];
const candidateSelector = /* #__PURE__ */ candidateSelectors.join(',');

const NoElement = typeof Element === 'undefined';

const matches = NoElement
  ? function () {}
  : Element.prototype.matches ||
    Element.prototype.msMatchesSelector ||
    Element.prototype.webkitMatchesSelector;

const getRootNode =
  !NoElement && Element.prototype.getRootNode
    ? (element) => element?.getRootNode?.()
    : (element) => element?.ownerDocument;

/**
 * Determines if a node is inert or in an inert ancestor.
 * @param {Node} [node]
 * @param {boolean} [lookUp] If true and `node` is not inert, looks up at ancestors to
 *  see if any of them are inert. If false, only `node` itself is considered.
 * @returns {boolean} True if inert itself or by way of being in an inert ancestor.
 *  False if `node` is falsy.
 */
const isInert = function (node, lookUp = true) {
  // CAREFUL: JSDom does not support inert at all, so we can't use the `HTMLElement.inert`
  //  JS API property; we have to check the attribute, which can either be empty or 'true';
  //  if it's `null` (not specified) or 'false', it's an active element
  const inertAtt = node?.getAttribute?.('inert');
  const inert = inertAtt === '' || inertAtt === 'true';

  // NOTE: this could also be handled with `node.matches('[inert], :is([inert] *)')`
  //  if it weren't for `matches()` not being a function on shadow roots; the following
  //  code works for any kind of node
  const result =
    inert ||
    (lookUp &&
      node &&
      // closest does not exist on shadow roots, so we fall back to a manual
      // lookup upward, in case it is not defined.
      (typeof node.closest === 'function'
        ? node.closest('[inert]')
        : isInert(node.parentNode)));

  return result;
};

/**
 * Determines if a node's content is editable.
 * @param {Element} [node]
 * @returns True if it's content-editable; false if it's not or `node` is falsy.
 */
const isContentEditable = function (node) {
  // CAREFUL: JSDom does not support the `HTMLElement.isContentEditable` API so we have
  //  to use the case-insensitive attribute directly: empty, 'true', and 'plaintext-only'
  //  are editable states; `null` (not specified) and 'false' are not.
  const attValue = node?.getAttribute?.('contenteditable')?.toLowerCase();
  return (
    attValue === '' || attValue === 'true' || attValue === 'plaintext-only'
  );
};

/**
 * @param {Element} el container to check in
 * @param {boolean} includeContainer add container to check
 * @param {(node: Element) => boolean} filter filter candidates
 * @returns {Element[]}
 */
const getCandidates = function (el, includeContainer, filter) {
  // even if `includeContainer=false`, we still have to check it for inertness because
  //  if it's inert (either by itself or via its parent), then all its children are inert
  if (isInert(el)) {
    return [];
  }

  let candidates = Array.prototype.slice.apply(
    el.querySelectorAll(candidateSelector)
  );
  if (includeContainer && matches.call(el, candidateSelector)) {
    candidates.unshift(el);
  }
  candidates = candidates.filter(filter);
  return candidates;
};

/**
 * @callback GetShadowRoot
 * @param {Element} element to check for shadow root
 * @returns {ShadowRoot|boolean} ShadowRoot if available or boolean indicating if a shadowRoot is attached but not available.
 */

/**
 * @callback ShadowRootFilter
 * @param {Element} shadowHostNode the element which contains shadow content
 * @returns {boolean} true if a shadow root could potentially contain valid candidates.
 */

/**
 * @typedef {Object} CandidateScope
 * @property {Element} scopeParent contains inner candidates
 * @property {Element[]} candidates list of candidates found in the scope parent
 */

/**
 * @typedef {Object} IterativeOptions
 * @property {GetShadowRoot|boolean} getShadowRoot true if shadow support is enabled; falsy if not;
 *  if a function, implies shadow support is enabled and either returns the shadow root of an element
 *  or a boolean stating if it has an undisclosed shadow root
 * @property {(node: Element) => boolean} filter filter candidates
 * @property {boolean} flatten if true then result will flatten any CandidateScope into the returned list
 * @property {ShadowRootFilter} shadowRootFilter filter shadow roots;
 */

/**
 * @param {Element[]} elements list of element containers to match candidates from
 * @param {boolean} includeContainer add container list to check
 * @param {IterativeOptions} options
 * @returns {Array.<Element|CandidateScope>}
 */
const getCandidatesIteratively = function (
  elements,
  includeContainer,
  options
) {
  const candidates = [];
  const elementsToCheck = Array.from(elements);
  while (elementsToCheck.length) {
    const element = elementsToCheck.shift();
    if (isInert(element, false)) {
      // no need to look up since we're drilling down
      // anything inside this container will also be inert
      continue;
    }

    if (element.tagName === 'SLOT') {
      // add shadow dom slot scope (slot itself cannot be focusable)
      const assigned = element.assignedElements();
      const content = assigned.length ? assigned : element.children;
      const nestedCandidates = getCandidatesIteratively(content, true, options);
      if (options.flatten) {
        candidates.push(...nestedCandidates);
      } else {
        candidates.push({
          scopeParent: element,
          candidates: nestedCandidates,
        });
      }
    } else {
      // check candidate element
      const validCandidate = matches.call(element, candidateSelector);
      if (
        validCandidate &&
        options.filter(element) &&
        (includeContainer || !elements.includes(element))
      ) {
        candidates.push(element);
      }

      // iterate over shadow content if possible
      const shadowRoot =
        element.shadowRoot ||
        // check for an undisclosed shadow
        (typeof options.getShadowRoot === 'function' &&
          options.getShadowRoot(element));

      // no inert look up because we're already drilling down and checking for inertness
      //  on the way down, so all containers to this root node should have already been
      //  vetted as non-inert
      const validShadowRoot =
        !isInert(shadowRoot, false) &&
        (!options.shadowRootFilter || options.shadowRootFilter(element));

      if (shadowRoot && validShadowRoot) {
        // add shadow dom scope IIF a shadow root node was given; otherwise, an undisclosed
        //  shadow exists, so look at light dom children as fallback BUT create a scope for any
        //  child candidates found because they're likely slotted elements (elements that are
        //  children of the web component element (which has the shadow), in the light dom, but
        //  slotted somewhere _inside_ the undisclosed shadow) -- the scope is created below,
        //  _after_ we return from this recursive call
        const nestedCandidates = getCandidatesIteratively(
          shadowRoot === true ? element.children : shadowRoot.children,
          true,
          options
        );

        if (options.flatten) {
          candidates.push(...nestedCandidates);
        } else {
          candidates.push({
            scopeParent: element,
            candidates: nestedCandidates,
          });
        }
      } else {
        // there's not shadow so just dig into the element's (light dom) children
        //  __without__ giving the element special scope treatment
        elementsToCheck.unshift(...element.children);
      }
    }
  }
  return candidates;
};

/**
 * @private
 * Determines if the node has an explicitly specified `tabindex` attribute.
 * @param {HTMLElement} node
 * @returns {boolean} True if so; false if not.
 */
const hasTabIndex = function (node) {
  return !isNaN(parseInt(node.getAttribute('tabindex'), 10));
};

/**
 * Determine the tab index of a given node.
 * @param {HTMLElement} node
 * @returns {number} Tab order (negative, 0, or positive number).
 * @throws {Error} If `node` is falsy.
 */
const getTabIndex = function (node) {
  if (!node) {
    throw new Error('No node provided');
  }

  if (node.tabIndex < 0) {
    // in Chrome, <details/>, <audio controls/> and <video controls/> elements get a default
    // `tabIndex` of -1 when the 'tabindex' attribute isn't specified in the DOM,
    // yet they are still part of the regular tab order; in FF, they get a default
    // `tabIndex` of 0; since Chrome still puts those elements in the regular tab
    // order, consider their tab index to be 0.
    // Also browsers do not return `tabIndex` correctly for contentEditable nodes;
    // so if they don't have a tabindex attribute specifically set, assume it's 0.
    if (
      (/^(AUDIO|VIDEO|DETAILS)$/.test(node.tagName) ||
        isContentEditable(node)) &&
      !hasTabIndex(node)
    ) {
      return 0;
    }
  }

  return node.tabIndex;
};

/**
 * Determine the tab index of a given node __for sort order purposes__.
 * @param {HTMLElement} node
 * @param {boolean} [isScope] True for a custom element with shadow root or slot that, by default,
 *  has tabIndex -1, but needs to be sorted by document order in order for its content to be
 *  inserted into the correct sort position.
 * @returns {number} Tab order (negative, 0, or positive number).
 */
const getSortOrderTabIndex = function (node, isScope) {
  const tabIndex = getTabIndex(node);

  if (tabIndex < 0 && isScope && !hasTabIndex(node)) {
    return 0;
  }

  return tabIndex;
};

const sortOrderedTabbables = function (a, b) {
  return a.tabIndex === b.tabIndex
    ? a.documentOrder - b.documentOrder
    : a.tabIndex - b.tabIndex;
};

const isInput = function (node) {
  return node.tagName === 'INPUT';
};

const isHiddenInput = function (node) {
  return isInput(node) && node.type === 'hidden';
};

const isDetailsWithSummary = function (node) {
  const r =
    node.tagName === 'DETAILS' &&
    Array.prototype.slice
      .apply(node.children)
      .some((child) => child.tagName === 'SUMMARY');
  return r;
};

const getCheckedRadio = function (nodes, form) {
  for (let i = 0; i < nodes.length; i++) {
    if (nodes[i].checked && nodes[i].form === form) {
      return nodes[i];
    }
  }
};

const isTabbableRadio = function (node) {
  if (!node.name) {
    return true;
  }
  const radioScope = node.form || getRootNode(node);
  const queryRadios = function (name) {
    return radioScope.querySelectorAll(
      'input[type="radio"][name="' + name + '"]'
    );
  };

  let radioSet;
  if (
    typeof window !== 'undefined' &&
    typeof window.CSS !== 'undefined' &&
    typeof window.CSS.escape === 'function'
  ) {
    radioSet = queryRadios(window.CSS.escape(node.name));
  } else {
    try {
      radioSet = queryRadios(node.name);
    } catch (err) {
      // eslint-disable-next-line no-console
      console.error(
        'Looks like you have a radio button with a name attribute containing invalid CSS selector characters and need the CSS.escape polyfill: %s',
        err.message
      );
      return false;
    }
  }

  const checked = getCheckedRadio(radioSet, node.form);
  return !checked || checked === node;
};

const isRadio = function (node) {
  return isInput(node) && node.type === 'radio';
};

const isNonTabbableRadio = function (node) {
  return isRadio(node) && !isTabbableRadio(node);
};

const isZeroArea = function (node) {
  const { width, height } = node.getBoundingClientRect();
  return width === 0 && height === 0;
};
const isHidden = function (node, { displayCheck, getShadowRoot }) {
  if (displayCheck === 'full-native') {
    if ('checkVisibility' in node) {
      // Chrome >= 105, Edge >= 105, Firefox >= 106, Safari >= 17.4
      // @see https://developer.mozilla.org/en-US/docs/Web/API/Element/checkVisibility#browser_compatibility
      const visible = node.checkVisibility({
        // Checking opacity might be desirable for some use cases, but natively,
        // opacity zero elements _are_ focusable and tabbable.
        checkOpacity: false,
        opacityProperty: false,

        contentVisibilityAuto: true,
        visibilityProperty: true,
        // This is an alias for `visibilityProperty`. Contemporary browsers
        // support both. However, this alias has wider browser support (Chrome
        // >= 105 and Firefox >= 106, vs. Chrome >= 121 and Firefox >= 122), so
        // we include it anyway.
        checkVisibilityCSS: true,
      });
      return !visible;
    }
    // Fall through to manual visibility checks
  }

  // NOTE: visibility will be `undefined` if node is detached from the document
  //  (see notes about this further down), which means we will consider it visible
  //  (this is legacy behavior from a very long way back)
  // NOTE: we check this regardless of `displayCheck="none"` because this is a
  //  _visibility_ check, not a _display_ check
  const { visibility } = getComputedStyle(node);
  if (visibility === 'hidden' || visibility === 'collapse') {
    return true;
  }

  const isDirectSummary = matches.call(node, 'details>summary:first-of-type');
  const nodeUnderDetails = isDirectSummary ? node.parentElement : node;
  if (matches.call(nodeUnderDetails, 'details:not([open]) *')) {
    return true;
  }

  if (
    !displayCheck ||
    displayCheck === 'full' ||
    // full-native can run this branch when it falls through in case
    // Element#checkVisibility is unsupported
    displayCheck === 'full-native' ||
    displayCheck === 'legacy-full'
  ) {
    if (typeof getShadowRoot === 'function') {
      // figure out if we should consider the node to be in an undisclosed shadow and use the
      //  'non-zero-area' fallback
      const originalNode = node;
      while (node) {
        const parentElement = node.parentElement;
        const rootNode = getRootNode(node);
        if (
          parentElement &&
          !parentElement.shadowRoot &&
          getShadowRoot(parentElement) === true // check if there's an undisclosed shadow
        ) {
          // node has an undisclosed shadow which means we can only treat it as a black box, so we
          //  fall back to a non-zero-area test
          return isZeroArea(node);
        } else if (node.assignedSlot) {
          // iterate up slot
          node = node.assignedSlot;
        } else if (!parentElement && rootNode !== node.ownerDocument) {
          // cross shadow boundary
          node = rootNode.host;
        } else {
          // iterate up normal dom
          node = parentElement;
        }
      }

      node = originalNode;
    }
    // else, `getShadowRoot` might be true, but all that does is enable shadow DOM support
    //  (i.e. it does not also presume that all nodes might have undisclosed shadows); or
    //  it might be a falsy value, which means shadow DOM support is disabled

    // Since we didn't find it sitting in an undisclosed shadow (or shadows are disabled)
    //  now we can just test to see if it would normally be visible or not, provided it's
    //  attached to the main document.
    // NOTE: We must consider case where node is inside a shadow DOM and given directly to
    //  `isTabbable()` or `isFocusable()` -- regardless of `getShadowRoot` option setting.

    if (node.isConnected) {
      // this works wherever the node is: if there's at least one client rect, it's
      //  somehow displayed; it also covers the CSS 'display: contents' case where the
      //  node itself is hidden in place of its contents; and there's no need to search
      //  up the hierarchy either
      return !node.getClientRects().length;
    }

    // Else, the node isn't attached to the document, which means the `getClientRects()`
    //  API will __always__ return zero rects (this can happen, for example, if React
    //  is used to render nodes onto a detached tree, as confirmed in this thread:
    //  https://github.com/facebook/react/issues/9117#issuecomment-284228870)
    //
    // It also means that even window.getComputedStyle(node).display will return `undefined`
    //  because styles are only computed for nodes that are in the document.
    //
    // NOTE: THIS HAS BEEN THE CASE FOR YEARS. It is not new, nor is it caused by tabbable
    //  somehow. Though it was never stated officially, anyone who has ever used tabbable
    //  APIs on nodes in detached containers has actually implicitly used tabbable in what
    //  was later (as of v5.2.0 on Apr 9, 2021) called `displayCheck="none"` mode -- essentially
    //  considering __everything__ to be visible because of the innability to determine styles.
    //
    // v6.0.0: As of this major release, the default 'full' option __no longer treats detached
    //  nodes as visible with the 'none' fallback.__
    if (displayCheck !== 'legacy-full') {
      return true; // hidden
    }
    // else, fallback to 'none' mode and consider the node visible
  } else if (displayCheck === 'non-zero-area') {
    // NOTE: Even though this tests that the node's client rect is non-zero to determine
    //  whether it's displayed, and that a detached node will __always__ have a zero-area
    //  client rect, we don't special-case for whether the node is attached or not. In
    //  this mode, we do want to consider nodes that have a zero area to be hidden at all
    //  times, and that includes attached or not.
    return isZeroArea(node);
  }

  // visible, as far as we can tell, or per current `displayCheck=none` mode, we assume
  //  it's visible
  return false;
};

// form fields (nested) inside a disabled fieldset are not focusable/tabbable
//  unless they are in the _first_ <legend> element of the top-most disabled
//  fieldset
const isDisabledFromFieldset = function (node) {
  if (/^(INPUT|BUTTON|SELECT|TEXTAREA)$/.test(node.tagName)) {
    let parentNode = node.parentElement;
    // check if `node` is contained in a disabled <fieldset>
    while (parentNode) {
      if (parentNode.tagName === 'FIELDSET' && parentNode.disabled) {
        // look for the first <legend> among the children of the disabled <fieldset>
        for (let i = 0; i < parentNode.children.length; i++) {
          const child = parentNode.children.item(i);
          // when the first <legend> (in document order) is found
          if (child.tagName === 'LEGEND') {
            // if its parent <fieldset> is not nested in another disabled <fieldset>,
            // return whether `node` is a descendant of its first <legend>
            return matches.call(parentNode, 'fieldset[disabled] *')
              ? true
              : !child.contains(node);
          }
        }
        // the disabled <fieldset> containing `node` has no <legend>
        return true;
      }
      parentNode = parentNode.parentElement;
    }
  }

  // else, node's tabbable/focusable state should not be affected by a fieldset's
  //  enabled/disabled state
  return false;
};

const isNodeMatchingSelectorFocusable = function (options, node) {
  if (
    node.disabled ||
    isHiddenInput(node) ||
    isHidden(node, options) ||
    // For a details element with a summary, the summary element gets the focus
    isDetailsWithSummary(node) ||
    isDisabledFromFieldset(node)
  ) {
    return false;
  }
  return true;
};

const isNodeMatchingSelectorTabbable = function (options, node) {
  if (
    isNonTabbableRadio(node) ||
    getTabIndex(node) < 0 ||
    !isNodeMatchingSelectorFocusable(options, node)
  ) {
    return false;
  }
  return true;
};

const isShadowRootTabbable = function (shadowHostNode) {
  const tabIndex = parseInt(shadowHostNode.getAttribute('tabindex'), 10);
  if (isNaN(tabIndex) || tabIndex >= 0) {
    return true;
  }
  // If a custom element has an explicit negative tabindex,
  // browsers will not allow tab targeting said element's children.
  return false;
};

/**
 * @param {Array.<Element|CandidateScope>} candidates
 * @returns Element[]
 */
const sortByOrder = function (candidates) {
  const regularTabbables = [];
  const orderedTabbables = [];
  candidates.forEach(function (item, i) {
    const isScope = !!item.scopeParent;
    const element = isScope ? item.scopeParent : item;
    const candidateTabindex = getSortOrderTabIndex(element, isScope);
    const elements = isScope ? sortByOrder(item.candidates) : element;
    if (candidateTabindex === 0) {
      isScope
        ? regularTabbables.push(...elements)
        : regularTabbables.push(element);
    } else {
      orderedTabbables.push({
        documentOrder: i,
        tabIndex: candidateTabindex,
        item: item,
        isScope: isScope,
        content: elements,
      });
    }
  });

  return orderedTabbables
    .sort(sortOrderedTabbables)
    .reduce((acc, sortable) => {
      sortable.isScope
        ? acc.push(...sortable.content)
        : acc.push(sortable.content);
      return acc;
    }, [])
    .concat(regularTabbables);
};

const tabbable = function (container, options) {
  options = options || {};

  let candidates;
  if (options.getShadowRoot) {
    candidates = getCandidatesIteratively(
      [container],
      options.includeContainer,
      {
        filter: isNodeMatchingSelectorTabbable.bind(null, options),
        flatten: false,
        getShadowRoot: options.getShadowRoot,
        shadowRootFilter: isShadowRootTabbable,
      }
    );
  } else {
    candidates = getCandidates(
      container,
      options.includeContainer,
      isNodeMatchingSelectorTabbable.bind(null, options)
    );
  }
  return sortByOrder(candidates);
};

const focusable = function (container, options) {
  options = options || {};

  let candidates;
  if (options.getShadowRoot) {
    candidates = getCandidatesIteratively(
      [container],
      options.includeContainer,
      {
        filter: isNodeMatchingSelectorFocusable.bind(null, options),
        flatten: true,
        getShadowRoot: options.getShadowRoot,
      }
    );
  } else {
    candidates = getCandidates(
      container,
      options.includeContainer,
      isNodeMatchingSelectorFocusable.bind(null, options)
    );
  }

  return candidates;
};

const isTabbable = function (node, options) {
  options = options || {};
  if (!node) {
    throw new Error('No node provided');
  }
  if (matches.call(node, candidateSelector) === false) {
    return false;
  }
  return isNodeMatchingSelectorTabbable(options, node);
};

const focusableCandidateSelector = /* #__PURE__ */ candidateSelectors
  .concat('iframe:not([inert]):not([inert] *)')
  .join(',');

const isFocusable = function (node, options) {
  options = options || {};
  if (!node) {
    throw new Error('No node provided');
  }
  if (matches.call(node, focusableCandidateSelector) === false) {
    return false;
  }
  return isNodeMatchingSelectorFocusable(options, node);
};

// ---------------------------------------------------------------------------
// Lifecycle-aware tabbable navigation index
// ---------------------------------------------------------------------------

const hasMutationObserver = typeof MutationObserver !== 'undefined';

const navigationMutationObserverConfig = {
  childList: true,
  subtree: true,
  attributes: true,
};

const navigationDocumentObserverConfig = {
  childList: true,
  subtree: true,
};

/**
 * A cached collection unit.
 *
 * Every unit owns one "collection root" and the raw, unsorted candidate tree
 * produced by walking that root's element list. Units correspond to:
 *  - the navigation container's light tree (`container`),
 *  - an accessible shadow root (`shadow`),
 *  - the light children of a host with an undisclosed shadow (`shadow-light`),
 *  - the assigned/fallback content of a `<slot>` (`slot`).
 *
 * A unit's `raw` array is mutated in place on recollect so that parent scope
 * objects keep referencing the same live array.
 */
class NavigationUnit {
  /**
   * @param {'container'|'shadow'|'shadow-light'|'slot'} kind
   * @param {Node} key node that identifies the root (for counts/observation)
   * @param {() => Array<Element>} resolveElements element list to walk
   * @param {boolean} includeContainer whether the first element may be a candidate
   */
  constructor(kind, key, resolveElements, includeContainer) {
    this.kind = kind;
    this.key = key;
    this.resolveElements = resolveElements;
    this.includeContainer = includeContainer;
    this.raw = [];
    this.dirty = true;
  }
}

/**
 * A lifecycle-aware index of the tabbable nodes within `container`, kept in
 * real Tab order.
 *
 * The ordered list produced by the index is always the same list a single
 * `tabbable(container, options)` call would return: the same candidate rules,
 * the same slot/shadow traversal and the same tab-index sort.
 *
 * DOM changes are tracked with a `MutationObserver` (observing the container,
 * every accessible shadow root and the owner document for disconnects) plus
 * `slotchange` listeners on every discovered slot. Records are mapped to the
 * affected collection units so that a mutation only recollects the invalidated
 * root; clean units (and therefore unaffected shadow subtrees) are never
 * re-queried. Same-round mutations are coalesced into one batched refresh, and
 * every navigation reconciles pending invalidations before reading the index.
 */
class TabbableNavigationIndex {
  /**
   * @param {Element} container root element to index
   * @param {Object} [options] same options as `tabbable` plus index options
   * @param {'full'|'full-native'|'legacy-full'|'non-zero-area'|'none'} [options.displayCheck]
   * @param {boolean|((node: Element) => ShadowRoot|boolean|undefined)} [options.getShadowRoot]
   * @param {boolean} [options.includeContainer] include the container itself
   * @param {boolean} [options.wrap=false] wrap around at the first/last item
   * @param {(root: Node, kind: string, collectionCount: number) => void} [options.onRootCollect]
   *  telemetry hook called after each per-root candidate collection
   */
  constructor(container, options) {
    if (!container || container.nodeType !== 1) {
      throw new Error(
        'A tabbable navigation index requires an Element container'
      );
    }

    this._container = container;
    this._options = options || {};
    this._shadowTraversal = Boolean(this._options.getShadowRoot);

    this._rootUnit = new NavigationUnit(
      'container',
      container,
      () => [container],
      Boolean(this._options.includeContainer)
    );

    /** @type {Map<Node, NavigationUnit>} */
    this._unitsByKey = new Map();
    this._unitsByKey.set(container, this._rootUnit);

    /** @type {Set<NavigationUnit>} */
    this._slotUnits = new Set();

    /** @type {WeakSet<ShadowRoot>} */
    this._observedShadowRoots = new WeakSet();

    /** @type {Array<{ target: EventTarget, type: string, handler: Function }>} */
    this._listeners = [];

    /** Per-root candidate collection counts (keyed by collection root node). */
    this._collectionCounts = new Map();

    this._items = [];
    this._current = null;
    this._currentIndex = -1;
    this._disposed = false;
    this._refreshScheduled = false;
    // Attachment state of the container. A disconnect/reconnect changes the
    // visibility/attachment result of EVERY cached fragment, so a transition
    // forces a full invalidation instead of reusing clean child units.
    this._wasConnected = Boolean(container.isConnected);

    this._handleMutationRecords = this._handleMutationRecords.bind(this);
    this._handleSlotChange = this._handleSlotChange.bind(this);
    this._flushScheduledRefresh = this._flushScheduledRefresh.bind(this);

    this._observer = hasMutationObserver
      ? new MutationObserver(this._handleMutationRecords)
      : null;

    // Build the initial index with one complete collection pass.
    this._reconcile();
    this._startObserving();
  }

  /**
   * The current ordered array of tabbable nodes (the same order as
   * `tabbable(container, options)`). The array is the index's live result and
   * is replaced on refresh; do not mutate it.
   * @returns {Element[]}
   */
  getItems() {
    return this._items;
  }

  /** @returns {Element[]} */
  get items() {
    return this._items;
  }

  /**
   * The node the cursor most recently returned, or `null` before the first
   * navigation / when the index is empty.
   * @returns {Element|null}
   */
  get current() {
    return this._current;
  }

  /**
   * The cursor's position in the latest ordering. When the current node has been
   * removed from the index, this retains its last position and is used to
   * locate its successor.
   * @returns {number}
   */
  get currentIndex() {
    return this._currentIndex;
  }

  /**
   * Per-root candidate collection counts recorded by this index. Useful for
   * verifying that unchanged shadow subtrees are not re-collected.
   * @returns {Map<Node, number>}
   */
  getCollectionCounts() {
    return this._collectionCounts;
  }

  /** @returns {Map<Node, number>} */
  get collectionCounts() {
    return this._collectionCounts;
  }

  /**
   * Reconcile any invalidated collection scopes and rebuild the ordered list.
   * Dirty scopes are recollected individually; clean roots are reused and
   * only the existing candidates are globally re-sorted.
   *
   * This is also called by `next()`/`previous()` so that pending batched
   * invalidations are committed before a navigation reads the index.
   * @returns {TabbableNavigationIndex}
   */
  refresh() {
    this._assertNotDisposed();

    // Environments without MutationObserver cannot track invalidation
    // asynchronously, so a refresh performs a complete rebuild there.
    if (!this._observer) {
      this._markAllUnitsDirty();
    } else {
      this._checkConnectionTransition();
    }

    this._reconcile();
    return this;
  }

  /**
   * Detect a container disconnect/reconnect (which can change the tabbability
   * of every cached candidate via attachment/visibility checks) and invalidate
   * all scopes in that case. The check itself is an O(1) native property read
   * and does not collect candidates.
   * @private
   */
  _checkConnectionTransition() {
    const connected = Boolean(this._container.isConnected);
    if (connected !== this._wasConnected) {
      this._wasConnected = connected;
      this._markAllUnitsDirty();
    }
  }

  /**
   * Return the next tabbable node in real Tab order and move the cursor to it.
   *
   * With no current cursor, returns the first node. At the end of the index
   * (and unless `wrap: true`), returns `null` and keeps the cursor at the last
   * position. If the current node was deleted or became non-tabbable, its last
   * position is used to locate the successor that now occupies that slot; the
   * stale node itself is never returned.
   * @returns {Element|null}
   */
  next() {
    this._assertNotDisposed();
    this.refresh();

    const items = this._items;
    if (items.length === 0) {
      this._current = null;
      this._currentIndex = -1;
      return null;
    }

    const currentInItems = this._current ? items.indexOf(this._current) : -1;

    let targetIndex;
    if (currentInItems !== -1) {
      targetIndex = currentInItems + 1;
    } else if (this._current) {
      // The previous current disappeared from the index: its last slot now
      // holds the successor (or a later node after a shrink).
      targetIndex = this._currentIndex;
    } else {
      targetIndex = 0;
    }

    if (targetIndex >= items.length) {
      if (this._options.wrap) {
        targetIndex = 0;
      } else {
        // Reached the end: do not move the cursor past the last item.
        return null;
      }
    }
    if (targetIndex < 0) {
      targetIndex = 0;
    }

    const node = items[targetIndex];
    this._current = node;
    this._currentIndex = targetIndex;
    return node;
  }

  /**
   * Return the previous tabbable node in real Tab order and move the cursor to
   * it. Symmetric to {@link TabbableNavigationIndex#next}.
   * @returns {Element|null}
   */
  previous() {
    this._assertNotDisposed();
    this.refresh();

    const items = this._items;
    if (items.length === 0) {
      this._current = null;
      this._currentIndex = -1;
      return null;
    }

    const currentInItems = this._current ? items.indexOf(this._current) : -1;

    let targetIndex;
    if (currentInItems !== -1) {
      targetIndex = currentInItems - 1;
    } else if (this._current) {
      // The previous current disappeared: step back from its last slot.
      targetIndex = this._currentIndex - 1;
    } else {
      // No cursor yet: the cursor sits before the first item.
      targetIndex = -1;
    }

    if (targetIndex < 0) {
      if (this._options.wrap) {
        targetIndex = items.length - 1;
      } else {
        // Reached the beginning without moving the cursor.
        return null;
      }
    }
    if (targetIndex >= items.length) {
      targetIndex = items.length - 1;
    }

    const node = items[targetIndex];
    this._current = node;
    this._currentIndex = targetIndex;
    return node;
  }

  /**
   * Disconnect the MutationObserver, remove every `slotchange` listener and
   * release all cached units. The index must not be used after disposal.
   * @returns {void}
   */
  dispose() {
    if (this._disposed) {
      return;
    }
    this._disposed = true;
    this._refreshScheduled = false;

    if (this._observer) {
      this._observer.disconnect();
    }
    for (let i = 0; i < this._listeners.length; i += 1) {
      const listener = this._listeners[i];
      listener.target.removeEventListener(listener.type, listener.handler);
    }
    this._listeners.length = 0;

    this._unitsByKey.clear();
    this._slotUnits.clear();
    this._collectionCounts.clear();
    this._observedShadowRoots = new WeakSet();

    this._items = [];
    this._current = null;
    this._currentIndex = -1;
  }

  /** @private */
  _assertNotDisposed() {
    if (this._disposed) {
      throw new Error('Cannot use a disposed tabbable navigation index');
    }
  }

  /** @private */
  _addListener(target, type, handler) {
    target.addEventListener(type, handler);
    this._listeners.push({ target, type, handler });
  }

  /** @private */
  _startObserving() {
    if (!this._observer) {
      return;
    }
    this._observer.observe(this._container, navigationMutationObserverConfig);

    // Observe the owner document structurally so disconnecting/moving the
    // container itself (a mutation whose target is its parent) is detected.
    const ownerDocument = this._container.ownerDocument;
    if (ownerDocument) {
      this._observer.observe(ownerDocument, navigationDocumentObserverConfig);
    }
  }

  /** @private */
  _observeShadowRoot(shadowRoot) {
    if (!this._observer || this._observedShadowRoots.has(shadowRoot)) {
      return;
    }
    this._observedShadowRoots.add(shadowRoot);
    this._observer.observe(shadowRoot, navigationMutationObserverConfig);
  }

  /**
   * @private
   * @param {'container'|'shadow'|'shadow-light'|'slot'} kind
   * @param {Node} key
   * @param {() => Array<Element>} resolveElements
   * @param {boolean} includeContainer
   * @returns {NavigationUnit}
   */
  _getOrCreateUnit(kind, key, resolveElements, includeContainer) {
    const existing = this._unitsByKey.get(key);
    if (existing && existing.kind === kind) {
      return existing;
    }

    const unit = new NavigationUnit(
      kind,
      key,
      resolveElements,
      includeContainer
    );
    this._unitsByKey.set(key, unit);

    if (kind === 'slot') {
      this._slotUnits.add(unit);
      this._addListener(key, 'slotchange', this._handleSlotChange);
    }

    return unit;
  }

  /** @private */
  _markAllUnitsDirty() {
    this._rootUnit.dirty = true;
    this._unitsByKey.forEach((unit) => {
      unit.dirty = true;
    });
  }

  /** @private */
  _markAllSlotUnitsDirty() {
    this._slotUnits.forEach((unit) => {
      unit.dirty = true;
    });
  }

  /** @private */
  _scheduleBatchRefresh() {
    if (this._disposed || this._refreshScheduled) {
      return;
    }
    this._refreshScheduled = true;
    if (typeof queueMicrotask === 'function') {
      queueMicrotask(this._flushScheduledRefresh);
    } else {
      Promise.resolve().then(this._flushScheduledRefresh);
    }
  }

  /** @private */
  _flushScheduledRefresh() {
    this._refreshScheduled = false;
    if (this._disposed) {
      return;
    }
    this.refresh();
  }

  /**
   * @private
   * @param {MutationRecord[]} records
   */
  _handleMutationRecords(records) {
    if (this._disposed) {
      return;
    }
    for (let i = 0; i < records.length; i += 1) {
      this._markRecordDirty(records[i]);
    }
    this._scheduleBatchRefresh();
  }

  /** @private */
  _handleSlotChange(event) {
    if (this._disposed) {
      return;
    }
    const unit = this._unitsByKey.get(event.target);
    if (unit && unit.kind === 'slot') {
      unit.dirty = true;
    }
    this._scheduleBatchRefresh();
  }

  /**
   * Map a mutation record to the collection unit(s) whose cached fragment is
   * invalidated.
   * @private
   * @param {MutationRecord} record
   */
  _markRecordDirty(record) {
    const target = record.target;

    // The mutation target is itself a registered collection root (the
    // container, a shadow root or a slot element).
    const exactUnit = this._unitsByKey.get(target);
    if (exactUnit) {
      exactUnit.dirty = true;
      if (
        exactUnit.kind === 'slot' &&
        record.type === 'attributes' &&
        record.attributeName === 'name'
      ) {
        // Renaming a slot reassigns light nodes across slots.
        this._markAllSlotUnitsDirty();
      }
      return;
    }

    // A descendant target maps to its containing root node: a shadow root for
    // shadow-tree mutations, the owner document for light-DOM mutations.
    let rootNode;
    try {
      rootNode =
        typeof target.getRootNode === 'function' ? target.getRootNode() : null;
    } catch (err) {
      rootNode = null;
    }

    if (rootNode) {
      const rootUnit = this._unitsByKey.get(rootNode);
      if (rootUnit) {
        rootUnit.dirty = true;
        return;
      }
    }

    // Light-DOM / document-level mutation: the container walk owns this tree.
    this._rootUnit.dirty = true;

    // Slot assignment changes when a light node's `slot` attribute changes or
    // when nodes are inserted/removed in the light tree; refresh every slot
    // fragment so reassignment is picked up even before `slotchange` fires.
    if (
      record.type === 'childList' ||
      (record.type === 'attributes' && record.attributeName === 'slot')
    ) {
      this._markAllSlotUnitsDirty();
    }
  }

  /** @private */
  _recordCollection(unit) {
    const count = (this._collectionCounts.get(unit.key) || 0) + 1;
    this._collectionCounts.set(unit.key, count);
    if (typeof this._options.onRootCollect === 'function') {
      this._options.onRootCollect(unit.key, unit.kind, count);
    }
  }

  /**
   * Commit a freshly collected raw fragment into a unit, keeping the unit's
   * array identity stable for parent scopes.
   * @private
   * @param {NavigationUnit} unit
   * @param {Array<Element|{scopeParent: Element, candidates: Array}>} nextRaw
   */
  _commitRaw(unit, nextRaw) {
    unit.raw.length = 0;
    for (let i = 0; i < nextRaw.length; i += 1) {
      unit.raw.push(nextRaw[i]);
    }
    unit.dirty = false;
    this._recordCollection(unit);
  }

  /**
   * Collect the simple (non-shadow) container root using the same query path
   * as the static `tabbable()` API.
   * @private
   */
  _collectSimpleRoot() {
    const raw = getCandidates(
      this._container,
      this._options.includeContainer,
      isNodeMatchingSelectorTabbable.bind(null, this._options)
    );
    this._commitRaw(this._rootUnit, raw);
  }

  /**
   * Collect one unit's walk, mirroring `getCandidatesIteratively` exactly while
   * reusing cached child units at slot/shadow boundaries.
   * @private
   * @param {NavigationUnit} unit
   */
  _collectUnit(unit) {
    const nextRaw = [];
    const initialElements = Array.from(unit.resolveElements());
    const elementsToCheck = initialElements.slice();

    while (elementsToCheck.length) {
      const element = elementsToCheck.shift();

      if (isInert(element, false)) {
        continue;
      }

      if (element.tagName === 'SLOT') {
        const slotUnit = this._getOrCreateUnit(
          'slot',
          element,
          () => {
            const currentAssigned =
              typeof element.assignedElements === 'function'
                ? element.assignedElements()
                : [];
            return currentAssigned.length
              ? currentAssigned
              : Array.from(element.children);
          },
          true
        );
        if (slotUnit.dirty) {
          this._collectUnit(slotUnit);
        }
        nextRaw.push({
          scopeParent: element,
          candidates: slotUnit.raw,
        });
        continue;
      }

      const validCandidate = matches.call(element, candidateSelector);
      if (
        validCandidate &&
        isNodeMatchingSelectorTabbable(this._options, element) &&
        (unit.includeContainer || !initialElements.includes(element))
      ) {
        nextRaw.push(element);
      }

      const shadowRoot =
        element.shadowRoot ||
        (typeof this._options.getShadowRoot === 'function' &&
          this._options.getShadowRoot(element));

      const validShadowRoot =
        !isInert(shadowRoot, false) && isShadowRootTabbable(element);

      if (shadowRoot && validShadowRoot) {
        const isBlackBoxShadow = shadowRoot === true;
        const childKey = isBlackBoxShadow ? element : shadowRoot;
        const childUnit = this._getOrCreateUnit(
          isBlackBoxShadow ? 'shadow-light' : 'shadow',
          childKey,
          isBlackBoxShadow
            ? () => Array.from(element.children)
            : () => Array.from(shadowRoot.children),
          true
        );
        if (childUnit.dirty) {
          this._collectUnit(childUnit);
        }
        if (!isBlackBoxShadow) {
          this._observeShadowRoot(shadowRoot);
        }
        nextRaw.push({
          scopeParent: element,
          candidates: childUnit.raw,
        });
      } else {
        // No shadow root: dig into the element's light-dom children.
        elementsToCheck.unshift(...element.children);
      }
    }

    this._commitRaw(unit, nextRaw);
  }

  /**
   * Recompute every dirty unit and rebuild the sorted ordered list. Clean
   * units are reused; sorting runs over the existing candidate tree.
   * @private
   */
  _reconcile() {
    if (this._shadowTraversal) {
      if (this._rootUnit.dirty) {
        this._collectUnit(this._rootUnit);
      }
      // Observer records map directly to descendant roots without dirtying
      // their ancestors, so collect any independently invalidated units.
      this._unitsByKey.forEach((unit) => {
        if (unit.dirty) {
          this._collectUnit(unit);
        }
      });
    } else if (this._rootUnit.dirty) {
      this._collectSimpleRoot();
    }

    this._items = sortByOrder(this._rootUnit.raw);
    this._syncCursorPosition();
  }

  /**
   * Keep the cursor position aligned with the new ordering when the current
   * node survives; otherwise retain the last position for successor lookup.
   * @private
   */
  _syncCursorPosition() {
    if (this._current) {
      const index = this._items.indexOf(this._current);
      if (index !== -1) {
        this._currentIndex = index;
      }
    }
  }
}

/**
 * Create a lifecycle-aware navigation index for `container`.
 *
 * The returned index exposes `next()`, `previous()`, `refresh()` and
 * `dispose()`. Its ordering matches a complete `tabbable(container, options)`
 * query, including positive tabindex ordering, slot assignment and accessible
 * shadow-root order.
 *
 * @param {Element} container root element to index
 * @param {Object} [options] same options as `tabbable` plus `wrap`/`onRootCollect`
 * @returns {TabbableNavigationIndex}
 */
function createTabbableIndex(container, options) {
  return new TabbableNavigationIndex(container, options);
}

// Attach the factory to the primary `tabbable` export so the API is available
// as `tabbable.createIndex(container, options)` (and descriptive aliases).
tabbable.createIndex = createTabbableIndex;
tabbable.createNavigationIndex = createTabbableIndex;
tabbable.createTabbableIndex = createTabbableIndex;
tabbable.TabbableNavigationIndex = TabbableNavigationIndex;
tabbable.NavigationIndex = TabbableNavigationIndex;

export {
  tabbable,
  focusable,
  isTabbable,
  isFocusable,
  getTabIndex,
  createTabbableIndex,
  TabbableNavigationIndex,
  TabbableNavigationIndex as NavigationIndex,
};

export const createNavigationIndex = createTabbableIndex;
export const createTabbableNavigation = createTabbableIndex;
export const createIndex = createTabbableIndex;
