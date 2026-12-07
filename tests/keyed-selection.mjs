// MIT. Exercises keyed object selection through the real bindings.

function root(inner) {
    const node = document.createElement('div');
    node.innerHTML = inner;
    document.body.appendChild(node);
    return node;
}

function clean(node) {
    ko.cleanNode(node);
    if (node.parentNode)
        node.parentNode.removeChild(node);
}

// A whole-array refresh must hand the model over to the catalog's current object, exactly once,
// and dependent computeds must observe the new object.
(function wholeArrayRefresh() {
    const node = root(`<select data-bind="options: catalog, optionsText: 'name', optionsKey: 'id', value: chosen"></select><span data-bind="text: chosen().name"></span>`);
    const old1 = { id: 1, name: '旧一' }, old2 = { id: 2, name: '旧二' };
    const model = { catalog: ko.observableArray([old1, old2]), chosen: ko.observable(old2) };
    ko.applyBindings(model, node);
    const select = node.querySelector('select');
    const text = node.querySelector('span');

    TaskCheck.equal(model.chosen() === old2, true, 'initial object');
    TaskCheck.equal(select.selectedIndex, 1, 'initial index');

    const notifications = [];
    model.chosen.subscribe(value => notifications.push(value));

    const new1 = { id: 1, name: '新一' }, new2 = { id: 2, name: '新二' };
    model.catalog([new2, new1]);                    // same key, new objects, reordered
    TaskCheck.equal(model.chosen() === new2, true, 'refresh hands over to new object');
    TaskCheck.equal(select.selectedIndex, 0, 'refresh selects keyed option');
    TaskCheck.equal(text.textContent, '新二', 'dependent computed updates');
    TaskCheck.equal(notifications.length, 1, 'value notified once');
    TaskCheck.equal(notifications[0] === new2, true, 'notification is final object');
    TaskCheck.equal(notifications.some(value => value === undefined || value === old2 || value === new1), false, 'no intermediate notifications');
    clean(node);
})();

// optionsText reading an observable rebuilds one option; selection and model must stay keyed and quiet.
(function observableTextRebuild() {
    const node = root(`<select data-bind="options: catalog, optionsText: 'name', optionsKey: 'id', value: chosen"></select><span data-bind="text: chosen().name"></span>`);
    const name1 = ko.observable('旧一'), name2 = ko.observable('旧二');
    const item1 = { id: 1, name: name1 }, item2 = { id: 2, name: name2 };
    const model = { catalog: ko.observableArray([item1, item2]), chosen: ko.observable(item2) };
    ko.applyBindings(model, node);
    const select = node.querySelector('select');
    const notifications = [];
    model.chosen.subscribe(value => notifications.push(value));

    name2('新二');
    TaskCheck.equal(model.chosen() === item2, true, 'observable text rebuild keeps model object');
    TaskCheck.equal(select.selectedIndex, 1, 'observable text rebuild keeps selection');
    TaskCheck.equal(node.querySelector('span').textContent, '新二', 'observable text rebuild updates text');
    TaskCheck.equal(notifications.length, 0, 'observable text rebuild does not write model');
    clean(node);
})();

// Writing a different object with the same key must end up on the catalog's current object.
(function activeSameKeyWrite() {
    const node = root(`<select data-bind="options: catalog, optionsText: 'name', optionsKey: 'id', value: chosen"></select>`);
    const current = { id: 2, name: 'current' };
    const model = { catalog: ko.observableArray([{ id: 1, name: 'one' }, current]), chosen: ko.observable(current) };
    ko.applyBindings(model, node);
    const select = node.querySelector('select');
    const notifications = [];
    model.chosen.subscribe(value => notifications.push(value));

    const candidate = { id: 2, name: 'candidate' };
    const subscriptionsBefore = model.chosen.getSubscriptionsCount();
    model.chosen(candidate);
    TaskCheck.equal(model.chosen() === current, true, 'active same-key write resolves to catalog object');
    TaskCheck.equal(select.selectedIndex, 1, 'active same-key write keeps keyed selection');
    TaskCheck.equal(ko.selectExtensions.readValue(select) === current, true, 'active same-key write keeps option value');
    TaskCheck.equal(notifications.filter(value => value === current).length, 1, 'active same-key write delivers final object once');
    TaskCheck.equal(notifications.some(value => value === undefined || value === model.catalog()[0]), false, 'active same-key write never passes undefined or first entry');
    TaskCheck.equal(model.chosen.getSubscriptionsCount(), subscriptionsBefore, 'active same-key write does not add subscriptions');
    clean(node);
})();

