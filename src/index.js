// MicroModal.js v0.7.3
const MicroModal = (() => {
  'use strict'

  const FOCUSABLE_ELEMENTS = [
    'a[href]',
    'area[href]',
    'input:not([disabled]):not([type="hidden"]):not([aria-hidden])',
    'select:not([disabled]):not([aria-hidden])',
    'textarea:not([disabled]):not([aria-hidden])',
    'button:not([disabled]):not([aria-hidden])',
    'iframe',
    'object',
    'embed',
    '[contenteditable]',
    '[tabindex]:not([tabindex^="-"])'
  ]
  const FOCUSABLE_SELECTOR = FOCUSABLE_ELEMENTS.join(',')
  const PORTAL_ATTR = 'data-micromodal-portal'

  // Keep references to the options, modals, and what are opened
  const options = { openTrigger: 'data-micromodal-trigger', identifier: 'data-micromodal-id' }
  const allModals = {}
  const activeModals = []

  // Code for generating unique modal ids
  let generatedIdCount = 0
  options.generateId = () => `micromodal-${ ++generatedIdCount }`

  /**
   * Portal focus support.
   *
   * External subtrees declare their logical owner with
   * data-micromodal-portal="owner-id". Ownership is resolved through unique
   * ids inside the same document. A portal only belongs to the top open modal
   * whose logical tree can reach its owner; missing owners, cycles and
   * foreign-owned subtrees are excluded.
   */
  const portalState = {
    observer: null,
    refreshQueued: false,
    current: null, // { modal, sequence, roots }
    inertRecords: new Map() // element -> true when it already had inert
  }

  const ensurePortalObserver = () => {
    if (portalState.observer !== null) return
    portalState.observer = new MutationObserver(() => schedulePortalRefresh()) // eslint-disable-line no-undef
    portalState.observer.observe(document.documentElement, {
      subtree: true,
      childList: true,
      attributes: true,
      attributeFilter: [PORTAL_ATTR, 'id', 'inert', 'hidden', 'disabled']
    })
  }

  const schedulePortalRefresh = () => {
    if (portalState.refreshQueued) return
    portalState.refreshQueued = true
    queueMicrotask(() => {
      portalState.refreshQueued = false
      rebuildActivePortal()
    })
  }

  const getTopModal = () => {
    const id = activeModals[activeModals.length - 1]
    return id ? allModals[id] : null
  }

  const hasOriginalInert = (node) => {
    if (!node.hasAttribute('inert') && node.inert !== true) return false
    // inert the library itself added on a previous build is provisional and
    // must not keep a re-owned subtree out of the rebuilt scope.
    return portalState.inertRecords.get(node) !== false
  }

  const isPrunedNode = (node) => {
    // Walk the ancestors too: a node inside an originally inert/hidden region
    // must never join the scope even when it carries no attribute itself.
    // Library-applied inert subtrees are never reached by the logical walk, so
    // any inert seen here is necessarily pre-existing.
    let current = node
    while (current && current !== document.documentElement) {
      if (current.nodeType === 1) {
        if (current.hidden === true || hasOriginalInert(current)) return true
        const style = getComputedStyle(current) // eslint-disable-line no-undef
        if (style.display === 'none') return true
      }
      current = current.parentNode
    }
    const ownStyle = getComputedStyle(node) // eslint-disable-line no-undef
    return ownStyle.visibility === 'hidden'
  }

  const isFocusableCandidate = (node) => {
    if (node.disabled === true) return false
    if (!node.matches || !node.matches(FOCUSABLE_SELECTOR)) return false
    return !isPrunedNode(node)
  }

  /**
   * Depth-first walk of the logical tree: an element's own ordinary DOM
   * descendants first, then the portals it owns (document order among them).
   * Portal roots are never traversed at their physical location.
   */
  const visitLogical = (node, byOwner, stack, visited, sequence, roots) => {
    if (visited.has(node)) return
    stack.add(node)

    if (isFocusableCandidate(node)) sequence.push(node)

    for (const child of node.children) {
      if (child.hasAttribute(PORTAL_ATTR)) continue // reached only through its owner
      if (isPrunedNode(child)) continue
      visitLogical(child, byOwner, stack, visited, sequence, roots)
    }

    const owned = node.id ? byOwner.get(node.id) : null
    if (owned) {
      owned.forEach(portal => {
        if (stack.has(portal) || visited.has(portal)) return // cycle or duplicate
        if (isPrunedNode(portal)) return // original inert/hidden must not be forced open
        roots.push(portal)
        visitLogical(portal, byOwner, stack, visited, sequence, roots)
      })
    }

    stack.delete(node)
    visited.add(node)
  }

  const buildPortalScope = (modalInstance) => {
    const modal = modalInstance.modal
    const byOwner = new Map()
    const portals = document.querySelectorAll(`[${ PORTAL_ATTR }]`) // eslint-disable-line template-curly-spacing
    portals.forEach(portal => {
      if (!portal.isConnected) return
      const ownerId = portal.getAttribute(PORTAL_ATTR)
      const owner = ownerId ? document.getElementById(ownerId) : null
      if (!(owner instanceof HTMLElement) || !owner.isConnected) return // eslint-disable-line no-undef
      if (!byOwner.has(ownerId)) byOwner.set(ownerId, [])
      byOwner.get(ownerId).push(portal)
    })

    const sequence = []
    const roots = [modal]
    visitLogical(modal, byOwner, new Set(), new Set(), sequence, roots)
    return { modal, sequence, roots }
  }

  const isWithinScope = (node, scope) => {
    if (!node || node.nodeType !== 1 || !node.isConnected) return false
    // Walk up to the first logical boundary: the dialog root or a portal root.
    // A physically nested but logically excluded portal is detected this way.
    let element = node
    while (element) {
      if (element === scope.modal) return true
      if (element.hasAttribute && element.hasAttribute(PORTAL_ATTR)) {
        return scope.roots.indexOf(element) > -1
      }
      element = element.parentElement
    }
    return false
  }

  /**
   * Keeps the ancestor corridor of every scope root interactive while
   * isolating every sibling subtree outside those corridors. Portal roots and
   * the dialog root keep their whole subtree interactive; only off-path
   * siblings of corridor nodes become inert, which also covers unreachable
   * (missing-owner, cyclic or foreign) portals.
   */
  const applyInertIsolation = (roots) => {
    const rootSet = new Set(roots)
    const keep = new Set()
    roots.forEach(root => {
      let node = root
      while (node && node !== document.documentElement) {
        keep.add(node)
        node = node.parentElement
      }
    })

    const wanted = new Set()
    const walk = (element) => {
      for (const child of element.children) {
        if (!keep.has(child)) {
          wanted.add(child)
        } else if (!rootSet.has(child)) {
          walk(child) // corridor node: only its off-path siblings are isolated
        }
      }
    }
    walk(document.body)

    wanted.forEach(element => {
      if (!portalState.inertRecords.has(element)) {
        portalState.inertRecords.set(element, element.hasAttribute('inert'))
      }
      if (!element.hasAttribute('inert')) element.setAttribute('inert', '')
    })

    for (const [element] of portalState.inertRecords) {
      if (!wanted.has(element)) {
        const originallyInert = portalState.inertRecords.get(element)
        if (originallyInert) element.setAttribute('inert', '')
        else element.removeAttribute('inert')
        portalState.inertRecords.delete(element)
      }
    }
  }

  const restoreInertIsolation = () => {
    portalState.inertRecords.forEach((originallyInert, element) => {
      if (originallyInert) element.setAttribute('inert', '')
      else element.removeAttribute('inert')
    })
    portalState.inertRecords.clear()
  }

  const focusScopeFallback = (scope) => {
    if (scope.sequence.length > 0) {
      scope.sequence[0].focus()
      return
    }
    if (scope.modal.getAttribute('tabindex') === '-1') scope.modal.focus()
  }

  const rebuildActivePortal = () => {
    const topModal = getTopModal()
    if (!topModal || !topModal.config.portalFocus) {
      portalState.current = null
      restoreInertIsolation()
      return
    }

    const scope = buildPortalScope(topModal)
    portalState.current = scope
    applyInertIsolation(scope.roots)

    // Focus sitting in a portal that just became invalid falls back to the top layer.
    if (!isWithinScope(document.activeElement, scope)) focusScopeFallback(scope)
  }

  const onDocumentKeydown = (event) => {
    const topModal = getTopModal()
    if (!topModal || !topModal.config.portalFocus) return

    // close modal on esc key press unless the modal is an alertdialog
    if ((event.key === 'Escape' || event.keyCode === 27) && topModal.modal.querySelector('[role="alertdialog"]') === null) {
      event.stopPropagation() // the modal-level handler must not close a second time
      topModal.closeModal(event)
      return
    }

    if (event.key !== 'Tab' && event.keyCode !== 9) return

    const scope = portalState.current
    event.preventDefault()
    event.stopPropagation()
    if (!scope || scope.sequence.length === 0) {
      if (scope) focusScopeFallback(scope)
      return
    }

    const nodes = scope.sequence
    const index = nodes.indexOf(document.activeElement)
    if (event.shiftKey) {
      const next = index <= 0 ? nodes.length - 1 : index - 1
      nodes[next].focus()
    } else {
      const next = index === -1 || index === nodes.length - 1 ? 0 : index + 1
      nodes[next].focus()
    }
  }

  const onDocumentClick = (event) => {
    const topModal = getTopModal()
    if (!topModal || !topModal.config.portalFocus) return
    const scope = portalState.current
    if (!scope) return
    if (topModal.modal.contains(event.target)) return // the modal's own click handler owns this
    if (!isWithinScope(event.target, scope)) return
    const closeElement = event.target.closest(`[${ topModal.config.closeTrigger }]`) // eslint-disable-line template-curly-spacing
    if (closeElement !== null) {
      event.preventDefault()
      event.stopPropagation()
      topModal.closeModal(event)
    }
  }

  const onDocumentFocusIn = () => {
    const topModal = getTopModal()
    if (!topModal || !topModal.config.portalFocus || !portalState.current) return
    if (!isWithinScope(document.activeElement, portalState.current)) {
      focusScopeFallback(portalState.current)
    }
  }

  const attachPortalDocumentListeners = () => {
    if (portalState.listenersAttached) return
    portalState.listenersAttached = true
    document.addEventListener('keydown', onDocumentKeydown, true)
    document.addEventListener('click', onDocumentClick, true)
    document.addEventListener('focusin', onDocumentFocusIn)
  }

  class Modal {
    constructor ({
      targetModal,
      triggers = [],
      onShow = () => {},
      onClose = () => {},
      openTrigger = 'data-micromodal-trigger',
      closeTrigger = 'data-micromodal-close',
      openClass = 'is-open',
      disableScroll = false,
      disableFocus = false,
      awaitCloseAnimation = false,
      awaitOpenAnimation = false,
      debugMode = false,
      portalFocus = false
    }) {
      // Save a reference of the modal
      this.modal = typeof targetModal === 'string' ? document.getElementById(targetModal) : targetModal
      this.modalId = null

      if (this.modal === null) {
        if (debugMode === true) validateModalPresence(targetModal, debugMode, false)
        return
      }

      // Save a reference to the passed config
      this.config = { debugMode, disableScroll, openTrigger, closeTrigger, openClass, onShow, onClose, awaitCloseAnimation, awaitOpenAnimation, disableFocus, portalFocus }

      // pre bind functions for eventListeners
      this.showModal = this.showModal.bind(this)
      this.onClick = this.onClick.bind(this)
      this.onKeydown = this.onKeydown.bind(this)
      this.setFocusToFirstNode = this.setFocusToFirstNode.bind(this)

      // Register click events only if pre binding eventListeners
      this.triggers = triggers
      this.registerTriggers()
    }

    /**
     * Loops through all openTriggers and binds click event
     */
    registerTriggers () {
      this.triggers.filter(Boolean).forEach(trigger => {
        trigger.addEventListener('click', this.showModal)
      })
    }

    unregisterTriggers () {
      this.triggers.filter(Boolean).forEach(trigger => {
        trigger.removeEventListener('click', this.showModal)
      })
    }

    /**
     * Hide modal and remove event listeners and triggers
     */
    destroy () {
      this.closeModal()
      this.unregisterTriggers()
    }

    showModal (event = null) {
      if (this.modal.classList.contains(this.config.openClass)) return // guard against multiple calls

      this.removeEventListeners() // clear events in case previous modal wasn't closed

      this.activeElement = document.activeElement
      this.modal.setAttribute('aria-hidden', 'false')
      this.modal.classList.add(this.config.openClass)
      this.toggleScrolling(false) // disable scrolling
      this.addEventListeners()

      // stores reference to active modal
      if (this.modalId && activeModals.indexOf(this.modalId) === -1) activeModals.push(this.modalId)

      if (this.config.portalFocus) {
        ensurePortalObserver()
        attachPortalDocumentListeners()
      }
      // also rebuilds when a non-portal layer opens or closes, so the portal
      // layer underneath is recomputed as soon as it becomes the top again
      rebuildActivePortal()

      if (this.config.awaitOpenAnimation) {
        this.modal.addEventListener('animationend', this.setFocusToFirstNode, { once: true })
      } else {
        this.setFocusToFirstNode()
      }

      this.config.onShow(this.modal, this.activeElement, event)
    }

    closeModal (event = null) {
      const modal = this.modal
      const openClass = this.config.openClass // <- old school ftw
      if (!modal.classList.contains(openClass)) return // guard for animationend being called twice

      // remove from activeModals if present
      const idx = activeModals.indexOf(this.modalId)
      if (idx > -1) activeModals.splice(idx, 1)

      // recompute the scope of whatever layer is now on top (or restore inert)
      rebuildActivePortal()

      this.modal.setAttribute('aria-hidden', 'true')
      this.removeEventListeners()
      this.toggleScrolling(true) // enable scrolling

      const scope = portalState.current
      if (this.activeElement && this.activeElement.focus) {
        // return to the opener when it still belongs to the restored layer,
        // otherwise land on the first focusable node of that layer
        if (!this.config.portalFocus || !scope || isWithinScope(this.activeElement, scope)) {
          this.activeElement.focus()
        } else {
          focusScopeFallback(scope)
        }
      }
      this.config.onClose(this.modal, this.activeElement, event)

      if (this.config.awaitCloseAnimation) {
        this.modal.addEventListener('animationend', function () {
          modal.classList.remove(openClass)
        }, { once: true })
      } else {
        modal.classList.remove(openClass)
      }
    }

    toggleScrolling (value) {
      if (!this.config.disableScroll) return
      const shouldLock = !value || activeModals.length > 0
      document.body.style.overflow = shouldLock ? 'hidden' : ''
      document.body.style.touchAction = shouldLock ? 'none' : '' // for mobile scrolling
    }

    addEventListeners () {
      this.modal.addEventListener('click', this.onClick)
      this.modal.addEventListener('keydown', this.onKeydown)

      // only bind global keydown if this is the first modal to open
      if (!this.modalId) {
        document.removeEventListener('keydown', globalKeydownHandler) // just in case
      } else if (activeModals.length === 0) {
        document.addEventListener('keydown', globalKeydownHandler)
      }
    }

    removeEventListeners () {
      this.modal.removeEventListener('click', this.onClick)
      this.modal.removeEventListener('keydown', this.onKeydown)

      // only remove global keydown if no more modals are open
      if (activeModals.length === 0) document.removeEventListener('keydown', globalKeydownHandler)
    }

    /**
     * Handles all click events from the modal.
     * Closes modal if a target matches the closeTrigger attribute.
     * @param {*} event Click Event
     */
    onClick (event) {
      const overlayClicked = isOverlay(event.target, this.modal)
      const closestElement = event.target.closest(`[${ this.config.closeTrigger }]`) // eslint-disable-line template-curly-spacing
      if (
        (event.target.hasAttribute(this.config.closeTrigger) && overlayClicked) || // clicked on modal overlay
        (closestElement !== null && !isOverlay(closestElement, this.modal) && !overlayClicked) // clicked on a close trigger inside modal
      ) {
        event.preventDefault()
        event.stopPropagation()
        this.closeModal(event)
      }
    }

    onKeydown (event) {
      // portal mode handles all document-level keys in one place
      if (this.config.portalFocus) return

      // close modal on esc key press unless the modal is an alertdialog
      if ((event.key === 'Escape' || event.keyCode === 27) && this.modal.querySelector('[role="alertdialog"]') === null) this.closeModal(event)

      // ...and trap focus on tab key press
      if (event.key === 'Tab' || event.keyCode === 9) this.retainFocus(event, 'inside')
    }

    getFocusableNodes () {
      const nodes = this.modal.querySelectorAll(FOCUSABLE_ELEMENTS)
      return [...nodes]
    }

    /**
     * Tries to set focus on a node which is not a close trigger
     * if no other nodes exist then focuses on first close trigger
     */
    setFocusToFirstNode () {
      if (this.config.disableFocus) return

      if (this.config.portalFocus) {
        const scope = portalState.current
        if (!scope || scope.sequence.length === 0) {
          if (scope && this.modal.getAttribute('tabindex') === '-1') this.modal.focus()
          return
        }

        // remove nodes on whose click, the modal closes
        const nodesWhichAreNotCloseTargets = scope.sequence.filter(node => {
          return !node.hasAttribute(this.config.closeTrigger)
        })

        if (nodesWhichAreNotCloseTargets.length > 0) nodesWhichAreNotCloseTargets[0].focus()
        else scope.sequence[0].focus()
        return
      }

      const focusableNodes = this.getFocusableNodes()

      // no focusable nodes
      if (focusableNodes.length === 0) return

      // remove nodes on whose click, the modal closes
      // could not think of a better name :(
      const nodesWhichAreNotCloseTargets = focusableNodes.filter(node => {
        return !node.hasAttribute(this.config.closeTrigger)
      })

      if (nodesWhichAreNotCloseTargets.length > 0) nodesWhichAreNotCloseTargets[0].focus()
      if (nodesWhichAreNotCloseTargets.length === 0) focusableNodes[0].focus()
    }

    retainFocus (event, focusTrap) {
      let focusableNodes = this.getFocusableNodes()

      // no focusable nodes
      if (focusableNodes.length === 0) return

      /**
       * Filters nodes which are hidden to prevent
       * focus leak outside modal
       */
      focusableNodes = focusableNodes.filter(node => {
        return (node.offsetParent !== null)
      })

      if (focusTrap === 'outside') {
        // prevents outside focus leak especially if disableFocus is true
        focusableNodes[0].focus()
        event.preventDefault()
      } else {
        // prevents the focus inside the modal from going out
        const focusedItemIndex = focusableNodes.indexOf(document.activeElement)

        // Shift + Tab on first focusable node
        if (event.shiftKey && focusedItemIndex === 0) {
          focusableNodes[focusableNodes.length - 1].focus()
          event.preventDefault()
        }

        // Tab on last focusable node
        if (!event.shiftKey && focusableNodes.length > 0 && focusedItemIndex === focusableNodes.length - 1) {
          focusableNodes[0].focus()
          event.preventDefault()
        }
      }
    }
  }

  /**
   * Modal prototype ends.
   * Here on code is responsible for detecting and
   * auto binding event handlers on modal triggers
   */

  const getTargetId = (modal) => {
    if (typeof modal === 'string') return modal

    // If an HTML element is passed, try to derive the id or generate one
    if (modal instanceof HTMLElement) { // eslint-disable-line no-undef
      // We prefer the data-micromodal-id attribute
      let targetId = modal.getAttribute(options.identifier)
      if (targetId) return targetId

      // If that doesn't exist, we try the id attribute
      if (modal.id) return modal.id

      // Otherwise, generate a new unique id
      targetId = options.generateId()
      modal.setAttribute(options.identifier, targetId)
      return targetId
    }

    // If neither a string or HTMLElement was passed, return null
    return null
  }

  const globalKeydownHandler = (event) => {
    const topModal = allModals[activeModals[activeModals.length - 1]]
    if (topModal.config.portalFocus) return // portal mode owns key handling at the document level
    if (topModal.modal.contains(document.activeElement)) return // prevent double handling of events

    // close modal on esc key press unless the modal is an alertdialog
    if ((event.key === 'Escape' || event.keyCode === 27) && topModal.modal.querySelector('[role="alertdialog"]') === null) close()

    // ...and trap focus on tab key press
    if (event.key === 'Tab' || event.keyCode === 9) topModal.retainFocus(event, 'outside')
  }

  const isOverlay = (element, modal) => {
    return element === modal || element.parentNode === modal
  }

  /**
   * Generates an associative array of modals and it's
   * respective triggers
   * @param  {array} triggers     An array of all triggers
   * @param  {string} triggerAttr The data-attribute which triggers the module
   * @return {array}
   */
  const generateTriggerMap = (triggers, triggerAttr) => {
    const triggerMap = []

    triggers.forEach(trigger => {
      const targetModal = trigger.getAttribute(triggerAttr)
      if (!triggerMap[targetModal]) triggerMap[targetModal] = []
      triggerMap[targetModal].push(trigger)
    })

    return triggerMap
  }

  /**
   * Validates whether a modal of the given id exists
   * in the DOM
   * @param  {string|object} modal the html ID of the modal, or the modal element itself
   * @param  {boolean} debugMode determines whether to log errors
   * @param  {boolean} registered if the modal is already registered with MicroModal
   * @return {boolean}
   */
  const validateModalPresence = (modal, debugMode, registered = true) => {
    let modalExists
    if (registered) {
      modalExists = allModals[modal] !== undefined
    } else {
      modalExists = typeof modal === 'string' ? document.getElementById(modal) !== null : modal instanceof HTMLElement // eslint-disable-line no-undef
    }
    if (!modalExists) {
      if (debugMode) {
        console.warn(
          `MicroModal: ❗Seems like you have missed %c'${ modal }'%c ID somewhere in your code. Try the example below to resolve it.\n\n` +
          `%cExample:%c <div class="modal" id="${ modal }"></div>`,
          'background-color: #f8f9fa;color: #50596c;font-weight: bold;', '', 'background-color: #f8f9fa;color: #50596c;font-weight: bold;', ''
        )
      }
      return false
    }
    return true
  }

  /**
   * Validates if there are modal triggers present
   * in the DOM
   * @param  {array} triggers An array of data-triggers
   * @return {boolean}
   */
  const validateTriggerPresence = triggers => {
    if (triggers.length <= 0) {
      console.warn(
        'MicroModal: ❗Please specify at least one %c\'micromodal-trigger\'%c data attribute.\n\n' +
        '%cExample:%c <a href="#" data-micromodal-trigger="my-modal">Open modal</a>',
        'background-color: #f8f9fa;color: #50596c;font-weight: bold;', '', 'background-color: #f8f9fa;color: #50596c;font-weight: bold;', ''
      )
      return false
    }
    return true
  }

  /**
   * Binds click handlers to all modal triggers
   * @param  {object} config [description]
   * @return void
   */
  const init = config => {
    // Modifies the options
    Object.assign(options, config)

    // Collects all the nodes with the trigger
    const triggers = [...document.querySelectorAll(`[${ options.openTrigger }]`)] // eslint-disable-line template-curly-spacing

    // Makes a mappings of modals with their trigger nodes
    const triggerMap = generateTriggerMap(triggers, options.openTrigger)

    // Checks if modals and triggers exist in dom
    if (options.debugMode === true && validateTriggerPresence(triggers) === false) return

    // For every target modal creates a new instance
    Object.keys(triggerMap).forEach(key => {
      const value = triggerMap[key]
      initModal(key, { targetModal: key, triggers: value })
    })
  }

  /**
   * Binds click handlers in a new modal
   * @param  {string|object} targetModal [The id of the modal to initialize]
   * @param  {object} config [description]
   * @return {void}
   */
  const initModal = (targetModal, config = {}) => {
    const modalConfigs = Object.assign({}, options, { targetModal }, config)
    const targetId = getTargetId(targetModal)

    // Checks if a modal exists in dom
    if (!validateModalPresence(modalConfigs.targetModal, modalConfigs.debugMode, false)) return
    if (allModals[targetId]) return // already initialized

    allModals[targetId] = new Modal(modalConfigs) // eslint-disable-line no-new

    // Reference the id on the modal
    allModals[targetId].modal.setAttribute(options.identifier, targetId)
    allModals[targetId].modalId = targetId
  }

  /**
   * Modifies the modal properties including the show and hide listeners.
   * Does not change trigger elements
   * @param  {string|object} targetModal [The id of the modal to configure]
   * @param  {object} config [The configuration object to pass]
   * @return {void}
   */
  const configModal = (targetModal, config) => {
    const targetId = getTargetId(targetModal)
    if (validateModalPresence(targetId, options.debugMode)) Object.assign(allModals[targetId].config, config)
  }

  /**
   * Shows a particular modal
   * @param  {string|object} targetModal [The id of the modal to display]
   * @param  {object} config [The configuration object to pass]
   * @return {void}
   */
  const show = (targetModal, config) => {
    const targetId = getTargetId(targetModal)

    if (!allModals[targetId]) {
      initModal(targetModal, config)
    } else if (config) {
      configModal(targetModal, config)
    }

    if (allModals[targetId]) allModals[targetId].showModal()
  }

  /**
   * Closes the active modal
   * @param  {string|object} targetModal The id of the modal to close, or the modal element itself
   * @return {void}
   */
  const close = targetModal => {
    if (activeModals.length === 0) return // guard against no open modals
    if (targetModal) {
      // Closes the modal that matches the id
      const targetId = getTargetId(targetModal)

      if (activeModals.indexOf(targetId) > -1) allModals[targetId].closeModal()
    } else {
      // Closes the most recent one
      allModals[activeModals[activeModals.length - 1]].closeModal()
    }
  }

  /**
   * Closes all active modals
   */
  const closeAll = () => {
    for (let i = activeModals.length - 1; i >= 0; i--) allModals[activeModals[i]].closeModal()
  }

  /**
   * Removes a modal from the allModals list.
   * Hides the modal and removes all event listeners and triggers before removing.
   * @param {string|object} targetModal The id of the modal to remove, or the modal element itself
   * @return {void}
   */
  const removeModal = (targetModal) => {
    const targetId = getTargetId(targetModal)
    const modalInstance = allModals[targetId]
    if (modalInstance) {
      // Hide modal and remove event listeners and triggers
      modalInstance.destroy()

      // Remove from allModals
      delete allModals[targetId]
    }
  }

  return { init, initModal, config: configModal, show, close, closeAll, removeModal }
})()

export default MicroModal

if (typeof window !== 'undefined') {
  window.MicroModal = MicroModal
}
