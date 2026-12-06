'use strict';

import { compareNodeNames, toElement, moveChildren, createElementNS, doc } from './util';
import specialElHandlers from './specialElHandlers';

var ELEMENT_NODE = 1;
var DOCUMENT_FRAGMENT_NODE = 11;
var TEXT_NODE = 3;
var COMMENT_NODE = 8;

function noop() {}

function defaultGetNodeKey(node) {
  if (node) {
    return (node.getAttribute && node.getAttribute('id')) || node.id;
  }
}

/**
 * A key space owns the keyed-element lookup for one logical region of the tree.
 *
 * The root key space covers the whole morphdom root when no key-space boundary
 * callback is configured (the historical, whole-tree behavior). When
 * `options.getKeySpaceBoundary` is provided, every element for which the
 * callback returns a boundary descriptor starts its own key space for its
 * descendants. The boundary element itself is still indexed in its parent
 * space so that it can be matched and moved by an outer key.
 */
function createKeySpace(boundaryNode, boundaryKey, boundaryLabel) {
  return {
    boundaryNode: boundaryNode || null,
    boundaryKey: (boundaryKey === undefined || boundaryKey === null) ? null : boundaryKey,
    boundaryLabel: boundaryLabel || null,
    // key -> original DOM element within this space only
    lookup: Object.create(null),
    // Deferred keys for keyed nodes that might still be matched later in this space
    removalKeys: []
  };
}

function describeBoundary(node, boundaryKey) {
  var tagName = node && node.nodeName ? String(node.nodeName).toLowerCase() : 'node';
  var label = '<' + tagName;
  if (node && node.getAttribute) {
    var id = node.getAttribute('id');
    if (id) {
      label += ' id="' + id + '"';
    }
    var dataForm = node.getAttribute('data-form');
    if (dataForm) {
      label += ' data-form="' + dataForm + '"';
    }
  }
  label += '>';
  if (boundaryKey !== undefined && boundaryKey !== null && boundaryKey !== true) {
    label += ' (boundary key: ' + JSON.stringify(boundaryKey) + ')';
  }
  return label;
}

function isBoundaryDescriptor(descriptor) {
  return descriptor !== null && descriptor !== undefined && descriptor !== false;
}