// selectedOptions refresh keeps the model's order and de-duplicates keys; user changes use DOM order.
(function selectedOptionsOrder() {
    const node = root(`<select multiple data-bind="options: catalog, optionsText: 'name', optionsKey: 'id', selectedOptions: chosen"></select>`);
    const a1 = { id: 1, name: 'one' }, a2 = { id: 2, name: 'two' }, a3 = { id: 3, name: 'three' };
    const model = { catalog: ko.observableArray([a1, a2, a3]), chosen: ko.observableArray([a2, a1]) };
    ko.applyBindings(model, node);
    const select = node.querySelector('select');

    TaskCheck.equal([...select.options].filter(o => o.selected).length, 2, 'initial multi selection count');

    const notifications = [];
    model.chosen.subscribe(values => notifications.push(values));

    const n1 = { id: 1, name: 'new one' }, n2 = { id: 2, name: 'new two' }, n3 = { id: 3, name: 'new three' };
    model.catalog([n1, n2, n3]);
    TaskCheck.equal(model.chosen().length, 2, 'refresh retains selected keys');
    TaskCheck.equal(model.chosen()[0] === n2, true, 'refresh keeps model order first');
    TaskCheck.equal(model.chosen()[1] === n1, true, 'refresh keeps model order second');
    TaskCheck.equal(notifications.length, 1, 'multi refresh is one array update');
    TaskCheck.equal(notifications[0].length === 2 && notifications[0][0] === n2 && notifications[0][1] === n1, true, 'multi notification is final array');
    TaskCheck.equal(ko.selectExtensions.readValue(select.options[0]) === n1 && ko.selectExtensions.readValue(select.options[1]) === n2, true, 'DOM order differs from model order');

    // A user change is written back in DOM order (option 1 before option 3).
    select.options[1].selected = false;
    select.options[2].selected = true;
    select.dispatchEvent(new Event('change', { bubbles: true }));
    TaskCheck.equal(model.chosen()[0] === n1, true, 'user change writes DOM order first');
    TaskCheck.equal(model.chosen()[1] === n3, true, 'user change writes DOM order second');
    clean(node);
})();

// Deleting a catalog entry removes the multi selection in one array update and hands over survivors.
(function multiDeleteAndRestore() {
    const node = root(`<select multiple data-bind="options: catalog, optionsText: 'name', optionsKey: 'id', selectedOptions: chosen"></select>`);
    const m1 = { id: 1, name: 'one' }, m2 = { id: 2, name: 'two' }, m3 = { id: 3, name: 'three' };
    const model = { catalog: ko.observableArray([m1, m2, m3]), chosen: ko.observableArray([m2, m3]) };
    ko.applyBindings(model, node);
    const select = node.querySelector('select');
    const notifications = [];
    model.chosen.subscribe(values => notifications.push(values));

    const n1 = { id: 1, name: 'new one' }, n2 = { id: 2, name: 'new two' };
    model.catalog([n1, n2]);                        // id=3 deleted, id=1 and id=2 are replacements
    TaskCheck.equal(model.chosen().length, 1, 'multi delete removes missing key');
    TaskCheck.equal(model.chosen()[0] === n2, true, 'multi delete hands over survivor');
    TaskCheck.equal(notifications.length, 1, 'multi delete is one array update');
    TaskCheck.equal([...select.options].filter(o => o.selected).length, 1, 'multi delete updates DOM');

    const n3 = { id: 3, name: 'new three' };
    model.catalog([n3, n1, n2]);                    // restoring id=3 must not resurrect selection
    TaskCheck.equal(model.chosen().length, 1, 'multi restore does not resurrect deleted key');
    TaskCheck.equal(model.chosen()[0] === n2, true, 'multi restore still hands over survivor');
    clean(node);
})();

