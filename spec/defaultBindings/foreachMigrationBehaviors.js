describe('Binding: Foreach explicit item migration (ko.utils.foreachMove)', function () {
    beforeEach(jasmine.prepareTestNode);

    it('Moves the exact rendered nodes between element containers without touching the arrays', function () {
        testNode.innerHTML =
            '<div data-bind="with: left"><div id="source" data-bind="foreach: { data: items, key: \'id\' }">' +
            '<div class="entry"><span data-bind="text: name"></span></div></div></div>' +
            '<div data-bind="with: right"><div id="target" data-bind="foreach: { data: items, key: \'id\' }">' +
            '<div class="entry"><span data-bind="text: name"></span></div></div></div>';
        var left = { items: ko.observableArray([{ id: 1, name: 'one' }, { id: 2, name: 'two' }]) };
        var right = { items: ko.observableArray([{ id: 9, name: 'nine' }]) };
        ko.applyBindings({ left: left, right: right }, testNode);

        var sourceEl = document.getElementById('source'), targetEl = document.getElementById('target');
        var movedNode = sourceEl.childNodes[0];
        expect(ko.utils.foreachMove(sourceEl, targetEl, 1)).toBe(true);

        // Same node, relocated (not rebuilt).
        expect(targetEl.childNodes[1]).toBe(movedNode);
        expect(sourceEl.childNodes.length).toBe(1);
        expect(targetEl.childNodes.length).toBe(2);

        // Neither underlying array is mutated: this is a node migration, not a data move.
        expect(left.items().length).toBe(2);
        expect(left.items()[0].id).toBe(1);
        expect(right.items().length).toBe(1);
    });

    it('Re-points $parent, $parents, $index and the as-alias at the target and recomputes bindings', function () {
        testNode.innerHTML =
            '<div data-bind="with: left"><div id="source" data-bind="foreach: { data: items, key: \'id\', as: \'row\' }">' +
            '<div class="entry">' +
            '<span class="name" data-bind="text: row.name"></span>' +
            '<em class="parent" data-bind="text: $parent.tag"></em>' +
            '<i class="parents" data-bind="text: $parents[0].tag"></i>' +
            '<b class="index" data-bind="text: $index"></b>' +
            '</div></div></div>' +
            '<div data-bind="with: right"><div id="target" data-bind="foreach: { data: items, key: \'id\', as: \'row\' }">' +
            '<div class="entry"></div></div></div>';
        var left = { tag: 'L', items: ko.observableArray([{ id: 1, name: 'one' }]) };
        var right = { tag: ko.observable('R'), items: ko.observableArray([{ id: 9, name: 'nine' }]) };
        ko.applyBindings({ left: left, right: right }, testNode);

        var sourceEl = document.getElementById('source'), targetEl = document.getElementById('target');
        var movedNode = sourceEl.childNodes[0];
        ko.utils.foreachMove(sourceEl, targetEl, 1);

        expect(movedNode.querySelector('.parent').textContent).toBe('R');
        expect(movedNode.querySelector('.parents').textContent).toBe('R');
        expect(movedNode.querySelector('.index').textContent).toBe('1');
        expect(movedNode.querySelector('.name').textContent).toBe('one');

        var context = ko.contextFor(movedNode);
        expect(context.$parent).toBe(right);
        expect(context.$parents[0]).toBe(right);
        expect(context.$index()).toBe(1);

        // The re-evaluated binding now subscribes to the *target* parent's observable: changing it
        // recomputes the migrated binding even though the node was rendered by the source container.
        right.tag('R2');
        expect(movedNode.querySelector('.parent').textContent).toBe('R2');
    });

    it('Preserves user input, focus and observable subscriptions across the move', function () {
        testNode.innerHTML =
            '<div id="source" data-bind="foreach: { data: items, key: \'id\' }">' +
            '<div class="entry"><input data-bind="value: name" /></div></div>' +
            '<div id="target" data-bind="foreach: { data: other, key: \'id\' }"><div class="entry"></div></div>';
        var model = {
            items: ko.observableArray([{ id: 1, name: ko.observable('a') }]),
            other: ko.observableArray([])
        };
        ko.applyBindings(model, testNode);

        var sourceEl = document.getElementById('source'), targetEl = document.getElementById('target');
        var movedNode = sourceEl.childNodes[0], input = movedNode.querySelector('input');
        var item = model.items()[0];
        var subscriptionsBefore = item.name.getSubscriptionsCount();

        input.value = 'unsaved typing';
        input.focus();
        expect(document.activeElement).toBe(input);

        ko.utils.foreachMove(sourceEl, targetEl, 1);

        expect(targetEl.childNodes[0]).toBe(movedNode);
        expect(input.value).toBe('unsaved typing');
        expect(document.activeElement).toBe(input);
        // No leaked or duplicated subscriptions from re-binding.
        expect(item.name.getSubscriptionsCount()).toBe(subscriptionsBefore);

        // The value binding still reads and writes the same view model.
        item.name('from-model');
        expect(input.value).toBe('from-model');
        input.value = 'from-input';
        ko.utils.triggerEvent(input, 'change');
        expect(item.name()).toBe('from-input');
    });

    it('Does not run removal callbacks, node cleanup or deferred work on the migrated nodes', function () {
        var removed = [], disposeCalls = 0;
        testNode.innerHTML =
            '<div id="source" data-bind="foreach: { data: items, key: \'id\', beforeRemove: myBeforeRemove }">' +
            '<div class="entry"><span data-bind="text: name"></span></div></div>' +
            '<div id="target" data-bind="foreach: { data: other, key: \'id\' }"><div class="entry"></div></div>';
        var model = {
            items: ko.observableArray([
                { id: 1, name: 'one' },
                { id: 2, name: 'two' }
            ]),
            other: ko.observableArray([]),
            myBeforeRemove: function (node) { removed.push(node); ko.removeNode(node); }
        };
        ko.options.deferUpdates = true;
        try {
            ko.applyBindings(model, testNode);
            var sourceEl = document.getElementById('source'), targetEl = document.getElementById('target');
            var movedNode = sourceEl.childNodes[0];
            ko.utils.domNodeDisposal.addDisposeCallback(movedNode, function () { disposeCalls++; });

            expect(ko.utils.foreachMove(sourceEl, targetEl, 1)).toBe(true);
            // Removing a genuinely deleted source item and flushing deferred work must not touch it.
            model.items.remove(function (x) { return x.id === 2; });
            ko.tasks.runEarly();

            expect(disposeCalls).toBe(0);
            expect(ko.utils.arrayIndexOf(removed, movedNode)).toBe(-1);
            expect(targetEl.childNodes[0]).toBe(movedNode);
            expect(ko.contextFor(movedNode).$data.id).toBe(1);
        } finally {
            ko.options.deferUpdates = false;
        }
    });

    it('Keeps the migrated entry alive when the source is emptied, and disposes it only with the target', function () {
        testNode.innerHTML =
            '<div id="source" data-bind="foreach: { data: items, key: \'id\' }"><div class="entry"></div></div>' +
            '<div id="target" data-bind="foreach: { data: other, key: \'id\' }"><div class="entry"></div></div>';
        var model = { items: ko.observableArray([{ id: 1 }]), other: ko.observableArray([]) };
        ko.applyBindings(model, testNode);

        var sourceEl = document.getElementById('source'), targetEl = document.getElementById('target');
        var movedNode = sourceEl.childNodes[0];
        var disposeCalls = 0;
        ko.utils.domNodeDisposal.addDisposeCallback(movedNode, function () { disposeCalls++; });

        ko.utils.foreachMove(sourceEl, targetEl, 1);
        model.items([]); // empty the source container
        expect(targetEl.childNodes[0]).toBe(movedNode);
        expect(disposeCalls).toBe(0);

        ko.removeNode(targetEl); // remove the target container
        expect(disposeCalls).toBe(1);
        expect(ko.utils.domNodeIsAttachedToDocument(movedNode)).toBe(false);
    });

    it('Supports comment-based virtual containers and entries with several root nodes', function () {
        testNode.innerHTML =
            '<div id="leftBox"><div data-bind="with: left"><!-- ko foreach: { data: items, key: "id" } -->' +
            '<span class="a" data-bind="text: name"></span><span class="b" data-bind="text: $index"></span><!-- /ko --></div></div>' +
            '<div id="rightBox"><div data-bind="with: right"><!-- ko foreach: { data: items, key: "id" } -->' +
            '<span class="a" data-bind="text: name"></span><span class="b" data-bind="text: $index"></span><!-- /ko --></div></div>';
        var left = { items: ko.observableArray([{ id: 'k1', name: 'alpha' }, { id: 'k2', name: 'beta' }]) };
        var right = { items: ko.observableArray([]) };
        ko.applyBindings({ left: left, right: right }, testNode);

        function firstComment(boxId) {
            var host = testNode.querySelector(boxId + ' [data-bind^="with"]');
            var node = host.firstChild;
            while (node && node.nodeType !== 8) { node = node.nextSibling; }
            return node;
        }
        var sourceComment = firstComment('#leftBox'), targetComment = firstComment('#rightBox');
        var rootA = sourceComment.nextSibling, rootB = rootA.nextSibling;

        expect(ko.utils.foreachMove(sourceComment, targetComment, 'k1')).toBe(true);

        // Both original root nodes moved, adjacent and identical.
        expect(targetComment.nextSibling).toBe(rootA);
        expect(targetComment.nextSibling.nextSibling).toBe(rootB);
        expect(ko.contextFor(rootA).$parent).toBe(right);
        expect(rootB.textContent).toBe('0');
        expect(ko.virtualElements.childNodes(sourceComment).length).toBe(2); // one entry, two roots
        expect(ko.virtualElements.childNodes(targetComment).length).toBe(2);
    });

    it('Fails as a whole when the target already has the key, leaving the source operational', function () {
        testNode.innerHTML =
            '<div id="source" data-bind="foreach: { data: s, key: \'id\' }"><span data-bind="text: name"></span></div>' +
            '<div id="target" data-bind="foreach: { data: t, key: \'id\' }"><span data-bind="text: name"></span></div>';
        var s = ko.observableArray([{ id: 1, name: ko.observable('a') }]);
        var t = ko.observableArray([{ id: 1, name: ko.observable('dup') }]);
        ko.applyBindings({ s: s, t: t }, testNode);

        var sourceEl = document.getElementById('source'), targetEl = document.getElementById('target');
        var originalNode = sourceEl.childNodes[0];
        expect(ko.utils.foreachMove(sourceEl, targetEl, 1)).toBe(false);

        expect(sourceEl.childNodes[0]).toBe(originalNode);
        expect(sourceEl.childNodes.length).toBe(1);
        expect(targetEl.childNodes.length).toBe(1);
        expect(ko.contextFor(originalNode).$data).toBe(s()[0]);

        // The source entry still binds and reacts normally after the failed migration.
        s()[0].name('a2');
        expect(originalNode.textContent).toBe('a2');
    });

    it('Returns false (without side effects) for an unknown source key', function () {
        testNode.innerHTML =
            '<div id="source" data-bind="foreach: { data: s, key: \'id\' }"><span></span></div>' +
            '<div id="target" data-bind="foreach: { data: t, key: \'id\' }"><span></span></div>';
        ko.applyBindings({ s: ko.observableArray([{ id: 1 }]), t: ko.observableArray([]) }, testNode);
        var sourceEl = document.getElementById('source'), targetEl = document.getElementById('target');

        expect(ko.utils.foreachMove(sourceEl, targetEl, 999)).toBe(false);
        expect(sourceEl.childNodes.length).toBe(1);
        expect(targetEl.childNodes.length).toBe(0);
    });

    it('Throws a descriptive error for an element that is not an active foreach container', function () {
        testNode.innerHTML = '<div id="plain"></div><div id="target" data-bind="foreach: { data: t, key: \'id\' }"><span></span></div>';
        ko.applyBindings({ t: ko.observableArray([]) }, testNode);
        var plain = document.getElementById('plain'), targetEl = document.getElementById('target');
        expect(function () { ko.utils.foreachMove(plain, targetEl, 1); })
            .toThrowContaining("not the container of an active 'foreach' binding");
    });

    it('Throws when the source and target are the same container', function () {
        testNode.innerHTML = '<div id="only" data-bind="foreach: { data: items, key: \'id\' }"><span></span></div>';
        ko.applyBindings({ items: ko.observableArray([{ id: 1 }]) }, testNode);
        var el = document.getElementById('only');
        expect(function () { ko.utils.foreachMove(el, el, 1); })
            .toThrowContaining('same element');
    });

    it('Defines failure behaviour when either container has already been disposed', function () {
        testNode.innerHTML =
            '<div id="src" data-bind="foreach: { data: s, key: \'id\' }"><span data-bind="text: name"></span></div>' +
            '<div id="tgt" data-bind="foreach: { data: t, key: \'id\' }"><span></span></div>';
        var s = ko.observableArray([{ id: 1, name: ko.observable('a') }, { id: 2, name: 'b' }]);
        var t = ko.observableArray([]);
        ko.applyBindings({ s: s, t: t }, testNode);
        var src = document.getElementById('src'), tgt = document.getElementById('tgt');

        // A disposed source container: migration throws, target is untouched.
        ko.removeNode(src);
        expect(function () { ko.utils.foreachMove(src, tgt, 2); })
            .toThrowContaining('source container has already been disposed');
        expect(tgt.childNodes.length).toBe(0);

        // A disposed target container: migration throws and the source entry stays usable.
        ko.cleanNode(testNode);
        testNode.innerHTML =
            '<div id="src2" data-bind="foreach: { data: s2, key: \'id\' }"><span data-bind="text: name"></span></div>' +
            '<div id="tgt2" data-bind="foreach: { data: t2, key: \'id\' }"><span></span></div>';
        var s2 = ko.observableArray([{ id: 7, name: ko.observable('keep') }]);
        ko.applyBindings({ s2: s2, t2: ko.observableArray([]) }, testNode);
        var src2 = document.getElementById('src2'), tgt2 = document.getElementById('tgt2');
        var keepNode = src2.childNodes[0];
        ko.removeNode(tgt2);

        expect(function () { ko.utils.foreachMove(src2, tgt2, 7); })
            .toThrowContaining('target container has already been disposed');
        expect(src2.childNodes[0]).toBe(keepNode);
        expect(ko.contextFor(keepNode).$data).toBe(s2()[0]);
        s2()[0].name('keep2');
        expect(keepNode.textContent).toBe('keep2');
    });
});

