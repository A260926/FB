// Feature cases for named component slots.
//
// The page (task_support/feature.html) loads the built Knockout bundle, which exposes a global
// `ko`, and then calls run(check). Every scenario below is therefore written against browser
// globals only, so the same file runs unchanged in Chrome and in a DOM shim.

export async function run(check) {
    const doc = document;
    const nextTick = (ms = 20) => new Promise(resolve => setTimeout(resolve, ms));

    function mount(html) {
        var root = doc.createElement('div');
        root.innerHTML = html;
        doc.body.appendChild(root);
        return root;
    }

    function remove(root) {
        ko.removeNode(root);
    }

    // ------------------------------------------------------------------
    // Shared component definitions
    // ------------------------------------------------------------------

    function CardViewModel(params) {
        this.title = params.title;
        // Deliberately reuse a field name the caller also has, to prove the two scopes never merge.
        this.name = 'CHILD-NAME';
        this.who = ko.observable('child-who');
        this.grain = ko.observable('oat');
        this.rows = ko.observableArray([
            { id: 1, tag: 'a' },
            { id: 2, tag: 'b' }
        ]);
    }

    ko.components.register('info-card', {
        viewModel: CardViewModel,
        template:
            '<section class="card">' +
                '<h1 class="title" data-bind="text: title"></h1>' +
                '<div class="outlet-head" data-bind="slot: { name: \'head\', data: grain }">' +
                    '<em class="fb-head" data-bind="text: who"></em>' +
                '</div>' +
                '<div class="outlet-body" data-bind="slot: { name: \'body\' }">' +
                    '<em class="fb-body" data-bind="text: name"></em>' +
                    '<b class="fb-body-who" data-bind="text: who"></b>' +
                '</div>' +
                '<!-- ko slot: { name: \'note\' } --><span class="fb-note">note-fallback</span><!-- /ko -->' +
                '<!-- ko foreach: rows -->' +
                    '<div class="row" data-bind="slot: { name: \'row\', data: $data }">' +
                        '<span class="row-fb" data-bind="text: \'fb-\' + id"></span>' +
                    '</div>' +
                '<!-- /ko -->' +
            '</section>'
    });

    ko.components.register('eager-one', {
        template: '<div class="eager">EAGER<div data-bind="slot: { name: \'x\' }"></div></div>'
    });

    // An asynchronously resolving component; the test decides when its definition arrives.
    var resolveLazy = null;
    ko.components.loaders.unshift({
        'getConfig': function (name, callback) {
            if (name === 'lazy-one') {
                callback({ 'template': '<div class="lazy-old">OLD-MARKER<div data-bind="slot: { name: \'x\' }"></div></div>' });
            } else {
                callback(null);
            }
        },
        'loadComponent': function (name, config, callback) {
            if (name === 'lazy-one') {
                resolveLazy = function () {
                    callback({ 'template': ko.utils.parseHtmlFragment(config['template']) });
                };
            } else {
                callback(null);
            }
        }
    });

    // ------------------------------------------------------------------
    // Scenario 1: named slots, caller/child scopes, explicit $slot data
    // ------------------------------------------------------------------

    var parentVM = {
        name: 'Ada',
        title: ko.observable('Card Title'),
        city: ko.observable('London'),
        tone: ko.observable('warm'),
        showBody: ko.observable(true),
        paramsObs: ko.observable({ title: 'Card Title' })
    };

    var root1 = mount(
        '<div id="host1" data-bind="component: { name: \'info-card\', params: paramsObs }">' +
            '<template data-bind="slot: \'head\'">' +
                '<b class="head-slot" data-bind="text: city"></b>' +
                '<i class="head-data" data-bind="text: $slot"></i>' +
            '</template>' +
            '<!-- ko if: showBody -->' +
                '<template data-bind="slot: \'body\'">' +
                    '<span class="body-slot" data-bind="text: name, attr: { title: tone }"></span>' +
                '</template>' +
            '<!-- /ko -->' +
            '<!-- ko slot: \'note\' --><b class="note-slot">NOTE</b><!-- /ko -->' +
            '<template data-bind="slot: \'row\'">' +
                '<b class="row-slot" data-bind="text: \'P-\' + $slot.id"></b>' +
            '</template>' +
        '</div>'
    );
    ko.applyBindings(parentVM, root1);
    await nextTick();

    check(root1.querySelector('.title').textContent === 'Card Title', 'component renders its own template');
    check(!!root1.querySelector('.head-slot'), 'named slot is projected into its outlet');
    check(root1.querySelector('.head-slot').textContent === 'London', 'projected expression reads the caller binding context');
    check(root1.querySelector('.head-data').textContent === 'oat', 'explicit $slot parameter carries child-supplied data');
    check(root1.querySelector('.body-slot').textContent === 'Ada', 'same-named field in projection resolves to the caller value');
    check(!root1.querySelector('.fb-head') && !root1.querySelector('.fb-body') && !root1.querySelector('.fb-note'),
        'fallback content is not instantiated while matching slots are provided');
    check(!!root1.querySelector('.note-slot') && root1.querySelector('.note-slot').textContent === 'NOTE',
        'virtual (comment) slot declaration projects into a virtual outlet');

    var rowSlots = root1.querySelectorAll('.row-slot');
    check(rowSlots.length === 2 && rowSlots[0].textContent === 'P-1' && rowSlots[1].textContent === 'P-2',
        'every same-named outlet instantiates its own projected content with its own $slot data');
    check(!root1.querySelector('.row-fb'), 'row fallbacks stay hidden while the slot exists');

    // Reactive $slot data: the child pushes new data, the projection updates in place.
    var initialCardVM = ko.dataFor(root1.querySelector('.card'));
    var headDataNode = root1.querySelector('.head-data');
    initialCardVM.grain('wheat');
    await nextTick();
    check(headDataNode === root1.querySelector('.head-data') && headDataNode.textContent === 'wheat',
        'child-supplied $slot data updates the existing projection without rebuilding it');

    // ------------------------------------------------------------------
    // Scenario 2: live bindings update without recreating the DOM
    // ------------------------------------------------------------------

    var headNodeBefore = root1.querySelector('.head-slot');
    parentVM.city('Paris');
    await nextTick();
    check(root1.querySelector('.head-slot') === headNodeBefore && headNodeBefore.textContent === 'Paris',
        'observable updates flow into the existing projected node');

    // A redraw of the child component itself (params change) must not rebuild surviving slot DOM.
    var bodyNodeBefore = root1.querySelector('.body-slot');
    var noteNodeBefore = root1.querySelector('.note-slot');
    parentVM.paramsObs({ title: 'Card Title Two' });
    await nextTick(30);
    check(root1.querySelector('.title').textContent === 'Card Title Two', 'component redraws with new params');
    check(root1.querySelector('.body-slot') === bodyNodeBefore, 'surviving slot DOM is retained across a child redraw');
    check(root1.querySelector('.note-slot') === noteNodeBefore, 'virtual slot projection is also retained across a child redraw');
    parentVM.city('Berlin');
    await nextTick();
    check(root1.querySelector('.head-slot').textContent === 'Berlin', 'retained projection still subscribes to caller observables');

    // ------------------------------------------------------------------
    // Scenario 3: withdraw a slot -> fallback in child context, then re-provide
    // ------------------------------------------------------------------

    var subscriptionCountBefore = parentVM.tone.getSubscriptionsCount();
    parentVM.showBody(false);
    await nextTick();
    check(!root1.querySelector('.body-slot'), 'withdrawing a slot removes its projection');
    check(!!root1.querySelector('.fb-body') && root1.querySelector('.fb-body').textContent === 'CHILD-NAME',
        'the fallback instantiates in the child component context, not the caller one');
    check(parentVM.tone.getSubscriptionsCount() < subscriptionCountBefore,
        'removing the slot releases the subscriptions its projection created');

    parentVM.showBody(true);
    await nextTick();
    var newBodyNode = root1.querySelector('.body-slot');
    check(!!newBodyNode && newBodyNode !== bodyNodeBefore && newBodyNode.textContent === 'Ada',
        're-providing a slot builds a fresh projection and binding');
    parentVM.city('Madrid');
    await nextTick();
    check(newBodyNode.textContent === 'Ada', 'rebuilt projection keeps caller scope (name field unaffected by city)');

    // Fallback content itself is reactive in the child view model.
    parentVM.showBody(false);
    await nextTick();
    var cardVM = ko.dataFor(root1.querySelector('.card'));
    cardVM.who('child-who-2');
    await nextTick();
    check(root1.querySelector('.fb-body-who').textContent === 'child-who-2', 'fallback bindings track child observables');

    // ------------------------------------------------------------------
    // Scenario 4: multiple same-named outlets are disposed independently
    // ------------------------------------------------------------------

    var secondRowNode = root1.querySelectorAll('.row-slot')[1];
    check(!!secondRowNode && secondRowNode.textContent === 'P-2', 'second outlet exists before the first is destroyed');
    cardVM.rows.shift(); // removes the row carrying the first 'row' outlet
    await nextTick();
    var remainingRows = root1.querySelectorAll('.row-slot');
    check(remainingRows.length === 1 && remainingRows[0] === secondRowNode,
        'destroying one outlet does not clean up another outlet of the same name');
    check(secondRowNode.textContent === 'P-2', 'the surviving outlet keeps its own projected binding');

    remove(root1);

    // ------------------------------------------------------------------
    // Scenario 5: an async component that resolves late must not take over
    // ------------------------------------------------------------------

    var lazyName = ko.observable('lazy-one');
    var root2 = mount(
        '<div data-bind="component: { name: lazyName, params: {} }">' +
            '<template data-bind="slot: \'x\'"><b class="x-slot">X-CONTENT</b></template>' +
        '</div>'
    );
    ko.applyBindings({ lazyName: lazyName }, root2);
    await nextTick();
    check(!root2.querySelector('.lazy-old'), 'the slow component has not rendered yet');

    lazyName('eager-one');
    await nextTick(30);
    check(!!root2.querySelector('.eager'), 'switching components renders the current definition');
    check(!!root2.querySelector('.x-slot') && root2.querySelector('.x-slot').textContent === 'X-CONTENT',
        'the current outlet projects the caller slot');
    var eagerSlotNode = root2.querySelector('.x-slot');

    resolveLazy(); // the old, superseded definition finally arrives
    await nextTick(60);
    check(!root2.querySelector('.lazy-old'), 'a late-arriving old definition cannot take over the outlet');
    check(!!root2.querySelector('.eager') && root2.querySelector('.x-slot') === eagerSlotNode,
        'the current component and its projected slot remain in place');

    remove(root2);

    // ------------------------------------------------------------------
    // Scenario 6: default slot, virtual component element, caller $parent/$data
    // ------------------------------------------------------------------

    function BoxViewModel() {
        this.secret = 'CHILD-SECRET';
    }
    ko.components.register('slot-box', {
        viewModel: BoxViewModel,
        template:
            '<div class="box">' +
                '<div class="def-out" data-bind="slot: { name: \'$default\' }">' +
                    '<span class="def-fb">default-fallback</span>' +
                '</div>' +
                '<div class="greet-out" data-bind="slot: { name: \'greet\' }"></div>' +
                '<div class="auto-out" data-bind="slot: { name: \'auto\' }"></div>' +
            '</div>'
    });

    var outerVM = { label: 'OUTER', items: ko.observableArray(['i1', 'i2']) };
    var root3 = mount(
        '<!-- ko component: \'slot-box\' -->' +
            '<!-- ko foreach: items -->' +
                '<span class="def-slot" data-bind="text: $data + \'/\' + $parent.label"></span>' +
            '<!-- /ko -->' +
            '<template data-bind="slot: \'greet\'"><b class="greet-slot" data-bind="text: label"></b></template>' +
            '<template data-bind="slot: \'auto\'"><b class="auto-slot" data-bind="text: $slot.secret"></b></template>' +
        '<!-- /ko -->'
    );
    ko.applyBindings(outerVM, root3);
    await nextTick();

    var defSlots = root3.querySelectorAll('.def-slot');
    check(defSlots.length === 2 && defSlots[0].textContent === 'i1/OUTER' && defSlots[1].textContent === 'i2/OUTER',
        'unslotted caller content is projected through the default slot, with the caller $parent chain');
    check(root3.querySelector('.greet-slot').textContent === 'OUTER', 'named slot inside a virtual component element projects');
    check(!root3.querySelector('.def-fb'), 'the default fallback stays hidden when default content exists');
    check(ko.dataFor(root3.querySelector('.greet-slot')) === outerVM, 'the projected binding context $data is the caller view model');
    check(ko.dataFor(root3.querySelector('.box')).secret === 'CHILD-SECRET', 'the component template itself keeps the child view model');
    check(root3.querySelector('.auto-slot').textContent === 'CHILD-SECRET',
        'an outlet without explicit data exposes the child view model as $slot');

    remove(root3);

    // ------------------------------------------------------------------
    // Scenario 7: virtual (comment) slot outlet with a child-context fallback
    // ------------------------------------------------------------------

    function VirtualFallbackVM() {
        this.k = ko.observable('K1');
    }
    ko.components.register('v-fallback', {
        viewModel: VirtualFallbackVM,
        template:
            '<span class="v-before">before</span>' +
            '<!-- ko slot: { name: \'missing\' } --><span class="v-fb" data-bind="text: k"></span><!-- /ko -->' +
            '<span class="v-after">after</span>'
    });

    var root4 = mount('<div data-bind="component: \'v-fallback\'"></div>');
    ko.applyBindings({}, root4);
    await nextTick();

    check(!!root4.querySelector('.v-fb') && root4.querySelector('.v-fb').textContent === 'K1',
        'a virtual outlet instantiates its fallback when no matching slot is supplied');
    check(ko.dataFor(root4.querySelector('.v-fb')) instanceof VirtualFallbackVM,
        'the virtual fallback is bound with the child component context');
    ko.dataFor(root4.querySelector('.v-fb')).k('K2');
    await nextTick();
    check(root4.querySelector('.v-fb').textContent === 'K2', 'the virtual fallback stays reactive in the child view model');

    remove(root4);

    // ------------------------------------------------------------------
    // Scenario 8: a nested component's outlets never see the outer component's slots
    // ------------------------------------------------------------------

    ko.components.register('inner-comp', {
        template: '<div class="inner" data-bind="slot: { name: \'p\' }">' +
            '<span class="inner-fb">inner-fallback</span></div>'
    });
    ko.components.register('outer-comp', {
        template: '<div class="outer-shell" data-bind="component: \'inner-comp\'"></div>'
    });

    var root5 = mount(
        '<div data-bind="component: \'outer-comp\'">' +
            '<template data-bind="slot: \'p\'"><b class="outer-p-slot">OUTER-P</b></template>' +
        '</div>'
    );
    ko.applyBindings({}, root5);
    await nextTick();

    check(!!root5.querySelector('.inner-fb') && !root5.querySelector('.outer-p-slot'),
        'each component keeps its own slot registry: the inner outlet shows its fallback');

    remove(root5);

    // ------------------------------------------------------------------
    // Scenario 9: components without slots keep working unchanged
    // ------------------------------------------------------------------

    var plainMsg = ko.observable('hello');
    ko.components.register('plain-comp', {
        template: '<span class="plain" data-bind="text: msg"></span>'
    });

    var root6 = mount('<div data-bind="component: { name: \'plain-comp\', params: { msg: plainMsg } }"></div>');
    ko.applyBindings({ plainMsg: plainMsg }, root6);
    await nextTick();
    check(root6.querySelector('.plain').textContent === 'hello', 'a slotless component renders normally');
    plainMsg('hello again');
    await nextTick();
    check(root6.querySelector('.plain').textContent === 'hello again', 'slotless component params stay reactive');

    remove(root6);

    // ------------------------------------------------------------------
    // Scenario 10: dynamic slot names on both declaration and outlet
    // ------------------------------------------------------------------

    ko.components.register('dynamic-slots', {
        template:
            '<div class="d-a" data-bind="slot: { name: \'a\' }"><span class="d-a-fb">a-fallback</span></div>' +
            '<div class="d-b" data-bind="slot: { name: \'b\' }"><span class="d-b-fb">b-fallback</span></div>'
    });

    var dynVM = { chosen: ko.observable('a') };
    var root7 = mount(
        '<div data-bind="component: \'dynamic-slots\'">' +
            '<template data-bind="slot: chosen"><b class="dyn-slot" data-bind="text: chosen"></b></template>' +
        '</div>'
    );
    ko.applyBindings(dynVM, root7);
    await nextTick();

    check(!!root7.querySelector('.d-a .dyn-slot') && root7.querySelector('.dyn-slot').textContent === 'a',
        'the dynamic declaration initially supplies slot "a"');
    check(!!root7.querySelector('.d-b-fb'), 'the unprovided outlet shows its fallback');

    dynVM.chosen('b');
    await nextTick();
    check(!root7.querySelector('.d-a .dyn-slot') && !!root7.querySelector('.d-a-fb'),
        'moving a declaration away lets the old slot fall back');
    check(!!root7.querySelector('.d-b .dyn-slot') && root7.querySelector('.d-b .dyn-slot').textContent === 'b',
        'the declaration re-registers under the new slot name and projects there');

    remove(root7);

    // ------------------------------------------------------------------
    // Scenario 11: full teardown releases every projected subscription
    // ------------------------------------------------------------------

    ko.components.register('teardown-card', {
        viewModel: function () { this.c = ko.observable('cv'); },
        template: '<div class="td" data-bind="slot: { name: \'s\' }">' +
            '<em class="td-fb" data-bind="text: c"></em></div>'
    });

    var tearVM = { watch: ko.observable('w1') };
    var baselineSubs = tearVM.watch.getSubscriptionsCount();
    var root8 = mount(
        '<div data-bind="component: \'teardown-card\'">' +
            '<template data-bind="slot: \'s\'"><b class="td-slot" data-bind="text: watch"></b></template>' +
        '</div>'
    );
    ko.applyBindings(tearVM, root8);
    await nextTick();
    check(root8.querySelector('.td-slot').textContent === 'w1', 'teardown fixture projects initially');
    check(tearVM.watch.getSubscriptionsCount() > baselineSubs, 'the projection subscribes to the caller observable');

    remove(root8);
    check(tearVM.watch.getSubscriptionsCount() === baselineSubs,
        'removing the component releases all projected and fallback subscriptions');

    // ------------------------------------------------------------------
    // Scenario 12: fallback and projection never share a $parent
    // ------------------------------------------------------------------

    function ScopeChild(params) { this.childField = ko.observable('child-value'); }
    ko.components.register('scope-card', {
        viewModel: ScopeChild,
        template:
            '<div class="sc-out" data-bind="slot: { name: \'sc\' }">' +
                '<span class="sc-fb" data-bind="text: childField"></span>' +
            '</div>'
    });

    var scopeVM = { outerField: ko.observable('outer-value') };
    var showSlot = ko.observable(true);
    var scopeCaller = { outerField: scopeVM.outerField, showSlot: showSlot };
    var root9 = mount(
        '<div class="scope-host" data-bind="component: \'scope-card\'">' +
            '<!-- ko if: showSlot -->' +
                '<template data-bind="slot: \'sc\'"><b class="sc-slot" data-bind="text: outerField"></b></template>' +
            '<!-- /ko -->' +
        '</div>'
    );
    ko.applyBindings(scopeCaller, root9);
    await nextTick();

    var projectedCtx = ko.contextFor(root9.querySelector('.sc-slot'));
    check(ko.dataFor(root9.querySelector('.sc-slot')) === scopeCaller && projectedCtx['$parent'] === undefined,
        'the projected context is the caller root, so it has no child $parent');
    check(projectedCtx['$component'] === undefined,
        'the projected context does not inherit the child $component');

    showSlot(false);
    await nextTick();
    var fallbackCtx = ko.contextFor(root9.querySelector('.sc-fb'));
    check(ko.dataFor(root9.querySelector('.sc-fb')) instanceof ScopeChild,
        'the fallback $data is the child view model, distinct from the caller context');
    check(fallbackCtx['$component'] instanceof ScopeChild && fallbackCtx['$parent'] === scopeCaller,
        'the fallback keeps the child component chain; its $parent is the caller, never a merged scope');

    showSlot(true);
    await nextTick();
    check(ko.dataFor(root9.querySelector('.sc-slot')) === scopeCaller,
        'a re-created projection is again bound in the caller context, not the child one');

    remove(root9);

    // ------------------------------------------------------------------
    // Scenario 13: slots work through a custom element (no explicit component binding)
    // ------------------------------------------------------------------

    ko.components.register('custom-slot-thing', {
        viewModel: function (params) { this.offer = params.offer; },
        template:
            '<div class="ce-wrap">' +
                '<span class="ce-offer" data-bind="text: offer"></span>' +
                '<div class="ce-out" data-bind="slot: { name: \'ce\', data: offer }">' +
                    '<i class="ce-fb">ce-fallback</i>' +
                '</div>' +
            '</div>'
    });

    var ceVM = { offer: ko.observable('O1'), ceText: ko.observable('caller-ce') };
    var root10 = mount(
        '<custom-slot-thing params="offer: offer">' +
            '<template data-bind="slot: \'ce\'"><b class="ce-slot" data-bind="text: ceText() + \'/\'+ $slot"></b></template>' +
        '</custom-slot-thing>'
    );
    ko.applyBindings(ceVM, root10);
    await nextTick();

    check(!!root10.querySelector('.ce-wrap'), 'the custom element renders its component template');
    check(root10.querySelector('.ce-offer').textContent === 'O1', 'params are passed to the custom element component');
    check(root10.querySelector('.ce-slot').textContent === 'caller-ce/O1',
        'a custom element component projects named slots with caller scope and $slot data');
    check(!root10.querySelector('.ce-fb'), 'the custom element outlet hides its fallback when filled');

    ceVM.offer('O2');
    ceVM.ceText('caller-ce-2');
    await nextTick();
    check(root10.querySelector('.ce-slot').textContent === 'caller-ce-2/O2',
        'custom element slot projections stay reactive on both sides');

    remove(root10);

    // ------------------------------------------------------------------
    // Scenario 14: a plain element (not <template>, not a comment) declares a slot
    // ------------------------------------------------------------------

    ko.components.register('plain-decl-comp', {
        viewModel: function () { this.cv = ko.observable('child'); },
        template: '<div class="pd-out" data-bind="slot: { name: \'p\', data: cv }"><i class="pd-fb">fb</i></div>'
    });

    var pdVM = { pv: ko.observable('parent-value') };
    var root11 = mount(
        '<div data-bind="component: \'plain-decl-comp\'">' +
            '<section data-bind="slot: \'p\'"><b class="pd-slot" data-bind="text: pv"></b><em class="pd-data" data-bind="text: $slot"></em></section>' +
        '</div>'
    );
    ko.applyBindings(pdVM, root11);
    await nextTick();

    check(root11.querySelector('.pd-slot').textContent === 'parent-value' &&
        root11.querySelector('.pd-data').textContent === 'child',
        'a plain element slot declaration projects its children in the caller context with $slot data');
    check(!root11.querySelector('.pd-fb'), 'the plain-declaration outlet suppresses its fallback');
    pdVM.pv('parent-2');
    await nextTick();
    check(root11.querySelector('.pd-slot').textContent === 'parent-2',
        'a plain element slot projection remains reactive');

    remove(root11);

    // ------------------------------------------------------------------
    // Scenario 15: a dynamic outlet name switches projection and fallback
    // ------------------------------------------------------------------

    var outletName = ko.observable('a');
    ko.components.register('dynamic-outlet-comp', {
        viewModel: function () { this.outName = outletName; },
        template: '<div class="do-out" data-bind="slot: { name: outName }"><i class="do-fb">do-fallback</i></div>'
    });

    var doVM = { slotA: ko.observable('A-content') };
    var root12 = mount(
        '<div data-bind="component: \'dynamic-outlet-comp\'">' +
            '<template data-bind="slot: \'a\'"><b class="do-slot" data-bind="text: slotA"></b></template>' +
        '</div>'
    );
    ko.applyBindings(doVM, root12);
    await nextTick();
    check(root12.querySelector('.do-slot')?.textContent === 'A-content' && !root12.querySelector('.do-fb'),
        'the outlet initially projects slot "a"');

    outletName('b');
    await nextTick();
    check(!root12.querySelector('.do-slot') && !!root12.querySelector('.do-fb'),
        'renaming the outlet to an unprovided slot shows the fallback');

    outletName('a');
    await nextTick();
    check(!!root12.querySelector('.do-slot') && root12.querySelector('.do-slot').textContent === 'A-content',
        'renaming the outlet back restores the projection');

    remove(root12);
}