// Single-select fallback with valueAllowUnset both off and on, including delete and restore.
(function singleDeleteAndRestore() {
    const node = root(`<select data-bind="options: catalog, optionsText: 'name', optionsKey: 'id', value: chosen"></select>`);
    const first = { id: 1, name: 'one' }, chosenOld = { id: 2, name: 'two' };
    const model = { catalog: ko.observableArray([first, chosenOld]), chosen: ko.observable(chosenOld) };
    ko.applyBindings(model, node);
    const select = node.querySelector('select');

    const replacement1 = { id: 1, name: 'new one' };
    model.catalog([replacement1]);                  // id=2 deleted; fall back to first
    TaskCheck.equal(model.chosen() === replacement1, true, 'single delete falls back to first');
    TaskCheck.equal(select.selectedIndex, 0, 'single delete selects fallback');

    // Restore and select id=2 again.
    const replacement2 = { id: 2, name: 'new two' };
    model.catalog([replacement1, replacement2]);
    model.chosen(replacement2);
    TaskCheck.equal(select.selectedIndex, 1, 'restored key can be selected');
    clean(node);

    // With valueAllowUnset on, an unmatched object is kept and the control shows no selection.
    const allowNode = root(`<select data-bind="options: catalog, optionsText: 'name', optionsKey: 'id', value: chosen, valueAllowUnset: true"></select>`);
    const a1 = { id: 1, name: 'one' }, a2 = { id: 2, name: 'two' };
    const allowModel = { catalog: ko.observableArray([a1, a2]), chosen: ko.observable(a2) };
    ko.applyBindings(allowModel, allowNode);
    const allowSelect = allowNode.querySelector('select');

    const kept = { id: 9, name: 'kept' };
    allowModel.chosen(kept);
    TaskCheck.equal(allowModel.chosen() === kept, true, 'allowUnset keeps unmatched object');
    TaskCheck.equal(allowSelect.selectedIndex, -1, 'allowUnset shows no selection');

    const returning = { id: 9, name: 'returned' };
    allowModel.catalog([a1, a2, returning]);
    TaskCheck.equal(allowModel.chosen() === returning, true, 'allowUnset hands over returning key');
    TaskCheck.equal(allowSelect.selectedIndex, 2, 'allowUnset selects returning key');

    // A key that is already in the catalog resolves immediately; a key missing from the catalog
    // under valueAllowUnset keeps the object as written until a matching entry returns.
    const removed = { id: 3, name: 'removed' };
    allowModel.chosen(removed);
    TaskCheck.equal(allowModel.chosen() === removed, true, 'allowUnset keeps unmatched object after write');
    TaskCheck.equal(allowSelect.selectedIndex, -1, 'allowUnset shows no selection after unmatched write');
    const restored = { id: 3, name: 'restored three' };
    allowModel.catalog([a1, returning, restored]);
    TaskCheck.equal(allowModel.chosen() === restored, true, 'allowUnset hands over once the deleted key returns');
    TaskCheck.equal(allowSelect.selectedIndex, 2, 'allowUnset selects the returning key');
    clean(allowNode);
})();

// A caption is an independent empty selection and never receives a key.
(function captionAndKeys() {
    const keyCalls = [];
    const node = root(`<select data-bind="options: catalog, optionsText: 'name', optionsKey: keyOf, optionsCaption: caption, value: chosen"></select>`);
    const one = { id: 1, name: 'one' }, two = { id: 2, name: 'two' };
    const model = {
        catalog: ko.observableArray([one, two]),
        chosen: ko.observable(undefined),
        caption: '请选择',
        keyOf: value => { keyCalls.push(value); return value.id; }
    };
    ko.applyBindings(model, node);
    const select = node.querySelector('select');

    TaskCheck.equal(select.options.length, 3, 'caption option present');
    TaskCheck.equal(select.selectedIndex, 0, 'caption selected for empty model');
    TaskCheck.equal(keyCalls.every(value => value === one || value === two), true, 'key function only called for catalog entries');

    model.chosen(two);
    TaskCheck.equal(select.selectedIndex, 2, 'caption binding selects keyed option');

    const newTwo = { id: 2, name: 'new two' };
    model.catalog([{ id: 1, name: 'new one' }, newTwo]);
    TaskCheck.equal(model.chosen() === newTwo, true, 'caption binding hands over on refresh');
    TaskCheck.equal(select.selectedIndex, 2, 'caption remains before catalog entries');

    model.catalog([{ id: 1, name: 'new one' }]);
    TaskCheck.equal(model.chosen() === undefined, true, 'caption fallback clears the value');
    TaskCheck.equal(select.selectedIndex, 0, 'caption fallback selects caption');
    TaskCheck.equal(keyCalls.indexOf(undefined), -1, 'key function never receives the caption');
    clean(node);
})();

// Numeric 1 and string '1' are different keys.
(function typedKeys() {
    const node = root(`<select data-bind="options: catalog, optionsText: 'name', optionsKey: 'id', value: chosen"></select>`);
    const num = { id: 1, name: 'number one' }, str = { id: '1', name: 'string one' };
    const model = { catalog: ko.observableArray([num, str]), chosen: ko.observable(str) };
    ko.applyBindings(model, node);
    const select = node.querySelector('select');

    TaskCheck.equal(select.selectedIndex, 1, 'string key selects string entry');

    const newNum = { id: 1, name: 'new number one' }, newStr = { id: '1', name: 'new string one' };
    model.catalog([newStr, newNum]);                // reordered replacements
    TaskCheck.equal(model.chosen() === newStr, true, 'string key survives refresh');
    TaskCheck.equal(select.selectedIndex, 0, 'string key selects reordered entry');

    model.chosen(num);
    TaskCheck.equal(model.chosen() === newNum, true, 'number key resolves to current number entry');
    TaskCheck.equal(select.selectedIndex, 1, 'number key selects number entry');
    clean(node);
})();