describe('Binding: Foreach migration with asynchronous components', function () {
    var componentName = 'migration-test-widget';
    var instances, disposeCalls;

    beforeEach(function () {
        jasmine.Clock.useMockForTasks();
        jasmine.prepareTestNode();
        // Start from an empty task queue so a pending deferred task left by another spec cannot
        // block the asynchronous component loader in these mock-clock specs.
        ko.tasks.resetForTesting();
        instances = [];
        disposeCalls = 0;
        ko.components.register(componentName, {
            viewModel: function (params) {
                this.label = params.label;
                this.tick = ko.observable(0);
                instances.push(this);
                this.dispose = function () { disposeCalls++; };
            },
            template: '<span class="widget" data-bind="text: label + tick()"></span>'
        });
    });

    afterEach(function () {
        expect(ko.tasks.resetForTesting()).toEqual(0);
        jasmine.Clock.reset();
        ko.components.unregister(componentName);
    });

    it('Preserves a loaded component instance (no rebuild, no dispose) across the move', function () {
        testNode.innerHTML =
            '<div id="csrc" data-bind="foreach: { data: items, key: \'id\' }">' +
            '<div class="centry"><div data-bind="component: { name: \'' + componentName + '\', params: { label: name } }"></div></div></div>' +
            '<div id="ctgt" data-bind="foreach: { data: other, key: \'id\' }"><div class="centry"></div></div>';
        ko.applyBindings({ items: ko.observableArray([{ id: 'c1', name: 'widget-' }]), other: ko.observableArray([]) }, testNode);
        jasmine.Clock.tick(1); // resolve the asynchronous component loader

        expect(instances.length).toBe(1);
        var csrc = document.getElementById('csrc'), ctgt = document.getElementById('ctgt');
        var entryNode = csrc.childNodes[0];
        expect(entryNode.querySelector('.widget').textContent).toBe('widget-0');

        expect(ko.utils.foreachMove(csrc, ctgt, 'c1')).toBe(true);
        expect(instances.length).toBe(1); // no new view model
        expect(disposeCalls).toBe(0);     // the existing view model is retained
        expect(ctgt.childNodes[0]).toBe(entryNode);

        // The component's own bindings stay live after the move.
        instances[0].tick(1);
        expect(entryNode.querySelector('.widget').textContent).toBe('widget-1');

        // Its lifecycle completes normally when the target container is removed.
        ko.removeNode(ctgt);
        expect(disposeCalls).toBe(1);
    });

    it('Completes an in-flight (not yet loaded) component onto the migrated nodes exactly once', function () {
        testNode.innerHTML =
            '<div id="csrc2" data-bind="foreach: { data: items, key: \'id\' }">' +
            '<div class="centry"><div data-bind="component: { name: \'' + componentName + '\', params: { label: name } }"></div></div></div>' +
            '<div id="ctgt2" data-bind="foreach: { data: other, key: \'id\' }"><div class="centry"></div></div>';
        ko.applyBindings({ items: ko.observableArray([{ id: 'c2', name: 'inflight-' }]), other: ko.observableArray([]) }, testNode);
        var csrc2 = document.getElementById('csrc2'), ctgt2 = document.getElementById('ctgt2');
        var pendingNode = csrc2.childNodes[0];

        // Move before the asynchronous loader has run.
        expect(ko.utils.foreachMove(csrc2, ctgt2, 'c2')).toBe(true);
        expect(ctgt2.childNodes[0]).toBe(pendingNode);
        var instancesBefore = instances.length;

        jasmine.Clock.tick(1); // the loader now resolves
        expect(instances.length).toBe(instancesBefore + 1);
        expect(pendingNode.querySelector('.widget').textContent).toBe('inflight-0');
        expect(disposeCalls).toBe(0);
    });
});
