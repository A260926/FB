// Explicit item migration between two "foreach" (template/foreach) binding containers.
//
// Unlike removing an item from the source observable array and pushing it onto the target
// array (which destroys the rendered nodes and rebuilds them), ko.utils.foreachMove moves the
// *already rendered* DOM nodes of an entry into another container while preserving:
//   * the exact DOM nodes (node identity, user input, focus),
//   * every component instance and its view model,
//   * all active bindings and their subscriptions (nothing is disposed or re-created), and
// it re-points the binding context of the moved entry at the target container so that
// $parent, $parents, $index, the "as" alias and any custom context properties resolve against
// the target, re-evaluating every binding that depends on them.
(function () {
    var registryDomDataKey = ko.utils.domData.nextKey(),
        itemDomDataKey = ko.utils.domData.nextKey(),
        // A plain (non-domData) node property: it survives ko.cleanNode, which clears the domData
        // store, so a removed container still reports itself as disposed even after clean-up.
        disposedContainerExpando = "__ko_foreachContainerDisposed__";

    function realParentOf(containerNode) {
        // A virtual (comment) container renders its children onto its real parent element.
        return containerNode.nodeType === 8 ? containerNode.parentNode : containerNode;
    }

    // ---------------------------------------------------------------------------
    // Container registry
    //
    // Each foreach binding registers the bookkeeping it already maintains, so the migration
    // code never has to reach into private rendering internals.
    // ---------------------------------------------------------------------------
    function getRegistry(containerNode, createIfNotFound) {
        var registry = ko.utils.domData.get(containerNode, registryDomDataKey);
        if (!registry && createIfNotFound) {
            registry = {
                containerNode: containerNode,
                parentContext: null,
                as: null,
                noChildContext: false,
                keyAccessor: null,
                entries: [],          // entries in rendered order
                entriesByKey: {}      // stable key -> entry (only for keyed entries)
            };
            ko.utils.domData.set(containerNode, registryDomDataKey, registry);
        }
        return registry;
    }

    function registerForeach(containerNode, config) {
        // A node that is bound again (after clean-up) is a live container again.
        containerNode[disposedContainerExpando] = false;
        var registry = getRegistry(containerNode, true);
        registry.parentContext = config.parentContext;
        registry.as = config.as;
        registry.noChildContext = !!config.noChildContext;
        registry.keyAccessor = config.keyAccessor || null;
        return registry;
    }

    function unregisterForeach(containerNode) {
        var registry = getRegistry(containerNode, false);
        if (registry) {
            // The container is being disposed: detach every entry so a migration in flight
            // against it fails instead of operating on nodes that are being torn down.
            for (var i = 0; i < registry.entries.length; i++) {
                registry.entries[i].registry = null;
            }
            ko.utils.domData.set(containerNode, registryDomDataKey, undefined);
        }
        // Tombstone survives the upcoming ko.cleanNode (which only clears the domData store).
        containerNode[disposedContainerExpando] = true;
    }

    function resolveItemKey(keyAccessor, arrayEntry) {
        if (!keyAccessor) {
            return null;
        }
        var key = typeof keyAccessor === "function" ? keyAccessor(arrayEntry) : arrayEntry[keyAccessor];
        return (key === undefined || key === null) ? null : key;
    }

    // ---------------------------------------------------------------------------
    // Entry bookkeeping (one record per rendered array item)
    // ---------------------------------------------------------------------------
    function registerRenderedEntry(containerNode, arrayEntry, indexObservable, nodes, bindingContext, keyAccessor) {
        var registry = getRegistry(containerNode, true);
        pruneStaleEntries(registry);
        var key = resolveItemKey(keyAccessor, arrayEntry);
        var entry = {
            key: key,
            arrayEntry: arrayEntry,
            indexObservable: indexObservable,
            nodes: nodes,
            context: bindingContext,
            registry: registry
        };
        registry.entries.push(entry);
        if (key !== null) {
            registry.entriesByKey[key] = entry;
        }
        for (var i = 0; i < nodes.length; i++) {
            ko.utils.domData.set(nodes[i], itemDomDataKey, entry);
        }
        return entry;
    }

    function detachEntry(registry, entry) {
        var index = ko.utils.arrayIndexOf(registry.entries, entry);
        if (index >= 0) {
            registry.entries.splice(index, 1);
        }
        if (entry.key !== null && registry.entriesByKey[entry.key] === entry) {
            delete registry.entriesByKey[entry.key];
        }
        for (var i = 0; i < entry.nodes.length; i++) {
            ko.utils.domData.set(entry.nodes[i], itemDomDataKey, undefined);
        }
        entry.registry = null;
    }

    function entryIsInContainer(registry, entry) {
        if (!entry.nodes.length) {
            return false;
        }
        var parent = realParentOf(registry.containerNode);
        return parent && ko.utils.domNodeIsContainedBy(entry.nodes[0], parent);
    }

    // Drop records whose nodes have already been removed by the normal foreach diffing path
    // (item deletion, beforeRemove animations, container clearing).
    function pruneStaleEntries(registry) {
        for (var i = registry.entries.length - 1; i >= 0; i--) {
            var entry = registry.entries[i];
            if (!entryIsInContainer(registry, entry)) {
                if (entry.key !== null && registry.entriesByKey[entry.key] === entry) {
                    delete registry.entriesByKey[entry.key];
                }
                registry.entries.splice(i, 1);
                entry.registry = null;
            }
        }
    }

    function findEntryByKey(registry, key) {
        if (key === undefined || key === null) {
            return null;
        }
        pruneStaleEntries(registry);
        return registry.entriesByKey[key] || null;
    }

    // ---------------------------------------------------------------------------
    // Binding-context re-targeting
    //
    // Builds a fresh item context whose hierarchy is rooted at the *target* container, but
    // which keeps the same $data / $rawData as the moved entry. Re-binding the moved nodes to
    // that context (via ko.rebindNodeBindingContext) makes context-dependent bindings
    // ($parent, $parents, $index, "as" aliases, let/using properties) recompute.
    // ---------------------------------------------------------------------------
    function createRetargetedContext(registry, entry, newIndexObservable) {
        var targetParent = registry.parentContext,
            asName = registry.as;

        return targetParent['createChildContext'](entry.arrayEntry, {
            'as': asName,
            'noChildContext': registry.noChildContext,
            'extend': function (context) {
                context['$index'] = newIndexObservable;
                if (asName) {
                    context[asName + "Index"] = newIndexObservable;
                }
            }
        });
    }

    // Re-bind every node that shared the entry's own binding context. Nodes belonging to a
    // nested binding scope (component, with/if/let/using, nested foreach) keep their own
    // context object and are skipped, so the component instances and subtrees are preserved.
    function retargetEntryContext(registry, entry, newIndexObservable) {
        var oldContext = entry.context,
            newContext = createRetargetedContext(registry, entry, newIndexObservable);

        walkEntryNodes(entry.nodes, function (node) {
            if (ko.contextFor(node) === oldContext) {
                ko.rebindNodeBindingContext(node, newContext);
            }
        });

        entry.context = newContext;
        return newContext;
    }

    function walkEntryNodes(nodes, action) {
        for (var i = 0; i < nodes.length; i++) {
            var root = nodes[i];
            if (root.nodeType === 1 || root.nodeType === 8) {
                action(root);
                if (root.nodeType === 1 && root.getElementsByTagName) {
                    var descendants = root.getElementsByTagName('*');
                    for (var j = 0; j < descendants.length; j++) {
                        action(descendants[j]);
                    }
                }
            }
        }
    }

    // ---------------------------------------------------------------------------
    // DOM movement (works for both real elements and comment-based virtual containers)
    // ---------------------------------------------------------------------------
    function moveNodesIntoContainer(registry, nodes, insertAfterNode) {
        var containerNode = registry.containerNode,
            anchor = insertAfterNode || null;
        for (var i = 0; i < nodes.length; i++) {
            ko.virtualElements.insertAfter(containerNode, nodes[i], anchor);
            anchor = nodes[i];
        }
    }

    // ---------------------------------------------------------------------------
    // Validation
    // ---------------------------------------------------------------------------
    function resolveRegistry(containerElement, role) {
        if (!containerElement || !containerElement.nodeType) {
            throw new Error("foreachMove: a source and target container element (or virtual element) are required");
        }
        var registry = getRegistry(containerElement, false);
        if (!registry) {
            if (containerElement[disposedContainerExpando]) {
                // Distinguish a torn-down foreach container from an element that was never one.
                throw new Error("foreachMove: the " + role + " container has already been disposed");
            }
            throw new Error("foreachMove: the element is not the container of an active 'foreach' binding");
        }
        return registry;
    }

    function isContainerAlive(registry, role) {
        // A container counts as disposed once it has been torn down (tombstone) or detached from
        // the document. The registry's own dispose callback sets the tombstone explicitly.
        var node = registry.containerNode;
        if (node[disposedContainerExpando] || !ko.utils.domNodeIsAttachedToDocument(node)) {
            throw new Error("foreachMove: the " + role + " container has already been disposed");
        }
        return true;
    }

    // ---------------------------------------------------------------------------
    // Public API
    // ---------------------------------------------------------------------------
    // ko.utils.foreachMove(sourceElement, targetElement, key [, options])
    //
    // Moves the rendered entry identified by `key` from the source foreach container to the
    // target foreach container, keeping its DOM nodes, component instances and subscriptions.
    //
    // Returns true when the entry was moved. Returns false (without changing anything) when the
    // source has no entry with that key, or the target already contains an entry with that key.
    // Throws when either argument is not an active foreach container, when both refer to the
    // same container, or when either container has already been disposed/detached.
    ko.utils.foreachMove = function (sourceElement, targetElement, key, options) {
        options = options || {};
        var sourceRegistry = resolveRegistry(sourceElement, "source"),
            targetRegistry = resolveRegistry(targetElement, "target");

        if (sourceRegistry === targetRegistry) {
            throw new Error("foreachMove: the source and target containers are the same element");
        }
        isContainerAlive(sourceRegistry, "source");
        isContainerAlive(targetRegistry, "target");

        pruneStaleEntries(sourceRegistry);
        pruneStaleEntries(targetRegistry);

        var entry = findEntryByKey(sourceRegistry, key);
        if (!entry) {
            return false;
        }
        if (findEntryByKey(targetRegistry, key)) {
            // Duplicate key in the destination: fail the whole migration and leave the source
            // entry (and its nodes) fully operational.
            return false;
        }

        // Keep the focused element so re-parenting doesn't lose the user's focus.
        var ownerDocument = sourceRegistry.containerNode.ownerDocument,
            activeElement = null;
        try {
            activeElement = ownerDocument.activeElement;
        } catch (e) { /* older browsers may throw while the document is loading */ }

        var targetPosition = targetRegistry.entries.length,
            newIndexObservable = ko.observable(targetPosition),
            lastTargetEntry = targetRegistry.entries[targetPosition - 1],
            insertAfterNode = lastTargetEntry ? lastTargetEntry.nodes[lastTargetEntry.nodes.length - 1] : null;

        // 1. Detach the entry from the source registry *before* touching the DOM. From this
        //    point on, any source-side removal callback, node clean-up or deferred (scheduled)
        //    recomputation triggered by the handover ignores the migrated nodes instead of
        //    disposing them.
        detachEntry(sourceRegistry, entry);

        // 2. Move the original, already-rendered nodes (no cloning, no clean-up) into the
        //    target container, appending them after the current last entry.
        moveNodesIntoContainer(targetRegistry, entry.nodes, insertAfterNode);

        // 3. Adopt the entry into the target registry and tag every moved node with it.
        entry.registry = targetRegistry;
        entry.indexObservable = newIndexObservable;
        entry.key = key;
        targetRegistry.entries.push(entry);
        targetRegistry.entriesByKey[key] = entry;
        for (var i = 0; i < entry.nodes.length; i++) {
            ko.utils.domData.set(entry.nodes[i], itemDomDataKey, entry);
        }

        // 4. Re-point the binding context at the target. Bindings depending on $parent,
        //    $parents, $index or aliases recompute against the target context.
        retargetEntryContext(targetRegistry, entry, newIndexObservable);

        // Browsers commonly drop focus when an element is re-parented; restore it.
        if (activeElement && ownerDocument.activeElement !== activeElement && typeof activeElement.focus === "function") {
            activeElement.focus();
        }

        if (typeof options['onMoved'] === "function") {
            options['onMoved'](entry.nodes, entry.arrayEntry);
        }
        return true;
    };

    ko.utils.foreachMigration = {
        registerForeach: registerForeach,
        unregisterForeach: unregisterForeach,
        registerRenderedEntry: registerRenderedEntry,
        getRegistry: getRegistry,
        entryForNode: function (node) {
            return ko.utils.domData.get(node, itemDomDataKey);
        }
    };

    ko.exportSymbol('utils.foreachMove', ko.utils.foreachMove);
    ko.exportSymbol('utils.foreachMigration', ko.utils.foreachMigration);
})();