// Duplicate keys are rejected before the control or model changes, then can be fixed.
(function duplicateRejection() {
    const node = root(`<select data-bind="options: catalog, optionsText: 'name', optionsKey: 'id', value: chosen"></select>`);
    const one = { id: 1, name: 'one' }, two = { id: 2, name: 'two' };
    const model = { catalog: ko.observableArray([one, two]), chosen: ko.observable(two) };
    ko.applyBindings(model, node);
    const select = node.querySelector('select');

    let threw = false;
    try {
        model.catalog([{ id: 1, name: 'dup A' }, { id: 1, name: 'dup B' }]);
    } catch (e) {
        threw = true;
    }
    TaskCheck.equal(threw, true, 'duplicate keys rejected');
    TaskCheck.equal(select.options.length, 2, 'duplicate rejection keeps old options');
    TaskCheck.equal(select.options[1].textContent, 'two', 'duplicate rejection keeps old option text');
    TaskCheck.equal(ko.selectExtensions.readValue(select) === two, true, 'duplicate rejection keeps old selection');
    TaskCheck.equal(model.chosen() === two, true, 'duplicate rejection keeps model object');

    const newOne = { id: 1, name: 'new one' }, newTwo = { id: 2, name: 'new two' };
    model.catalog([newTwo, newOne]);
    TaskCheck.equal(model.chosen() === newTwo, true, 'fix after duplicate hands over');
    TaskCheck.equal(select.selectedIndex, 0, 'fix after duplicate selects keyed entry');

    // optionsIncludeDestroyed excludes destroyed duplicates before validation.
    const live = { id: 1, name: 'live' }, destroyed = { id: 1, name: 'destroyed', _destroy: true };
    model.catalog([live, destroyed]);
    TaskCheck.equal(model.chosen() === live, true, 'destroyed duplicate excluded from key check');
    TaskCheck.equal(select.options.length, 1, 'destroyed duplicate excluded from options');
    clean(node);
})();

// Invalid keys and throwing key functions are rejected without a partial update, then recover.
(function invalidKeyRejection() {
    let explode = false;
    const node = root(`<select data-bind="options: catalog, optionsText: 'name', optionsKey: keyOf, value: chosen"></select>`);
    const one = { id: 1, name: 'one' }, two = { id: 2, name: 'two' };
    const model = {
        catalog: ko.observableArray([one, two]),
        chosen: ko.observable(two),
        keyOf: value => { if (explode && value.id === 3) throw new Error('boom'); return value.id; }
    };
    ko.applyBindings(model, node);
    const select = node.querySelector('select');

    explode = true;
    let threw = false;
    try {
        model.catalog([{ id: 1, name: 'new one' }, { id: 3, name: 'bad' }]);
    } catch (e) {
        threw = true;
    }
    TaskCheck.equal(threw, true, 'throwing key function rejected');
    TaskCheck.equal(select.options.length, 2, 'throwing key function keeps old options');
    TaskCheck.equal(ko.selectExtensions.readValue(select) === two, true, 'throwing key function keeps selection');
    TaskCheck.equal(model.chosen() === two, true, 'throwing key function keeps model');

    explode = false;
    const newTwo = { id: 2, name: 'new two' };
    model.catalog([{ id: 1, name: 'new one' }, newTwo]);
    TaskCheck.equal(model.chosen() === newTwo, true, 'recovery after key error');

    // An empty string is not a valid business key.
    const badNode = root(`<select data-bind="options: catalog, optionsText: 'name', optionsKey: 'id', value: chosen"></select>`);
    const badModel = { catalog: ko.observableArray([{ id: 1, name: 'one' }, { id: 2, name: 'two' }]), chosen: ko.observable(undefined) };
    ko.applyBindings(badModel, badNode);
    let badThrew = false;
    try {
        badModel.catalog([{ id: '', name: 'empty' }]);
    } catch (e) {
        badThrew = true;
    }
    TaskCheck.equal(badThrew, true, 'empty string key rejected');
    TaskCheck.equal(badNode.querySelector('select').options.length, 2, 'invalid key keeps old options');
    clean(badNode);
    clean(node);
})();

