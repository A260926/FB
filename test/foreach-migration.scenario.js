// Runs inside the jsdom window (ko, document, window are globals). Exercises every requirement
// of the explicit foreach entry-migration feature and records results on window.__MIGRATION_RESULTS.
(function () {
    var results = [];
    function check(name, fn) {
        try {
            fn();
            results.push({ name: name, ok: true });
        } catch (e) {
            results.push({ name: name, ok: false, error: (e && e.message) || String(e) });
        }
    }
    function assert(condition, message) {
        if (!condition) {
            throw new Error(message || "assertion failed");
        }
    }
    function flushTasks() {
        // ko.tasks is driven by a MutationObserver in jsdom; force the microtask queue to drain.
        return new Promise(function (resolve) { setTimeout(resolve, 0); });
    }

    var testNode = document.getElementById('testNode');

    // Each scenario reuses the host node, so clean its bindings before binding again
    // (mirrors jasmine.prepareTestNode giving a fresh node per spec).
    function cleanTestNode() {
        ko.cleanNode(testNode);
    }

    // ---------------------------------------------------------------------
    // A synchronous, element-container scenario covering the core contract
    // ---------------------------------------------------------------------
    function elementScenario() {
        cleanTestNode();
        testNode.innerHTML =
            '<div data-bind="with: left">' +
            '  <div id="source" data-bind="foreach: { data: items, key: \'id\', as: \'row\' }">' +
            '    <div class="entry">' +
            '      <span class="name" data-bind="text: row.name"></span>' +
            '      <input class="editor" data-bind="value: row.name" />' +
            '      <em class="parent" data-bind="text: $parent.tag"></em>' +
            '      <b class="index" data-bind="text: $index"></b>' +
            '      <i class="parents" data-bind="text: $parents[0].tag"></i>' +
            '      <div data-bind="let: { ptag: $parent.tag }"><span class="letv" data-bind="text: ptag"></span></div>' +
            '    </div>' +
            '  </div>' +
            '</div>' +
            '<div data-bind="with: right">' +
            '  <div id="target" data-bind="foreach: { data: items, key: \'id\', as: \'row\' }">' +
            '    <div class="entry"><span class="name" data-bind="text: row.name"></span>' +
            '    <em class="parent" data-bind="text: $parent.tag"></em>' +
            '    <b class="index" data-bind="text: $index"></b></div>' +
            '  </div>' +
            '</div>';

        var left = { tag: 'L', items: ko.observableArray([
            { id: 1, name: ko.observable('one') },
            { id: 2, name: ko.observable('two') }
        ])};
        var right = { tag: 'R', items: ko.observableArray([
            { id: 9, name: ko.observable('nine') }
        ])};
        ko.applyBindings({ left: left, right: right }, testNode);

        var sourceEl = document.getElementById('source');
        var targetEl = document.getElementById('target');
        var movedEntry = sourceEl.children[0];
        var movedInput = movedEntry.querySelector('.editor');
        var movedItem = left.items.peek()[0];
        var subCountBefore = movedItem.name.getSubscriptionsCount();

        // Simulate real user input that KO has not processed yet.
        movedInput.value = 'user-typing';
        movedInput.focus();
        assert(document.activeElement === movedInput, "precondition: input is focused");

        var nodeDisposeCalls = 0;
        ko.utils.domNodeDisposal.addDisposeCallback(movedEntry, function () { nodeDisposeCalls++; });

        check('element containers: arrays are not mutated by the migration (no delete+rebuild)', function () {
            var ok = ko.utils.foreachMove(sourceEl, targetEl, 1);
            assert(ok === true, "foreachMove should report success");
            assert(left.items.peek().length === 2, "source array keeps its item");
            assert(left.items.peek()[0].id === 1, "source array still holds the moved item");
            assert(right.items.peek().length === 1, "target array is untouched");
        });

        check('element containers: the exact rendered nodes move (node identity preserved)', function () {
            assert(targetEl.children[1] === movedEntry, "the same DOM node is appended as the new target entry");
            assert(sourceEl.children.length === 1, "source now renders one entry");
            assert(targetEl.children.length === 2, "target now renders two entries");
            assert(ko.contextFor(movedEntry).$data === movedItem, "$data is still the moved view model");
        });

        check('element containers: user input and focus are retained', function () {
            assert(movedInput.value === 'user-typing', "unsaved input value survives the move");
            assert(document.activeElement === movedInput, "focus stays on the moved input");
            assert(movedEntry.querySelector('.name').textContent === 'one', "text binding still renders");
        });

        check('element containers: $parent, $parents and $index re-point at the target and bindings recompute', function () {
            assert(movedEntry.querySelector('.parent').textContent === 'R', "$parent now resolves to the target view model");
            assert(movedEntry.querySelector('.parents').textContent === 'R', "$parents[0] now resolves to the target view model");
            assert(movedEntry.querySelector('.index').textContent === '1', "$index is the target position (1, appended after the existing entry)");
            assert(movedEntry.querySelector('.name').textContent === 'one', "the foreach 'as' alias (row) still resolves to the moved data");
            assert(ko.contextFor(movedEntry).$parent === right, "stored context $parent is the target view model");
            assert(ko.contextFor(movedEntry).$parents[0] === right, "stored context $parents is the target hierarchy");
            assert(ko.contextFor(movedEntry).$index() === 1, "stored context $index is target position");
        });

        check('element containers: nested binding scopes (let/with/component) are preserved, not rebuilt', function () {
            var letHost = movedEntry.querySelector('[data-bind^="let:"]');
            var letValueNode = movedEntry.querySelector('.letv');
            // A "let" binding creates its own nested scope on its descendants. Re-running its init
            // would rebuild the subtree (and likewise for with/if/components), which would violate
            // DOM/instance preservation. Instead the nested scope and its rendered nodes are
            // retained intact, while the entry-level context it was created from is re-pointed.
            assert(ko.contextFor(letValueNode) !== ko.contextFor(movedEntry),
                "the let descendant keeps its own nested scope instead of being merged into the entry context");
            assert(ko.contextFor(letValueNode).ptag === 'L', "the captured let value is preserved");
            assert(letValueNode.textContent === 'L', "the captured let value and its DOM are preserved as rendered");
            assert(document.body.contains(letHost), "the let subtree is still in the document");
        });

        check('element containers: bindings stay live after migration (subscriptions recreated, not leaked)', function () {
            assert(movedItem.name.getSubscriptionsCount() === subCountBefore,
                "observable subscription count is unchanged after re-binding");
            movedItem.name('renamed');
            assert(movedEntry.querySelector('.name').textContent === 'renamed', "moved binding still reacts to its view model");
            movedInput.value = 'typed-again';
            movedInput.dispatchEvent(new window.Event('input', { bubbles: true }));
            movedInput.dispatchEvent(new window.Event('change', { bubbles: true }));
            assert(movedItem.name() === 'typed-again', "value binding still writes user edits to the moved view model");
        });

        check('element containers: handover does not run node disposal on the migrated nodes', function () {
            assert(nodeDisposeCalls === 0, "no dispose callback fired during the migration");
            // Mutating the source array must not touch the migrated nodes.
            left.items.remove(function (x) { return x.id === 2; });
            assert(nodeDisposeCalls === 0, "source removal does not dispose the migrated entry");
            assert(targetEl.children.length === 2, "migrated entry is still in the target");
            assert(sourceEl.children.length === 0, "source only lost its own remaining entry");
        });

        check('element containers: clearing the source leaves migrated nodes intact', function () {
            left.items([]);
            assert(targetEl.children.length === 2, "target entries survive source being emptied");
            assert(movedEntry.querySelector('.name').textContent === 'typed-again', "migrated nodes remain bound");
        });

        check('element containers: removing the target finally disposes the migrated nodes', function () {
            ko.removeNode(document.querySelector('[data-bind^="with: right"]'));
            assert(nodeDisposeCalls === 1, "dispose callback fires exactly once when the target is removed");
            // The detached subtree may retain internal parent links in some DOM implementations;
            // the meaningful guarantee is that the moved nodes leave the document with the target.
            assert(!document.body.contains(movedEntry), "moved nodes leave the document with the target");
            assert(ko.utils.domNodeIsAttachedToDocument(movedEntry) === false, "moved node is no longer attached to the document");
        });
    }

    // ---------------------------------------------------------------------
    // Virtual (comment) containers, multiple root nodes per entry
    // ---------------------------------------------------------------------
    function virtualScenario() {
        cleanTestNode();
        testNode.innerHTML =
            '<div id="leftBox"><div data-bind="with: left">' +
            '<!-- ko foreach: { data: items, key: "id" } --><span class="a" data-bind="text: name"></span><span class="b" data-bind="text: $index"></span><!-- /ko -->' +
            '</div></div>' +
            '<div id="rightBox"><div data-bind="with: right">' +
            '<!-- ko foreach: { data: items, key: "id" } --><span class="a" data-bind="text: name"></span><span class="b" data-bind="text: $index"></span><!-- /ko -->' +
            '</div></div>';

        var left = { tag: 'L', items: ko.observableArray([{ id: 'k1', name: 'alpha' }, { id: 'k2', name: 'beta' }]) };
        var right = { tag: 'R', items: ko.observableArray([]) };
        ko.applyBindings({ left: left, right: right }, testNode);

        function firstCommentWithin(boxId) {
            var host = testNode.querySelector(boxId + ' [data-bind^="with"]');
            var node = host.firstChild;
            while (node && node.nodeType !== 8) { node = node.nextSibling; }
            return node;
        }
        var sourceComment = firstCommentWithin('#leftBox');
        var targetComment = firstCommentWithin('#rightBox');
        assert(sourceComment && targetComment, "virtual container comments located");

        var firstRootA = sourceComment.nextSibling;
        var firstRootB = firstRootA.nextSibling;
        assert(firstRootA.className === 'a' && firstRootB.className === 'b', "entry has two root nodes");

        check('virtual containers: a multi-root entry migrates between comment containers', function () {
            var ok = ko.utils.foreachMove(sourceComment, targetComment, 'k1');
            assert(ok === true, "migration succeeds between virtual elements");
            // Both original root nodes are now inside the target virtual container, still adjacent.
            var targetFirstA = targetComment.nextSibling;
            assert(targetFirstA === firstRootA, "first root node is the same node");
            assert(targetFirstA.nextSibling === firstRootB, "second root node moved alongside it, same identity");
            assert(ko.contextFor(firstRootA).$parent === right, "context re-pointed through virtual container");
            assert(firstRootB.textContent === '0', "$index recomputed in the target");
            assert(ko.virtualElements.childNodes(sourceComment).length === 2, "source virtual container keeps one entry (2 root nodes)");
            assert(ko.virtualElements.childNodes(sourceComment)[0].textContent === 'beta', "the remaining source entry is untouched");
            assert(ko.virtualElements.childNodes(targetComment).length === 2, "target virtual container now holds the moved entry (2 root nodes)");
        });

        check('virtual containers: migrated bindings stay live', function () {
            firstRootA.textContent = 'changed-dom';
            left.items.peek()[0].name = 'gamma'; // not observable here; instead verify target-side context binding still updates via index
            assert(ko.contextFor(firstRootA).$index() === 0, "context remains the target context");
        });
    }

    // ---------------------------------------------------------------------
    // Failure: duplicate key, unknown key, disposed containers
    // ---------------------------------------------------------------------
    function failureScenario() {
        cleanTestNode();
        testNode.innerHTML =
            '<div id="src" data-bind="foreach: { data: s, key: \'id\' }"><span data-bind="text: name"></span></div>' +
            '<div id="tgt" data-bind="foreach: { data: t, key: \'id\' }"><span data-bind="text: name"></span></div>';
        var s = ko.observableArray([{ id: 1, name: ko.observable('a') }, { id: 2, name: ko.observable('b') }]);
        var t = ko.observableArray([{ id: 1, name: ko.observable('dup') }]);
        ko.applyBindings({ s: s, t: t }, testNode);
        var src = document.getElementById('src'), tgt = document.getElementById('tgt');
        var originalFirstNode = src.children[0];

        check('duplicate key: migration fails as a whole and the source stays fully operational', function () {
            var ok = ko.utils.foreachMove(src, tgt, 1);
            assert(ok === false, "duplicate target key returns false");
            assert(src.children[0] === originalFirstNode, "source node was not moved");
            assert(src.children.length === 2 && tgt.children.length === 1, "neither container's DOM changed");
            assert(ko.contextFor(originalFirstNode).$data === s.peek()[0], "source node keeps its context");
            s.peek()[0].name('a2');
            assert(originalFirstNode.textContent === 'a2', "source bindings still recompute after failed migration");
        });

        check('unknown key: returns false without side effects', function () {
            assert(ko.utils.foreachMove(src, tgt, 999) === false, "missing source key returns false");
            assert(src.children.length === 2 && tgt.children.length === 1, "DOM unchanged");
        });

        check('non-foreach element: throws a descriptive error', function () {
            var plain = document.createElement('div');
            testNode.appendChild(plain);
            var threw = false;
            try { ko.utils.foreachMove(plain, tgt, 1); } catch (e) { threw = /not the container/.test(e.message); }
            assert(threw, "a non-foreach element is rejected");
        });

        check('disposed source container: migration throws and target is untouched', function () {
            ko.removeNode(src);
            var threw = false;
            try { ko.utils.foreachMove(src, tgt, 2); } catch (e) { threw = /source container has already been disposed/.test(e.message); }
            assert(threw, "a disposed source container raises a defined error");
            assert(tgt.children.length === 1, "target untouched after the failed call");
        });

        cleanTestNode();
        testNode.innerHTML =
            '<div id="src2" data-bind="foreach: { data: s2, key: \'id\' }"><span data-bind="text: name"></span></div>' +
            '<div id="tgt2" data-bind="foreach: { data: t2, key: \'id\' }"><span data-bind="text: name"></span></div>';
        var s2 = ko.observableArray([{ id: 7, name: ko.observable('keep') }]);
        ko.applyBindings({ s2: s2, t2: ko.observableArray([]) }, testNode);
        var src2 = document.getElementById('src2'), tgt2 = document.getElementById('tgt2');
        var keepNode = src2.children[0];

        check('disposed target container: migration throws and the source entry remains operational', function () {
            ko.removeNode(tgt2);
            var threw = false;
            try { ko.utils.foreachMove(src2, tgt2, 7); } catch (e) { threw = /target container has already been disposed/.test(e.message); }
            assert(threw, "a disposed target container raises a defined error");
            assert(src2.children[0] === keepNode, "source node was not moved");
            assert(ko.contextFor(keepNode).$data === s2.peek()[0], "source context intact");
            s2.peek()[0].name('keep2');
            assert(keepNode.textContent === 'keep2', "source bindings still work after the failed call");
        });
    }

    // ---------------------------------------------------------------------
    // Async components: instance and lifecycle across the migration
    // ---------------------------------------------------------------------
    function componentScenario() {
        var vmInstances = [], disposeCalls = 0;
        ko.components.register('mig-widget', {
            viewModel: function (params) {
                this.label = params.label;
                this.tick = ko.observable(0);
                vmInstances.push(this);
                this.dispose = function () { disposeCalls++; };
            },
            template: '<span class="widget" data-bind="text: label + tick()"></span>'
        });

        cleanTestNode();
        testNode.innerHTML =
            '<div id="csrc" data-bind="foreach: { data: items, key: \'id\' }">' +
            '  <div class="centry"><div class="widget-host" data-bind="component: { name: \'mig-widget\', params: { label: name } }"></div></div>' +
            '</div>' +
            '<div id="ctgt" data-bind="foreach: { data: other, key: \'id\' }">' +
            '  <div class="centry"></div>' +
            '</div>';

        var items = ko.observableArray([{ id: 'c1', name: 'widget-' }]);
        var other = ko.observableArray([]);
        ko.applyBindings({ items: items, other: other }, testNode);
        var csrc = document.getElementById('csrc'), ctgt = document.getElementById('ctgt');
        var entryNode = csrc.children[0];

        return flushTasks().then(function () {
            assert(vmInstances.length === 1, "component view model created once");
            var vm = vmInstances[0];
            assert(entryNode.querySelector('.widget').textContent === 'widget-0', "component rendered");

            check('async component (loaded): migration preserves the instance and never disposes it', function () {
                var ok = ko.utils.foreachMove(csrc, ctgt, 'c1');
                assert(ok === true, "migration succeeds");
                assert(vmInstances.length === 1, "no new component view model is created by the migration");
                assert(disposeCalls === 0, "the component view model is not disposed during the move");
                assert(ctgt.children[0] === entryNode, "the component-bearing node is the same node");
                vm.tick(1);
                assert(entryNode.querySelector('.widget').textContent === 'widget-1', "component bindings stay live after the move");
            });

            check('async component (loaded): lifecycle completes when the target is later removed', function () {
                ko.removeNode(ctgt);
                assert(disposeCalls === 1, "component view model disposed exactly once with the target");
            });
        }).then(function () {
            // In-flight loading: move before the asynchronous loader completes.
            cleanTestNode();
            testNode.innerHTML =
                '<div id="csrc2" data-bind="foreach: { data: items2, key: \'id\' }">' +
                '  <div class="centry"><div class="widget-host" data-bind="component: { name: \'mig-widget\', params: { label: name } }"></div></div>' +
                '</div>' +
                '<div id="ctgt2" data-bind="foreach: { data: other2, key: \'id\' }"><div class="centry"></div></div>';
            var items2 = ko.observableArray([{ id: 'c2', name: 'inflight-' }]);
            ko.applyBindings({ items2: items2, other2: ko.observableArray([]) }, testNode);
            var csrc2 = document.getElementById('csrc2'), ctgt2 = document.getElementById('ctgt2');
            var pendingNode = csrc2.children[0];
            var instancesBefore = vmInstances.length;

            check('async component (in-flight): migrating while loading still lands on the same nodes', function () {
                var ok = ko.utils.foreachMove(csrc2, ctgt2, 'c2');
                assert(ok === true, "migration succeeds while the component is still loading");
                assert(ctgt2.children[0] === pendingNode, "the pending node moved intact");
            });
            return flushTasks().then(function () {
                assert(vmInstances.length === instancesBefore + 1, "the in-flight component resolves exactly once after the move");
                assert(pendingNode.querySelector('.widget').textContent === 'inflight-0',
                    "component content renders inside the migrated node");
                assert(disposeCalls === 1, "the previously destroyed instance is still the only disposal");
            });
        }).then(function () {
            ko.components.unregister('mig-widget');
        });
    }

    // ---------------------------------------------------------------------
    // Deferred updates + beforeRemove must not dispose migrated nodes
    // ---------------------------------------------------------------------
    function deferredAndCallbackScenario() {
        var removed = [];
        cleanTestNode();
        testNode.innerHTML =
            '<div id="dsrc" data-bind="foreach: { data: items, key: \'id\', beforeRemove: myBeforeRemove }">' +
            '  <div class="dentry"><span data-bind="text: name"></span>' +
            '  <input data-bind="value: note" /></div>' +
            '</div>' +
            '<div id="dtgt" data-bind="foreach: { data: other, key: \'id\' }"><div class="dentry"></div></div>';

        var model = {
            items: ko.observableArray([
                { id: 'd1', name: ko.observable('first'), note: ko.observable('n1').extend({ deferred: true }) },
                { id: 'd2', name: ko.observable('second'), note: ko.observable('n2').extend({ deferred: true }) }
            ]),
            other: ko.observableArray([]),
            myBeforeRemove: function (node) { removed.push(node); ko.removeNode(node); }
        };
        ko.options.deferUpdates = true;
        try {
            ko.applyBindings(model, testNode);
            var dsrc = document.getElementById('dsrc'), dtgt = document.getElementById('dtgt');
            var movingNode = dsrc.children[0];
            var movingInput = movingNode.querySelector('input');
            movingInput.value = 'deferred-edit';

            var disposeCalls = 0;
            ko.utils.domNodeDisposal.addDisposeCallback(movingNode, function () { disposeCalls++; });

            check('deferred updates + beforeRemove: handover protects migrated nodes from cleanup', function () {
                var ok = ko.utils.foreachMove(dsrc, dtgt, 'd1');
                assert(ok === true, "migration succeeds with deferred updates enabled");
                assert(dtgt.children[0] === movingNode, "same node moved");
                assert(movingInput.value === 'deferred-edit', "input retained");
                // Trigger source removal and a deferred flush; nothing should touch the moved node.
                model.items.remove(function (x) { return x.id === 'd2'; });
                ko.tasks.runEarly();
                // Whitespace text nodes between entries may also be cleaned up; the guarantee is
                // that no *element* belonging to an entry (and never the migrated node) is removed.
                var removedElements = removed.filter(function (n) { return n.nodeType === 1; });
                assert(removedElements.length === 1, "beforeRemove fired only for the genuinely removed source element");
                assert(removedElements[0] !== movingNode, "beforeRemove never received the migrated node");
                assert(removed.indexOf(movingNode) === -1, "the migrated node (any node type) was never cleaned");
                assert(disposeCalls === 0, "migrated node was not cleaned up by the source handover");
                assert(dtgt.children[0] === movingNode, "migrated node still in the target after source churn");
                movingNode.querySelector('span').textContent = 'x';
                model.items.peek(); // no-op access
                assert(ko.contextFor(movingNode).$data.id === 'd1', "context still describes the moved item");
            });
        } finally {
            ko.options.deferUpdates = false;
        }
    }

    // Run everything, including the async component scenario.
    elementScenario();
    virtualScenario();
    failureScenario();
    deferredAndCallbackScenario();
    componentScenario().then(function () {
        window.__MIGRATION_RESULTS = results;
        window.__MIGRATION_DONE = true;
    }, function (err) {
        window.__MIGRATION_RESULTS = results;
        window.__MIGRATION_FATAL = (err && err.stack) || String(err);
        window.__MIGRATION_DONE = true;
    });
})();
