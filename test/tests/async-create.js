/*
 * Tests for the non-blocking concurrent create mode
 * (settings.nonBlockingCreate).
 *
 * Every submission freezes its text into an independent pending item;
 * create() callbacks settle only their own record, may complete out of
 * order, and late callbacks after removal/clear/setValue/destroy are
 * ignored.
 */

describe('non-blocking async create', function() {

	// Manual-callback create(): each submission registers a request whose
	// `cb` is the per-attempt idempotent completion wrapper. The create
	// function returns undefined so it behaves like a callback-style async
	// request that completes whenever the test chooses.
	function acDeferredCreate() {
		const requests = [];
		const create = function(input, cb) {
			const req = { input: input, cb: cb };
			requests.push(req);
			return undefined;
		};
		return { create: create, requests: requests };
	}

	function acSetup(options) {
		const defer = acDeferredCreate();
		const test = setup_test('<input type="text" autocomplete="off" placeholder="Add tags...">', Object.assign({
			create: defer.create,
			nonBlockingCreate: true
		}, options || {}));

		const inst = test.instance;

		function submit(text) {
			inst.control_input.value = text;
			inst.createItem();
			return defer.requests[defer.requests.length - 1];
		}
		function resolve(req, data) {
			req.cb(data || { value: req.input, text: req.input });
		}
		function fail(req) {
			req.cb();
		}
		function pendingChips() {
			return Array.prototype.slice.call(inst.control.querySelectorAll('[data-ts-pending]'));
		}
		function itemValues() {
			return Array.prototype.map.call(inst.control.querySelectorAll('[data-ts-item]'), function(el) {
				return el.dataset.value;
			});
		}
		function controlSequence() {
			return Array.prototype.map.call(inst.control.children, function(el) {
				if( el.hasAttribute('data-ts-pending') ) return 'P' + el.getAttribute('data-ts-pending');
				if( el.hasAttribute('data-ts-item') ) return 'I:' + el.dataset.value;
				return el.tagName;
			});
		}
		function typeInto(el, text) {
			return new Promise(function(resolve) {
				syn.type(text, el, function() { resolve(); });
			});
		}

		return {
			test: test,
			inst: inst,
			requests: defer.requests,
			submit: submit,
			resolve: resolve,
			fail: fail,
			pendingChips: pendingChips,
			itemValues: itemValues,
			controlSequence: controlSequence,
			typeInto: typeInto
		};
	}

	it_n('should create an independent pending item per submit and never lock the input', function() {
		const h = acSetup();
		const inst = h.inst;

		const r1 = h.submit('one');
		expect(h.requests).to.have.length(1);
		expect(r1.input).to.equal('one');
		expect(inst.pendingCreates).to.have.length(1);
		expect(inst.pendingCreates[0].status).to.equal('pending');
		expect(h.pendingChips()).to.have.length(1);
		expect(h.pendingChips()[0].getAttribute('data-ts-pending')).to.equal(String(inst.pendingCreates[0].id));
		expect(h.pendingChips()[0].querySelector('.ts-pending-label').textContent).to.equal('one');

		// the submitted text is frozen on the chip and removed from the box
		expect(inst.control_input.value).to.equal('');
		// the control stays interactive: no legacy lock
		expect(inst.isLocked).to.equal(false);

		const r2 = h.submit('two');
		expect(h.requests).to.have.length(2);
		expect(inst.pendingCreates.map(function(r) { return r.seq; })).to.eql([1, 2]);
		expect(h.pendingChips().map(function(c) { return c.querySelector('.ts-pending-label').textContent; })).to.eql(['one', 'two']);
		expect(inst.control_input.value).to.equal('');
		expect(h.controlSequence()).to.eql(['P1', 'P2', 'INPUT']);

		h.resolve(r1);
		h.resolve(r2);
		expect(inst.items).to.eql(['one', 'two']);
		expect(h.itemValues()).to.eql(['one', 'two']);
		expect(h.pendingChips()).to.have.length(0);
		expect(h.controlSequence()).to.eql(['I:one', 'I:two', 'INPUT']);
	});

	it_n('should let the user type the next tag while the first request is still pending', async function() {
		const h = acSetup();
		const inst = h.inst;

		await asyncClick(inst.control);
		await h.typeInto(inst.control_input, 'alpha[enter]');

		expect(h.requests).to.have.length(1);
		expect(h.requests[0].input).to.equal('alpha');
		expect(h.pendingChips()).to.have.length(1);
		expect(inst.control_input.value).to.equal('');
		expect(inst.isLocked).to.equal(false);

		// immediately type the second tag while alpha is unresolved
		await h.typeInto(inst.control_input, 'beta');
		expect(inst.control_input.value).to.equal('beta');

		// resolving the first request must not clear the text currently in the box
		h.resolve(h.requests[0]);
		expect(inst.items).to.eql(['alpha']);
		expect(inst.control_input.value).to.equal('beta');

		await h.typeInto(inst.control_input, '[enter]');
		expect(h.requests).to.have.length(2);
		expect(h.requests[1].input).to.equal('beta');
		// alpha has already settled into an item; only beta's chip is pending
		expect(h.pendingChips().map(function(c) { return c.querySelector('.ts-pending-label').textContent; })).to.eql(['beta']);
		expect(h.controlSequence()).to.eql(['I:alpha', 'P2', 'INPUT']);

		h.resolve(h.requests[1]);
		expect(inst.items).to.eql(['alpha', 'beta']);
		expect(h.controlSequence()).to.eql(['I:alpha', 'I:beta', 'INPUT']);
	});

	it_n('should submit through the dropdown create option without locking', async function() {
		const h = acSetup();
		const inst = h.inst;

		await asyncClick(inst.control);
		await h.typeInto(inst.control_input, 'dropdown-tag');
		await waitFor(50);

		// the default option_create template renders a `.create` prompt
		const createOption = inst.dropdown.querySelector('.create');
		assert.isOk(createOption, 'create option should be visible');

		await asyncClick(createOption);
		expect(h.requests).to.have.length(1);
		expect(h.requests[0].input).to.equal('dropdown-tag');
		expect(h.pendingChips()).to.have.length(1);
		expect(inst.isLocked).to.equal(false);

		h.resolve(h.requests[0]);
		expect(inst.items).to.eql(['dropdown-tag']);
	});

	it_n('should keep submission order when completions arrive out of order and preserve current caret', function() {
		const h = acSetup();
		const inst = h.inst;

		const a = h.submit('a');
		const b = h.submit('b');
		const c = h.submit('c');

		// user starts typing a later tag while requests are in flight
		inst.control_input.focus();
		inst.control_input.value = 'later';
		inst.control_input.setSelectionRange(2, 2);

		// middle request completes first
		h.resolve(b, { value: 'v2', text: 'Second' });
		expect(inst.items).to.eql(['v2']);
		expect(h.itemValues()).to.eql(['v2']);
		expect(h.controlSequence()).to.eql(['P1', 'I:v2', 'P3', 'INPUT']);

		// first request completes afterwards and takes its submitted slot
		h.resolve(a, { value: 'v1', text: 'First' });
		expect(inst.items).to.eql(['v1', 'v2']);
		expect(h.itemValues()).to.eql(['v1', 'v2']);
		expect(h.controlSequence()).to.eql(['I:v1', 'I:v2', 'P3', 'INPUT']);

		// last completes last
		h.resolve(c, { value: 'v3', text: 'Third' });
		expect(inst.items).to.eql(['v1', 'v2', 'v3']);
		expect(h.itemValues()).to.eql(['v1', 'v2', 'v3']);
		expect(inst.getValue()).to.equal('v1,v2,v3');
		expect(h.pendingChips()).to.have.length(0);
		expect(h.controlSequence()).to.eql(['I:v1', 'I:v2', 'I:v3', 'INPUT']);

		// the callbacks never touched the user's current input or caret
		expect(inst.control_input.value).to.equal('later');
		expect(inst.control_input.selectionStart).to.equal(2);
	});

	it_n('should merge identical returned values with the default dedup rule', function() {
		const h = acSetup();
		const a = h.submit('one');
		const b = h.submit('two');

		h.resolve(a, { value: 'same', text: 'Same' });
		h.resolve(b, { value: 'same', text: 'Same updated' });

		expect(h.inst.items).to.eql(['same']);
		expect(h.itemValues()).to.eql(['same']);
		expect(h.pendingChips()).to.have.length(0);
		// addOption() merges the returned data into the existing option
		expect(h.inst.options['same'].text).to.equal('Same updated');
	});

	it_n('should merge a result whose value is already selected', function() {
		const h = acSetup({ options: [{ value: 'old', text: 'Old' }], items: ['old'] });
		const inst = h.inst;

		expect(inst.items).to.eql(['old']);

		const req = h.submit('new');
		h.resolve(req, { value: 'old', text: 'Old' });

		expect(inst.items).to.eql(['old']);
		expect(h.itemValues()).to.eql(['old']);
		expect(h.pendingChips()).to.have.length(0);
	});

	it_n('should allow duplicate values when duplicates is enabled', function() {
		const h = acSetup({ duplicates: true });
		const a = h.submit('one');
		const b = h.submit('two');

		h.resolve(a, { value: 'same', text: 'Same' });
		h.resolve(b, { value: 'same', text: 'Same' });

		expect(h.inst.items).to.eql(['same', 'same']);
		expect(h.itemValues()).to.eql(['same', 'same']);
		expect(h.inst.control.querySelectorAll('[data-ts-item][data-value="same"]').length).to.equal(2);
	});

	it_n('should count pending items towards maxItems and free capacity on removal/settle', function() {
		const h = acSetup({ maxItems: 2 });
		const inst = h.inst;

		const a = h.submit('a');
		const b = h.submit('b');

		expect(inst.items.length).to.equal(0);
		expect(inst.activePendingCreates().length).to.equal(2);
		expect(inst.isFull()).to.equal(true);
		expect(inst.wrapper.classList.contains('full')).to.equal(true);

		// the dropdown refuses to open while the capacity is reserved
		inst.open();
		expect(inst.isOpen).to.equal(false);

		// a third submission is rejected by the capacity check
		h.submit('c');
		expect(h.requests).to.have.length(2);
		expect(inst.pendingCreates).to.have.length(2);

		// settling one converts its pending slot into an item: total stays 2
		h.resolve(a, { value: 'a', text: 'A' });
		expect(inst.items).to.eql(['a']);
		expect(inst.activePendingCreates().length).to.equal(1);
		expect(inst.isFull()).to.equal(true);

		// still at capacity: another submission is rejected
		h.submit('d');
		expect(h.requests).to.have.length(2);

		// removing the remaining pending item frees a slot
		inst.removePendingCreate(inst.pendingCreates[1].id);
		expect(inst.activePendingCreates().length).to.equal(0);
		expect(inst.isFull()).to.equal(false);

		const c = h.submit('c');
		expect(h.requests).to.have.length(3);

		h.resolve(c, { value: 'c', text: 'C' });
		// late callback of the removed b must not re-insert it
		h.resolve(b, { value: 'b', text: 'B' });

		expect(inst.items).to.eql(['a', 'c']);
		expect(h.itemValues()).to.eql(['a', 'c']);
	});

	it_n('should mark only the failed item and retry it through its own button', async function() {
		const h = acSetup();
		const inst = h.inst;

		const a = h.submit('one');
		const b = h.submit('two');

		h.fail(a);

		const recA = inst.pendingCreates[0];
		const recB = inst.pendingCreates[1];
		expect(recA.status).to.equal('error');
		expect(recA.el.classList.contains('ts-pending--error')).to.equal(true);
		expect(recA.el.querySelector('.ts-pending-retry').style.display).to.not.equal('none');

		// the other request is untouched
		expect(recB.status).to.equal('pending');
		expect(recB.el.classList.contains('ts-pending--error')).to.equal(false);
		expect(recB.el.querySelector('.ts-pending-retry').style.display).to.equal('none');
		expect(inst.items.length).to.equal(0);

		// click the retry button belonging to A's chip only
		await asyncClick(recA.el.querySelector('.ts-pending-retry'));

		expect(h.requests).to.have.length(3);
		const retryReq = h.requests[2];
		expect(retryReq.input).to.equal('one');
		expect(recA.attempts).to.equal(2);
		expect(recA.status).to.equal('pending');
		expect(recA.el.classList.contains('ts-pending--error')).to.equal(false);

		// invoking the failed attempt's callback again is a no-op
		a.cb({ value: 'stale', text: 'Stale' });
		expect(inst.items.length).to.equal(0);

		h.resolve(retryReq, { value: 'one', text: 'One' });
		expect(inst.items).to.eql(['one']);

		h.resolve(b, { value: 'two', text: 'Two' });
		expect(inst.items).to.eql(['one', 'two']);
	});

	it_n('should ignore callbacks from a superseded retry attempt', function() {
		const h = acSetup();
		const inst = h.inst;

		const a = h.submit('one');
		const record = inst.pendingCreates[0];

		expect(inst.retryPendingCreate(record.id)).to.equal(true);
		expect(h.requests).to.have.length(2);
		const retryReq = h.requests[1];

		// the first attempt's late callback is superseded by the retry
		a.cb({ value: 'old-attempt', text: 'Old' });
		expect(inst.items.length).to.equal(0);

		// the new attempt's callback twice still settles only once
		retryReq.cb({ value: 'one', text: 'One' });
		retryReq.cb({ value: 'one-double', text: 'Double' });

		expect(inst.items).to.eql(['one']);
		expect(h.itemValues()).to.eql(['one']);
		expect(inst.options).to.have.property('one');
		expect(inst.options).to.not.have.property('one-double');
	});

	it_n('should make a double completion callback take effect only once', function() {
		const h = acSetup();
		const r = h.submit('one');

		r.cb({ value: 'first', text: 'First' });
		r.cb({ value: 'second', text: 'Second' });

		expect(h.inst.items).to.eql(['first']);
		expect(h.itemValues()).to.eql(['first']);
		expect(h.inst.options).to.have.property('first');
		expect(h.inst.options).to.not.have.property('second');

		// synchronous callback wins over a concurrently returned value
		const test2 = setup_test('<input type="text">', {
			nonBlockingCreate: true,
			create: function(input, cb) {
				cb({ value: 'cb-value', text: 'CB' });
				return { value: 'return-value', text: 'Return' };
			}
		});
		test2.instance.createItem('mixed');
		expect(test2.instance.items).to.eql(['cb-value']);
	});

	it_n('should remove a pending item via API and its remove button and ignore late callbacks', async function() {
		const h = acSetup();
		const inst = h.inst;

		const a = h.submit('one');
		const b = h.submit('two');

		const recA = inst.pendingCreates[0];
		expect(inst.removePendingCreate(recA.id)).to.equal(true);
		expect(recA.status).to.equal('cancelled');
		expect(h.pendingChips()).to.have.length(1);

		// late completion of the removed request must not insert anything
		h.resolve(a, { value: 'one', text: 'One' });
		expect(inst.items.length).to.equal(0);

		// remove B through the chip's own remove button
		const recB = inst.pendingCreates[1];
		await asyncClick(recB.el.querySelector('.ts-pending-remove'));

		expect(recB.status).to.equal('cancelled');
		expect(h.pendingChips()).to.have.length(0);

		h.resolve(b, { value: 'two', text: 'Two' });
		expect(inst.items.length).to.equal(0);
	});

	it_n('should cancel pending requests on clear() and ignore their late callbacks', function() {
		const h = acSetup();
		const inst = h.inst;

		const a = h.submit('one');
		const b = h.submit('two');
		let clearEvents = 0;
		inst.on('clear', function() { clearEvents++; });

		inst.clear();

		expect(h.pendingChips()).to.have.length(0);
		expect(inst.pendingCreates.every(function(r) { return r.status === 'cancelled'; })).to.equal(true);

		h.resolve(a, { value: 'one', text: 'One' });
		h.resolve(b, { value: 'two', text: 'Two' });

		expect(inst.items).to.eql([]);
		expect(inst.getValue()).to.equal('');
		expect(clearEvents).to.equal(1);
	});

	it_n('should cancel pending requests on setValue() and ignore their late callbacks', function() {
		const h = acSetup({ options: [{ value: 'x', text: 'X' }] });
		const inst = h.inst;

		const c = h.submit('three');
		const d = h.submit('four');

		inst.setValue(['x']);

		expect(inst.items).to.eql(['x']);
		expect(h.itemValues()).to.eql(['x']);
		expect(h.pendingChips()).to.have.length(0);
		expect(inst.pendingCreates.every(function(r) { return r.status === 'cancelled'; })).to.equal(true);

		h.resolve(c, { value: 'three', text: 'Three' });
		h.resolve(d, { value: 'four', text: 'Four' });

		expect(inst.items).to.eql(['x']);
		expect(h.itemValues()).to.eql(['x']);
	});

	it_n('should invalidate pending callbacks after destroy() without throwing', function() {
		const h = acSetup();
		const inst = h.inst;

		const a = h.submit('one');
		const b = h.submit('two');

		inst.destroy();

		expect(h.test.select.tomselect).to.equal(undefined);
		expect(document.body.contains(inst.wrapper)).to.equal(false);
		expect(document.body.contains(h.test.select)).to.equal(true);

		expect(function() {
			a.cb({ value: 'one', text: 'One' });
			b.cb({ value: 'two', text: 'Two' });
		}).to.not.throw();

		expect(inst.items).to.eql([]);
	});

	it_n('should emit change events in submission order as requests settle', function() {
		const h = acSetup();
		const inst = h.inst;

		const nativeChanges = [];
		h.test.select.addEventListener('change', function() {
			nativeChanges.push(h.test.select.value);
		});

		const tsChanges = [];
		inst.on('change', function(value) { tsChanges.push(value); });

		const a = h.submit('a');
		const b = h.submit('b');
		const c = h.submit('c');

		h.resolve(b, { value: 'b', text: 'B' });
		h.resolve(a, { value: 'a', text: 'A' });
		h.resolve(c, { value: 'c', text: 'C' });

		expect(tsChanges).to.eql(['b', 'a,b', 'a,b,c']);
		expect(nativeChanges).to.eql(['b', 'a,b', 'a,b,c']);
	});

	it_n('should not emit change for a merged duplicate result', function() {
		const h = acSetup();
		const inst = h.inst;

		const changes = [];
		inst.on('change', function(value) { changes.push(value); });

		const a = h.submit('one');
		const b = h.submit('two');
		h.resolve(a, { value: 'same', text: 'Same' });
		h.resolve(b, { value: 'same', text: 'Same' });

		expect(changes).to.eql(['same']);
		expect(inst.items).to.eql(['same']);
	});

	it_n('should work with a synchronous create() returning data', function() {
		const test = setup_test('<input type="text">', {
			nonBlockingCreate: true,
			create: function(input) {
				return { value: input, text: input.toUpperCase() };
			}
		});
		const inst = test.instance;
		const changes = [];
		inst.on('change', function(value) { changes.push(value); });

		const result = inst.createItem('sync-tag');

		expect(result).to.equal(true);
		expect(inst.items).to.eql(['sync-tag']);
		expect(inst.options['sync-tag'].text).to.equal('SYNC-TAG');
		expect(inst.pendingCreates).to.have.length(1);
		expect(inst.pendingCreates[0].status).to.equal('success');
		expect(inst.control.querySelectorAll('[data-ts-pending]')).to.have.length(0);
		expect(inst.control.querySelectorAll('[data-ts-item]').length).to.equal(1);
		expect(inst.control_input.value).to.equal('');
		expect(changes).to.eql(['sync-tag']);
	});

	it_n('should work with create: true (implicit synchronous create)', function() {
		const test = setup_test('<input type="text">', {
			nonBlockingCreate: true,
			create: true
		});

		test.instance.control_input.value = 'plain';
		test.instance.createItem();

		expect(test.instance.items).to.eql(['plain']);
		expect(test.instance.control.querySelectorAll('[data-ts-item]').length).to.equal(1);
		expect(test.instance.control.querySelectorAll('[data-ts-pending]').length).to.equal(0);
	});

	it_n('should be compatible with createOnBlur and settle the blurred request later', async function() {
		const h = acSetup({ createOnBlur: true });
		const inst = h.inst;

		await asyncClick(inst.control);
		await h.typeInto(inst.control_input, 'blurtag');
		expect(inst.control_input.value).to.equal('blurtag');

		// clicking outside the control blurs it; createOnBlur submits the text
		await asyncClick(document.body);

		expect(h.requests).to.have.length(1);
		expect(h.requests[0].input).to.equal('blurtag');
		expect(h.pendingChips()).to.have.length(1);
		// blur deactivation ran immediately (dropdown closed), not at completion
		expect(inst.isOpen).to.equal(false);
		expect(inst.isFocused).to.equal(false);

		h.resolve(h.requests[0], { value: 'blurtag', text: 'Blurtag' });
		expect(inst.items).to.eql(['blurtag']);
		expect(h.pendingChips()).to.have.length(0);
	});

	it_n('should expose lifecycle events and support the asyncCreate alias', function() {
		const h = acSetup();
		const events = [];
		h.inst.on('pending_create', function(record) { events.push('create:' + record.id); });
		h.inst.on('pending_error', function(record) { events.push('error:' + record.id); });
		h.inst.on('pending_remove', function(record) { events.push('remove:' + record.id); });

		const a = h.submit('one');
		h.fail(a);
		h.inst.removePendingCreate(h.inst.pendingCreates[0].id);

		expect(events).to.eql(['create:1', 'error:1', 'remove:1']);

		// descriptive alias enables the same mode
		const aliasTest = setup_test('<input type="text">', {
			asyncCreate: true,
			create: function(input, cb) { /* deferred */ }
		});
		expect(aliasTest.instance.settings.nonBlockingCreate).to.equal(true);
		aliasTest.instance.control_input.value = 'alias-tag';
		aliasTest.instance.createItem();
		expect(aliasTest.instance.pendingCreates).to.have.length(1);
		aliasTest.instance.destroy();
	});

});