// optionsValue produces the actual option value first; optionsKey is derived from that value.
(function optionsValueThenKey() {
    const node = root(`<select data-bind="options: catalog, optionsText: label, optionsValue: 'id', optionsKey: keyFromValue, value: chosen"></select>`);
    const one = { id: 1, label: 'one' }, two = { id: 2, label: 'two' };
    const model = {
        catalog: ko.observableArray([one, two]),
        chosen: ko.observable(2),
        label: item => ko.isObservable(item) ? item() : item.label,
        keyFromValue: value => value
    };
    ko.applyBindings(model, node);
    const select = node.querySelector('select');

    TaskCheck.equal(model.chosen(), 2, 'optionsValue keeps scalar model value');
    TaskCheck.equal(select.selectedIndex, 1, 'optionsValue selects keyed scalar');

    const newOne = { id: 1, label: 'new one' }, newTwo = { id: 2, label: 'new two' };
    model.catalog([newTwo, newOne]);
    TaskCheck.equal(model.chosen(), 2, 'optionsValue refresh keeps scalar value');
    TaskCheck.equal(select.selectedIndex, 0, 'optionsValue refresh selects reordered scalar');
    clean(node);
})();

// Plain options without optionsKey keep their legacy behavior, including optionsAfterRender.
(function legacyBindings() {
    const afterRenderNodes = [];
    const node = root(`<select data-bind="options: catalog, optionsText: 'name', value: chosen, optionsAfterRender: afterRender"></select>`);
    const old1 = { id: 1, name: 'One' }, old2 = { id: 2, name: 'Two' };
    const model = { catalog: ko.observableArray([old1, old2]), chosen: ko.observable(old2), afterRender: node => afterRenderNodes.push(node) };
    ko.applyBindings(model, node);
    const select = node.querySelector('select');

    TaskCheck.equal(model.chosen() === old2, true, 'legacy initial object');
    TaskCheck.equal(afterRenderNodes.length, 2, 'legacy optionsAfterRender called per option');

    const new2 = { id: 2, name: 'New Two' }, new1 = { id: 1, name: 'New One' };
    model.catalog([new2, new1]);
    TaskCheck.equal(model.chosen() === new2, true, 'legacy refresh falls back to first object');
    TaskCheck.equal(select.selectedIndex, 0, 'legacy refresh selects first option');
    clean(node);

    const stringNode = root(`<select data-bind="options: values, value: picked"></select>`);
    const stringModel = { values: ko.observableArray(['a', 'b']), picked: ko.observable('b') };
    ko.applyBindings(stringModel, stringNode);
    const stringSelect = stringNode.querySelector('select');
    TaskCheck.equal(stringSelect.selectedIndex, 1, 'plain string options initial selection');
    TaskCheck.equal(ko.selectExtensions.readValue(stringSelect), 'b', 'plain string option value');
    TaskCheck.equal(stringSelect.options[0].textContent, 'a', 'plain string options keep order');
    clean(stringNode);
})();

// Two selects have independent key domains; cleaning one form leaves the other working.
(function independentFormsAndCleanNode() {
    const firstNode = root(`<select data-bind="options: catalog, optionsText: 'name', optionsKey: 'id', value: chosen"></select>`);
    const secondNode = root(`<select data-bind="options: catalog, optionsText: 'name', optionsKey: 'id', value: chosen"></select>`);
    const firstOld = { id: 1, name: 'first old' }, secondOld = { id: 1, name: 'second old' };
    const firstModel = { catalog: ko.observableArray([firstOld]), chosen: ko.observable(firstOld) };
    const secondModel = { catalog: ko.observableArray([secondOld]), chosen: ko.observable(secondOld) };
    ko.applyBindings(firstModel, firstNode);
    ko.applyBindings(secondModel, secondNode);

    const firstNew = { id: 1, name: 'first new' };
    firstModel.catalog([firstNew]);
    TaskCheck.equal(firstModel.chosen() === firstNew, true, 'first form refreshes independently');
    TaskCheck.equal(secondModel.chosen() === secondOld, true, 'second form untouched by first refresh');

    ko.cleanNode(firstNode);
    const secondNew = { id: 1, name: 'second new' };
    secondModel.catalog([secondNew]);
    TaskCheck.equal(secondModel.chosen() === secondNew, true, 'second form still works after first cleanNode');
    TaskCheck.equal(ko.selectExtensions.readValue(secondNode.querySelector('select')) === secondNew, true, 'second form DOM still keyed after first cleanNode');
    clean(secondNode);
    clean(firstNode);
})();

TaskCheck.done();