export default function morphdomFactory(morphAttrs) {

  return function morphdom(fromNode, toNode, options) {
    if (!options) {
      options = {};
    }

    if (typeof toNode === 'string') {
      if (fromNode.nodeName === '#document' || fromNode.nodeName === 'HTML') {
        var toNodeHtml = toNode;
        toNode = doc.createElement('html');
        toNode.innerHTML = toNodeHtml;
      } else if (fromNode.nodeName === 'BODY') {
        var toNodeBody = toNode;
        toNode = doc.createElement('html');
        toNode.innerHTML = toNodeBody;
        // Extract the body element from the created HTML structure
        var bodyElement = toNode.querySelector('body');
        if (bodyElement) {
          toNode = bodyElement;
        }
      } else {
        toNode = toElement(toNode);
      }
    } else if (toNode.nodeType === DOCUMENT_FRAGMENT_NODE) {
      toNode = toNode.firstElementChild;
    }

    var getNodeKey = options.getNodeKey || defaultGetNodeKey;
    var onBeforeNodeAdded = options.onBeforeNodeAdded || noop;
    var onNodeAdded = options.onNodeAdded || noop;
    var onBeforeElUpdated = options.onBeforeElUpdated || noop;
    var onElUpdated = options.onElUpdated || noop;
    var onBeforeNodeDiscarded = options.onBeforeNodeDiscarded || noop;
    var onNodeDiscarded = options.onNodeDiscarded || noop;
    var onBeforeElChildrenUpdated = options.onBeforeElChildrenUpdated || noop;
    var skipFromChildren = options.skipFromChildren || noop;
    var addChild = options.addChild || function(parent, child){ return parent.appendChild(child); };
    var childrenOnly = options.childrenOnly === true;

    // Optional key-space boundary callback. The canonical option is
    // `getKeySpaceBoundary`; a few descriptive aliases are accepted so that
    // callers using equivalent naming keep working. When absent the whole
    // tree shares one lookup exactly as before.
    var getKeySpaceBoundary =
      options.getKeySpaceBoundary ||
      options.getKeyScopeBoundary ||
      options.getKeyBoundary ||
      options.getKeyScope ||
      options.getKeySpace ||
      options.isKeySpaceBoundary ||
      (typeof options.keySpaceBoundary === 'function' ? options.keySpaceBoundary : null) ||
      null;
    if (typeof getKeySpaceBoundary !== 'function') {
      getKeySpaceBoundary = null;
    }

    // Optional duplicate-key diagnostic sink. When key-space boundaries are
    // enabled and a key is duplicated inside one space, the first duplicate is
    // reported (thrown by default) before any DOM mutation so that a failed
    // update can never leave a half-updated page.
    var onDuplicateKey =
      options.onDuplicateKey ||
      options.onDuplicateKeyDetected ||
      options.onKeyDuplicate ||
      options.onDuplicateKeys ||
      null;
    if (typeof onDuplicateKey !== 'function') {
      onDuplicateKey = null;
    }

    var boundaryEnabled = getKeySpaceBoundary !== null;

    // Maps a from-tree boundary element to the private key space that owns its
    // descendant key index. Non-boundary elements inherit their parent space.
    var spaceByBoundary = new WeakMap();

    // Duplicate-key diagnostics collected during the pre-update indexing pass.
    var duplicateDiagnostics = [];

    function addKeyedRemoval(space, key) {
      space.removalKeys.push(key);
    }

    function recordDuplicate(space, key, existingNode, duplicateNode, side) {
      duplicateDiagnostics.push({
        key: key,
        side: side || 'from',
        boundary: space.boundaryNode,
        boundaryKey: space.boundaryKey,
        boundaryLabel: space.boundaryLabel,
        nodes: [existingNode, duplicateNode]
      });
    }

    function indexKey(space, node) {
      var key = getNodeKey(node);
      if (key) {
        if (boundaryEnabled && space.lookup[key] && space.lookup[key] !== node) {
          recordDuplicate(space, key, space.lookup[key], node, 'from');
        }
        // Last occurrence wins, matching the historical whole-tree indexing.
        space.lookup[key] = node;
      }
      return key;
    }

    /**
     * Index the keyed children of `node` into `space`.
     *
     * When the boundary callback is enabled, a child that qualifies as a
     * boundary keeps its own key in the current (parent) space -- allowing the
     * outer keyed algorithm to move the boundary itself -- while its
     * descendants are indexed into a brand new private space.
     */
    function indexTreeIntoSpace(space, node) {
      if (node.nodeType === ELEMENT_NODE || node.nodeType === DOCUMENT_FRAGMENT_NODE) {
        var curChild = node.firstChild;
        while (curChild) {
          if (curChild.nodeType === ELEMENT_NODE && boundaryEnabled) {
            var descriptor = getKeySpaceBoundary(curChild);
            if (isBoundaryDescriptor(descriptor)) {
              // The boundary element is indexed in the parent space...
              indexKey(space, curChild);

              // ...and owns a private descendant key index.
              var boundaryKey = (typeof descriptor === 'string' || typeof descriptor === 'number') ?
                descriptor :
                getNodeKey(curChild);
              var childSpace = createKeySpace(curChild, boundaryKey, describeBoundary(curChild, boundaryKey));
              spaceByBoundary.set(curChild, childSpace);
              indexTreeIntoSpace(childSpace, curChild);

              curChild = curChild.nextSibling;
              continue;
            }
          }

          indexKey(space, curChild);

          // Walk recursively
          indexTreeIntoSpace(space, curChild);

          curChild = curChild.nextSibling;
        }
      }
    }

    function formatDuplicateError(diagnostic) {
      var where = diagnostic.boundaryLabel || 'root key space';
      return 'morphdom: Duplicate key ' + JSON.stringify(diagnostic.key) +
        ' found within key space boundary ' + where +
        (diagnostic.side === 'to' ? ' (target tree)' : '') +
        '. Keys only need to be unique inside their own key-space boundary; ' +
        'the same key may be reused in different boundaries (e.g. multiple forms ' +
        'with same-named fields).';
    }

    function reportDuplicateKeys() {
      if (!duplicateDiagnostics.length) {
        return;
      }
      if (onDuplicateKey) {
        for (var i = 0; i < duplicateDiagnostics.length; i++) {
          onDuplicateKey(duplicateDiagnostics[i]);
        }
        return;
      }
      // Throw before the update starts so the page is never half-updated.
      throw new Error(formatDuplicateError(duplicateDiagnostics[0]));
    }

    /**
     * Scan a target tree for key-space boundaries and validate per-space key
     * uniqueness. Returns a WeakSet of target boundary elements (including the
     * root target when it qualifies) used when choosing a child space while
     * morphing a branch whose from element was not a boundary at index time.
     */
    function inspectTargetTree(rootNode) {
      var targetBoundaries = new WeakSet();

      function checkTargetKey(keyMap, node, spaceInfo) {
        var key = getNodeKey(node);
        if (key) {
          if (keyMap[key] && keyMap[key] !== node) {
            duplicateDiagnostics.push({
              key: key,
              side: 'to',
              boundary: spaceInfo.boundaryNode,
              boundaryKey: spaceInfo.boundaryKey,
              boundaryLabel: spaceInfo.boundaryLabel,
              nodes: [keyMap[key], node]
            });
          }
          keyMap[key] = node;
        }
      }

      function scanSpace(node, keyMap, spaceInfo) {
        if (node.nodeType !== ELEMENT_NODE && node.nodeType !== DOCUMENT_FRAGMENT_NODE) {
          return;
        }
        var curChild = node.firstChild;
        while (curChild) {
          if (curChild.nodeType === ELEMENT_NODE && boundaryEnabled) {
            var descriptor = getKeySpaceBoundary(curChild);
            if (isBoundaryDescriptor(descriptor)) {
              targetBoundaries.add(curChild);

              // The boundary's own key belongs to the parent target space.
              checkTargetKey(keyMap, curChild, spaceInfo);

              var childKey = (typeof descriptor === 'string' || typeof descriptor === 'number') ?
                descriptor :
                getNodeKey(curChild);
              scanSpace(curChild, Object.create(null), {
                boundaryNode: curChild,
                boundaryKey: childKey,
                boundaryLabel: describeBoundary(curChild, childKey)
              });

              curChild = curChild.nextSibling;
              continue;
            }
          }

          checkTargetKey(keyMap, curChild, spaceInfo);

          // Walk recursively within the same key space
          scanSpace(curChild, keyMap, spaceInfo);

          curChild = curChild.nextSibling;
        }
      }

      var rootSpaceInfo = { boundaryNode: null, boundaryKey: null, boundaryLabel: null };
      if (boundaryEnabled && rootNode.nodeType === ELEMENT_NODE &&
          isBoundaryDescriptor(getKeySpaceBoundary(rootNode))) {
        targetBoundaries.add(rootNode);
        var rootDescriptor = getKeySpaceBoundary(rootNode);
        var rootBoundaryKey = (typeof rootDescriptor === 'string' || typeof rootDescriptor === 'number') ?
          rootDescriptor :
          getNodeKey(rootNode);
        rootSpaceInfo = {
          boundaryNode: rootNode,
          boundaryKey: rootBoundaryKey,
          boundaryLabel: describeBoundary(rootNode, rootBoundaryKey)
        };
      }

      scanSpace(rootNode, Object.create(null), rootSpaceInfo);
      return targetBoundaries;
    }

    // The root space is the outermost logical key space. If morphdom is called
    // directly on a boundary element (e.g. a <form>), the root itself owns the
    // private index for its descendants.
    var rootIsBoundary = boundaryEnabled && isBoundaryDescriptor(getKeySpaceBoundary(fromNode));
    var rootDescriptor = rootIsBoundary ? getKeySpaceBoundary(fromNode) : null;
    var rootSpace = createKeySpace(
      rootIsBoundary ? fromNode : null,
      rootIsBoundary ? ((typeof rootDescriptor === 'string' || typeof rootDescriptor === 'number') ? rootDescriptor : getNodeKey(fromNode)) : null,
      rootIsBoundary ? describeBoundary(fromNode, (typeof rootDescriptor === 'string' || typeof rootDescriptor === 'number') ? rootDescriptor : getNodeKey(fromNode)) : null
    );
    if (rootIsBoundary) {
      spaceByBoundary.set(fromNode, rootSpace);
    }

    // Determine every key space and every duplicate-key diagnostic BEFORE any
    // DOM update. This is the correspondence/indexing phase for the from tree.
    indexTreeIntoSpace(rootSpace, fromNode);

    // Determine target boundaries and validate the target side up front too.
    var targetBoundarySet = boundaryEnabled ? inspectTargetTree(toNode) : null;

    // Fatal duplicate diagnostics abort here, before a single mutation.
    reportDuplicateKeys();

    function walkDiscardedChildNodes(node, skipKeyedNodes, space) {
      if (node.nodeType === ELEMENT_NODE) {
        var curChild = node.firstChild;
        while (curChild) {

          var key = undefined;

          if (skipKeyedNodes && (key = getNodeKey(curChild))) {
            // If we are skipping keyed nodes then we add the key
            // to a list so that it can be handled at the very end.
            addKeyedRemoval(space, key);
          } else {
            // Only report the node as discarded if it is not keyed. We do this because
            // at the end we loop through all keyed elements that were unmatched
            // and then discard them in one final pass.
            onNodeDiscarded(curChild);
            if (curChild.firstChild) {
              walkDiscardedChildNodes(curChild, skipKeyedNodes, space);
            }
          }

          curChild = curChild.nextSibling;
        }
      }
    }

    /**
    * Removes a DOM node out of the original DOM
    *
    * @param  {Node} node The node to remove
    * @param  {Node} parentNode The nodes parent
    * @param  {Boolean} skipKeyedNodes If true then elements with keys will be skipped and not discarded.
    * @param  {KeySpace} space The key space owning deferred keys of this subtree
    * @return {undefined}
    */
    function removeNode(node, parentNode, skipKeyedNodes, space) {
      if (onBeforeNodeDiscarded(node) === false) {
        return;
      }

      if (parentNode) {
        parentNode.removeChild(node);
      }

      onNodeDiscarded(node);
      walkDiscardedChildNodes(node, skipKeyedNodes, space);
    }

    /**
     * Remove all keyed nodes that never found a home in a completed key space.
     * Each lookup entry is deleted as it is processed so repeated deferred
     * keys can never trigger discard callbacks more than once per node.
     */
    function flushSpaceRemovals(space) {
      var removalKeys = space.removalKeys;
      for (var i = 0, len = removalKeys.length; i < len; i++) {
        var key = removalKeys[i];
        var elToRemove = space.lookup[key];
        if (elToRemove) {
          delete space.lookup[key];
          removeNode(elToRemove, elToRemove.parentNode, false, space);
        }
      }
      removalKeys.length = 0;
    }

    function handleNodeAdded(space, el) {
      onNodeAdded(el);

      var curChild = el.firstChild;
      while (curChild) {
        var nextSibling = curChild.nextSibling;

        var key = getNodeKey(curChild);
        if (key) {
          var unmatchedFromEl = space.lookup[key];
          // if we find a duplicate #id node in cache, replace `el` with cache value
          // and morph it to the child node.
          if (unmatchedFromEl && compareNodeNames(curChild, unmatchedFromEl)) {
            curChild.parentNode.replaceChild(unmatchedFromEl, curChild);
            morphEl(unmatchedFromEl, curChild, false, space);
          } else {
            handleNodeAdded(space, curChild);
          }
        } else {
          // recursively call for curChild and it's children to see if we find something in
          // fromNodesLookup
          handleNodeAdded(space, curChild);
        }

        curChild = nextSibling;
      }
    }

    function cleanupFromEl(space, fromEl, curFromNodeChild, curFromNodeKey) {
      // We have processed all of the "to nodes". If curFromNodeChild is
      // non-null then we still have some from nodes left over that need
      // to be removed
      while (curFromNodeChild) {
        var fromNextSibling = curFromNodeChild.nextSibling;
        if ((curFromNodeKey = getNodeKey(curFromNodeChild))) {
          // Since the node is keyed it might be matched up later so we defer
          // the actual removal to later
          addKeyedRemoval(space, curFromNodeKey);
        } else {
          // NOTE: we skip nested keyed nodes from being removed since there is
          //       still a chance they will be matched up later
          removeNode(curFromNodeChild, fromEl, true /* skip keyed nodes */, space);
        }
        curFromNodeChild = fromNextSibling;
      }
    }

    /**
     * Remove every keyed entry that points inside `rootEl` from `space.lookup`.
     * Used when a from subtree is promoted to its own boundary space so the
     * parent traversal can never reach into the promoted boundary.
     */
    function purgeSubtreeKeysFromSpace(space, rootEl) {
      if (rootEl.nodeType !== ELEMENT_NODE) {
        return;
      }
      var curChild = rootEl.firstChild;
      while (curChild) {
        var key = getNodeKey(curChild);
        if (key && space.lookup[key] === curChild) {
          delete space.lookup[key];
        }
        purgeSubtreeKeysFromSpace(space, curChild);
        curChild = curChild.nextSibling;
      }
    }

    /**
     * Resolve the key space whose lookup applies to the children of `fromEl`.
     *
     * A from-tree boundary always has its own pre-built space. A plain from
     * element inherits the space of the parent traversal, except when the
     * target element newly qualifies as a boundary (boundary qualification
     * gained): in that case a private index is built for the from subtree so
     * its internals can never be matched against another boundary.
     */
    function resolveChildrenSpace(fromEl, toEl, owningSpace) {
      var registered = spaceByBoundary.get(fromEl);
      if (registered) {
        return registered;
      }

      if (boundaryEnabled && targetBoundarySet && targetBoundarySet.has(toEl)) {
        var descriptor = getKeySpaceBoundary(toEl);
        var boundaryKey = (typeof descriptor === 'string' || typeof descriptor === 'number') ?
          descriptor :
          getNodeKey(toEl);
        var promotedSpace = createKeySpace(toEl, boundaryKey, describeBoundary(toEl, boundaryKey));
        spaceByBoundary.set(fromEl, promotedSpace);
        indexTreeIntoSpace(promotedSpace, fromEl);

        // The subtree's keyed nodes were also indexed in the owning space
        // during the initial pass; drop those entries so the outer traversal
        // cannot steal nodes from the newly promoted boundary.
        purgeSubtreeKeysFromSpace(owningSpace, fromEl);
        return promotedSpace;
      }

      return owningSpace;
    }

    function morphEl(fromEl, toEl, childrenOnly, owningSpace) {
      var toElKey = getNodeKey(toEl);

      if (toElKey) {
        // If an element with an ID is being morphed then it will be in the final
        // DOM so clear it out of the saved elements collection
        delete owningSpace.lookup[toElKey];
      }

      var currentFromEl = fromEl;

      if (!childrenOnly) {
        // optional
        var beforeUpdateResult = onBeforeElUpdated(currentFromEl, toEl);
        if (beforeUpdateResult === false) {
          return;
        } else if (beforeUpdateResult instanceof HTMLElement) {
          currentFromEl = beforeUpdateResult;
          // reindex the new fromEl in the key space that will morph its branch
          // in case it's not in the same tree as the original fromEl
          // (Phoenix LiveView sometimes returns a cloned tree,
          //  but keyed lookups would still point to the original tree)
          if (boundaryEnabled && isBoundaryDescriptor(getKeySpaceBoundary(currentFromEl))) {
            var replacementDescriptor = getKeySpaceBoundary(currentFromEl);
            var replacementKey = (typeof replacementDescriptor === 'string' || typeof replacementDescriptor === 'number') ?
              replacementDescriptor :
              getNodeKey(currentFromEl);
            var replacementSpace = createKeySpace(currentFromEl, replacementKey, describeBoundary(currentFromEl, replacementKey));
            spaceByBoundary.set(currentFromEl, replacementSpace);
            indexTreeIntoSpace(replacementSpace, currentFromEl);
          } else {
            indexTreeIntoSpace(owningSpace, currentFromEl);
          }
        }

        // update attributes on original DOM element first
        morphAttrs(currentFromEl, toEl);
        // optional
        onElUpdated(currentFromEl);

        if (onBeforeElChildrenUpdated(currentFromEl, toEl) === false) {
          return;
        }
      }

      var childrenSpace = resolveChildrenSpace(currentFromEl, toEl, owningSpace);

      if (currentFromEl.nodeName !== 'TEXTAREA') {
        morphChildren(childrenSpace, currentFromEl, toEl);
      } else {
        specialElHandlers.TEXTAREA(currentFromEl, toEl);
      }

      // A private boundary space is fully processed once the boundary element's
      // own child walk completes (morphEl is the call that owns that walk; nested
      // morphEl calls for descendants share the same space and must not flush it
      // early). No node from a boundary index can be matched outside the boundary,
      // so its unmatched keyed nodes can be discarded right away. The root space
      // keeps the historical end-of-call flush so keyed top-level siblings can
      // still move during the walk.
      var ownedBoundarySpace = spaceByBoundary.get(currentFromEl);
      if (boundaryEnabled && ownedBoundarySpace && ownedBoundarySpace !== rootSpace) {
        flushSpaceRemovals(ownedBoundarySpace);
      }
    }

    function morphChildren(space, fromEl, toEl) {
      var skipFrom = skipFromChildren(fromEl, toEl);
      var curToNodeChild = toEl.firstChild;
      var curFromNodeChild = fromEl.firstChild;
      var curToNodeKey;
      var curFromNodeKey;

      var fromNextSibling;
      var toNextSibling;
      var matchingFromEl;

      // walk the children
      outer: while (curToNodeChild) {
        toNextSibling = curToNodeChild.nextSibling;
        curToNodeKey = getNodeKey(curToNodeChild);

        // walk the fromNode children all the way through
        while (!skipFrom && curFromNodeChild) {
          fromNextSibling = curFromNodeChild.nextSibling;

          if (curToNodeChild.isSameNode && curToNodeChild.isSameNode(curFromNodeChild)) {
            curToNodeChild = toNextSibling;
            curFromNodeChild = fromNextSibling;
            continue outer;
          }

          curFromNodeKey = getNodeKey(curFromNodeChild);

          var curFromNodeType = curFromNodeChild.nodeType;

          // this means if the curFromNodeChild doesnt have a match with the curToNodeChild
          var isCompatible = undefined;

          if (curFromNodeType === curToNodeChild.nodeType) {
            if (curFromNodeType === ELEMENT_NODE) {
              // Both nodes being compared are Element nodes

              if (curToNodeKey) {
                // The target node has a key so we want to match it up with the correct element
                // in the original DOM tree. Lookups are scoped to the current key space so a
                // same-keyed input inside another boundary can never be reused here.
                if (curToNodeKey !== curFromNodeKey) {
                  // The current element in the original DOM tree does not have a matching key so
                  // let's check our lookup to see if there is a matching element in the original
                  // DOM tree
                  if ((matchingFromEl = space.lookup[curToNodeKey])) {
                    if (fromNextSibling === matchingFromEl) {
                      // Special case for single element removals. To avoid removing the original
                      // DOM node out of the tree (since that can break CSS transitions, etc.),
                      // we will instead discard the current node and wait until the next
                      // iteration to properly match up the keyed target element with its matching
                      // element in the original tree
                      isCompatible = false;
                    } else {
                      // We found a matching keyed element somewhere in the original DOM tree.
                      // Let's move the original DOM node into the current position and morph
                      // it.

                      // NOTE: We use insertBefore instead of replaceChild because we want to go through
                      // the `removeNode()` function for the node that is being discarded so that
                      // all lifecycle hooks are correctly invoked
                      fromEl.insertBefore(matchingFromEl, curFromNodeChild);

                      // fromNextSibling = curFromNodeChild.nextSibling;

                      if (curFromNodeKey) {
                        // Since the node is keyed it might be matched up later so we defer
                        // the actual removal to later
                        addKeyedRemoval(space, curFromNodeKey);
                      } else {
                        // NOTE: we skip nested keyed nodes from being removed since there is
                        //       still a chance they will be matched up later
                        removeNode(curFromNodeChild, fromEl, true /* skip keyed nodes */, space);
                      }

                      curFromNodeChild = matchingFromEl;
                      curFromNodeKey = getNodeKey(curFromNodeChild);
                    }
                  } else {
                    // The nodes are not compatible since the "to" node has a key and there
                    // is no matching keyed node in the source tree
                    isCompatible = false;
                  }
                }
              } else if (curFromNodeKey) {
                // The original has a key
                isCompatible = false;
              }

              isCompatible = isCompatible !== false && compareNodeNames(curFromNodeChild, curToNodeChild);
              if (isCompatible) {
                // We found compatible DOM elements so transform
                // the current "from" node to match the current
                // target DOM node.
                // MORPH
                morphEl(curFromNodeChild, curToNodeChild, false, space);
              }

            } else if (curFromNodeType === TEXT_NODE || curFromNodeType == COMMENT_NODE) {
              // Both nodes being compared are Text or Comment nodes
              isCompatible = true;
              // Simply update nodeValue on the original node to
              // change the text value
              if (curFromNodeChild.nodeValue !== curToNodeChild.nodeValue) {
                curFromNodeChild.nodeValue = curToNodeChild.nodeValue;
              }

            }
          }

          if (isCompatible) {
            // Advance both the "to" child and the "from" child since we found a match
            // Nothing else to do as we already recursively called morphChildren above
            curToNodeChild = toNextSibling;
            curFromNodeChild = fromNextSibling;
            continue outer;
          }

          // No compatible match so remove the old node from the DOM and continue trying to find a
          // match in the original DOM. However, we only do this if the from node is not keyed
          // since it is possible that a keyed node might match up with a node somewhere else in the
          // target tree and we don't want to discard it just yet since it still might find a
          // home in the final DOM tree. After everything is done we will remove any keyed nodes
          // that didn't find a home
          if (curFromNodeKey) {
            // Since the node is keyed it might be matched up later so we defer
            // the actual removal to later
            addKeyedRemoval(space, curFromNodeKey);
          } else {
            // NOTE: we skip nested keyed nodes from being removed since there is
            //       still a chance they will be matched up later
            removeNode(curFromNodeChild, fromEl, true /* skip keyed nodes */, space);
          }

          curFromNodeChild = fromNextSibling;
        } // END: while(curFromNodeChild) {}

        // If we got this far then we did not find a candidate match for
        // our "to node" and we exhausted all of the children "from"
        // nodes. Therefore, we will just append the current "to" node
        // to the end
        if (curToNodeKey && (matchingFromEl = space.lookup[curToNodeKey]) && compareNodeNames(matchingFromEl, curToNodeChild)) {
          // MORPH
          if(!skipFrom){ addChild(fromEl, matchingFromEl); }
          morphEl(matchingFromEl, curToNodeChild, false, space);
        } else {
          var onBeforeNodeAddedResult = onBeforeNodeAdded(curToNodeChild);
          if (onBeforeNodeAddedResult !== false) {
            if (onBeforeNodeAddedResult) {
              curToNodeChild = onBeforeNodeAddedResult;
            }

            if (curToNodeChild.actualize) {
              curToNodeChild = curToNodeChild.actualize(fromEl.ownerDocument || doc);
            }
            addChild(fromEl, curToNodeChild);

            // A newly inserted boundary has no corresponding old boundary:
            // give its subtree a fresh, empty key index so the add walk can
            // never reuse (steal) keyed nodes from another boundary.
            var addedSpace = space;
            if (boundaryEnabled && curToNodeChild.nodeType === ELEMENT_NODE &&
                isBoundaryDescriptor(getKeySpaceBoundary(curToNodeChild))) {
              var addedDescriptor = getKeySpaceBoundary(curToNodeChild);
              var addedBoundaryKey = (typeof addedDescriptor === 'string' || typeof addedDescriptor === 'number') ?
                addedDescriptor :
                getNodeKey(curToNodeChild);
              addedSpace = createKeySpace(curToNodeChild, addedBoundaryKey, describeBoundary(curToNodeChild, addedBoundaryKey));
            }
            handleNodeAdded(addedSpace, curToNodeChild);
          }
        }

        curToNodeChild = toNextSibling;
        curFromNodeChild = fromNextSibling;
      }

      cleanupFromEl(space, fromEl, curFromNodeChild, curFromNodeKey);

      var specialElHandler = specialElHandlers[fromEl.nodeName];
      if (specialElHandler) {
        specialElHandler(fromEl, toEl);
      }
    } // END: morphChildren(...)

    var morphedNode = fromNode;
    var morphedNodeType = morphedNode.nodeType;
    var toNodeType = toNode.nodeType;

    if (!childrenOnly) {
      // Handle the case where we are given two DOM nodes that are not
      // compatible (e.g. <div> --> <span> or <div> --> TEXT)
      if (morphedNodeType === ELEMENT_NODE) {
        if (toNodeType === ELEMENT_NODE) {
          if (!compareNodeNames(fromNode, toNode)) {
            onNodeDiscarded(fromNode);
            morphedNode = moveChildren(fromNode, createElementNS(toNode.nodeName, toNode.namespaceURI));
          }
        } else {
          // Going from an element node to a text node
          morphedNode = toNode;
        }
      } else if (morphedNodeType === TEXT_NODE || morphedNodeType === COMMENT_NODE) { // Text or comment node
        if (toNodeType === morphedNodeType) {
          if (morphedNode.nodeValue !== toNode.nodeValue) {
            morphedNode.nodeValue = toNode.nodeValue;
          }

          return morphedNode;
        } else {
          // Text node to something else
          morphedNode = toNode;
        }
      }
    }

    if (morphedNode === toNode) {
      // The "to node" was not compatible with the "from node" so we had to
      // toss out the "from node" and use the "to node"
      onNodeDiscarded(fromNode);
    } else {
      if (toNode.isSameNode && toNode.isSameNode(morphedNode)) {
        return;
      }

      morphEl(morphedNode, toNode, childrenOnly, rootSpace);

      // We now need to loop over any keyed nodes that might need to be
      // removed. We only do the removal if we know that the keyed node
      // never found a match. When a keyed node is matched up we remove
      // it out of the key space lookup and we use the lookup to determine
      // if a keyed node has been matched up or not.
      flushSpaceRemovals(rootSpace);
    }

    if (!childrenOnly && morphedNode !== fromNode && fromNode.parentNode) {
      if (morphedNode.actualize) {
        morphedNode = morphedNode.actualize(fromNode.ownerDocument || doc);
      }
      // If we had to swap out the from node with a new node because the old
      // node was not compatible with the target node then we need to
      // replace the old DOM node in the original DOM tree. This is only
      // possible if the original DOM node was part of a DOM tree which
      // we know is the case if it has a parent node.
      fromNode.parentNode.replaceChild(morphedNode, fromNode);
    }

    return morphedNode;
  };
}
