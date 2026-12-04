/**
 * Interaction checks for the stable command-ID rebinding API added to the
 * Mousetrap instance.
 *
 * Run with:
 *   ./node_modules/.bin/mocha --reporter spec task_support/rebinding.test.cjs
 *
 * The tests drive real DOM events through jsdom and Mousetrap's actual event
 * entry points (the same listeners the library registers), using sinon spies
 * and the repository's existing jsdom / sinon dependencies.
 */
'use strict';

var path = require('path');
var fs = require('fs');
var sinon = require('sinon');
var chai = require('chai');
var expect = chai.expect;

require('jsdom-global')();

var Mousetrap = require('../mousetrap');
var KeyEvent = require('../tests/libs/key-event');

// Load the bundled pause plugin the same way examples/rebinding.html does:
// it augments Mousetrap.prototype.stopCallback with the `paused` flag.
global.Mousetrap = Mousetrap;
require('../plugins/pause/mousetrap-pause.js');

var window = global.window;
var document = global.document;

var MODIFIER_KEY_CODES = { ctrl: 17, shift: 16, alt: 18, meta: 91 };

/* ------------------------------------------------------------------ */
/* event / DOM helpers                                                 */
/* ------------------------------------------------------------------ */

function makeKeyEvent(type, opts) {
    opts = opts || {};
    var event = new window.KeyboardEvent(type, {
        bubbles: true,
        cancelable: true,
        key: opts.key || '',
        ctrlKey: !!(opts.ctrl || (opts.mods && opts.mods.indexOf('ctrl') !== -1)),
        altKey: !!(opts.alt || (opts.mods && opts.mods.indexOf('alt') !== -1)),
        shiftKey: !!(opts.shift || (opts.mods && opts.mods.indexOf('shift') !== -1)),
        metaKey: !!(opts.meta || (opts.mods && opts.mods.indexOf('meta') !== -1))
    });

    // jsdom 13 exposes keyCode/which as read-only prototype getters; the real
    // Mousetrap entry point reads e.which (falling back to e.keyCode), so give
    // the event concrete values like the repository's KeyEvent helper does.
    Object.defineProperty(event, 'keyCode', { value: opts.keyCode, configurable: true });
    Object.defineProperty(event, 'which', { value: opts.which != null ? opts.which : opts.keyCode, configurable: true });
    Object.defineProperty(event, 'repeat', { value: !!opts.repeat, configurable: true });
    Object.defineProperty(event, 'isComposing', { value: !!opts.composing, configurable: true });
    return event;
}

function fireKey(el, type, opts) {
    var event = makeKeyEvent(type, opts);
    el.dispatchEvent(event);
    return event;
}

/**
 * Dispatches one complete pressed group: modifier downs, the main key down
 * (plus OS repeats) and the key ups in the requested release order.  This is
 * the granular event sequence the recorder's all-keys-released rule needs.
 */
function recordGroup(session, el, spec) {
    spec = spec || {};
    var mods = spec.mods || [];
    var main = spec.main;
    var i;

    mods.forEach(function (mod) {
        fireKey(el, 'keydown', { keyCode: MODIFIER_KEY_CODES[mod], key: mod, mods: mods });
    });

    fireKey(el, 'keydown', { keyCode: main.code, key: main.key, mods: mods });

    var repeats = spec.repeats || 0;
    for (i = 0; i < repeats; ++i) {
        fireKey(el, 'keydown', { keyCode: main.code, key: main.key, mods: mods, repeat: true });
    }

    if (spec.release === 'mod-first') {
        mods.forEach(function (mod) {
            fireKey(el, 'keyup', { keyCode: MODIFIER_KEY_CODES[mod], key: mod, mods: mods });
        });
        fireKey(el, 'keyup', { keyCode: main.code, key: main.key, mods: mods });
    } else {
        fireKey(el, 'keyup', { keyCode: main.code, key: main.key, mods: mods });
        mods.forEach(function (mod) {
            fireKey(el, 'keyup', { keyCode: MODIFIER_KEY_CODES[mod], key: mod, mods: mods });
        });
    }

    return session;
}

function createArea() {
    var area = document.createElement('div');
    area.className = 'rebind-area';
    area.tabIndex = 0;

    var innerButton = document.createElement('button');
    innerButton.type = 'button';
    innerButton.textContent = 'area toolbar button';
    area.appendChild(innerButton);

    var outsideInput = document.createElement('input');
    outsideInput.type = 'text';
    outsideInput.className = 'outside-focus';
    outsideInput.placeholder = 'outside';

    document.body.appendChild(area);
    document.body.appendChild(outsideInput);

    domNodes.push(area, outsideInput);

    return { area: area, innerButton: innerButton, outsideInput: outsideInput };
}

function createInstance(area) {
    var m = new Mousetrap(area);
    instances.push(m);
    return m;
}

/* ------------------------------------------------------------------ */
/* shared state                                                        */
/* ------------------------------------------------------------------ */

var sandbox;
var domNodes = [];
var instances = [];

beforeEach(function () {
    sandbox = sinon.createSandbox();
    domNodes = [];
    instances = [];
});

afterEach(function () {
    sandbox.restore();
    instances.forEach(function (m) {
        try {
            m.reset();
        } catch (error) {
            /* the instance may already be torn down by the test */
        }
    });
    instances = [];
    domNodes.forEach(function (node) {
        if (node.parentNode) {
            node.parentNode.removeChild(node);
        }
    });
    domNodes = [];
});

function commandSet(overrides) {
    var order = [];
    var callbacks = {
        save: sandbox.spy(function () { order.push('save'); }),
        find: sandbox.spy(function () { order.push('find'); }),
        open: sandbox.spy(function () { order.push('open'); }),
        bold: sandbox.spy(function () { order.push('bold'); })
    };

    var commands = [
        { id: 'save', combo: 'ctrl+s', callback: callbacks.save },
        { id: 'find', combo: 'ctrl+k', callback: callbacks.find },
        { id: 'open', combo: 'ctrl+o', callback: callbacks.open }
    ];

    if (overrides) {
        commands.forEach(function (command) {
            if (overrides[command.id]) {
                Object.keys(overrides[command.id]).forEach(function (key) {
                    command[key] = overrides[command.id][key];
                });
            }
        });
    }

    return { commands: commands, callbacks: callbacks, order: order };
}

/* ------------------------------------------------------------------ */
/* registration / queries                                              */
/* ------------------------------------------------------------------ */

describe('stable command registration', function () {
    it('normalizes names, aliases and casing and supports binding queries', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        var cb = sandbox.spy();

        m.registerCommands([
            { id: 'save', combo: 'Ctrl+S', callback: cb },
            { id: 'altcmd', combo: 'option+k', callback: cb },
            { id: 'metaCmd', combo: 'Command+P', callback: cb }
        ]);

        expect(m.getBinding('save')).to.equal('ctrl+s');
        expect(m.getBinding('altcmd')).to.equal('alt+k');
        expect(m.getBinding('metaCmd')).to.equal('meta+p');

        expect(m.getCommand('save')).to.include({ id: 'save', combo: 'ctrl+s', canonical: 'ctrl+s' });
        expect(m.getCommand('missing')).to.equal(null);

        expect(m.getBindingOwner('CTRL+S')).to.equal('save');
        expect(m.getBindingOwner('option+K')).to.equal('altcmd');
        expect(m.getBindingOwner('command+p')).to.equal('metaCmd');
        expect(m.getBindingOwner('nonsense combo!!')).to.equal(null);

        var ids = m.getCommands().map(function (c) { return c.id; });
        expect(ids).to.deep.equal(['save', 'altcmd', 'metaCmd']);
        expect(m.getCommand('save').label).to.equal('Ctrl + S');
    });

    it('rejects a batch with a duplicate id inside the batch as a whole', function () {
        var handle = createArea();
        var m = createInstance(handle.area);

        expect(function () {
            m.registerCommands([
                { id: 'a', combo: 'ctrl+a', callback: function () {} },
                { id: 'a', combo: 'ctrl+b', callback: function () {} }
            ]);
        }).to.throw(/Duplicate command id/);

        expect(m.getCommands()).to.have.length(0);
        expect(m.getBinding('a')).to.equal(null);
        expect(m.getCommandRegistryVersion()).to.equal(0);
    });

    it('rejects a batch with an id already registered and rolls the whole batch back', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        m.registerCommands([{ id: 'existing', combo: 'ctrl+e', callback: function () {} }]);
        var versionAfterFirst = m.getCommandRegistryVersion();

        expect(function () {
            m.registerCommands([
                { id: 'newcomer', combo: 'ctrl+n', callback: function () {} },
                { id: 'existing', combo: 'ctrl+x', callback: function () {} }
            ]);
        }).to.throw(/Duplicate command id/);

        expect(m.getCommand('newcomer')).to.equal(null);
        expect(m.getBinding('existing')).to.equal('ctrl+e');
        expect(m.getCommandRegistryVersion()).to.equal(versionAfterFirst);
    });

    it('rejects equivalent combinations (case, aliases and shifted symbols)', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        m.registerCommands([{ id: 'first', combo: 'ctrl+k', callback: function () {} }]);

        expect(function () {
            m.registerCommands([{ id: 'second', combo: 'Ctrl+K', callback: function () {} }]);
        }).to.throw(/already owned by command "first"/);
        expect(m.getCommand('second')).to.equal(null);

        expect(function () {
            m.registerCommands([{ id: 'altOne', combo: 'alt+x', callback: function () {} }]);
        }).to.not.throw();
        expect(function () {
            m.registerCommands([{ id: 'altTwo', combo: 'option+X', callback: function () {} }]);
        }).to.throw(/already owned by command "altOne"/);

        // "*" is the shifted 8 key and must be equivalent to "shift+8"
        expect(function () {
            m.registerCommands([{ id: 'star', combo: '*', callback: function () {} }]);
        }).to.not.throw();
        expect(m.getBinding('star')).to.equal('shift+8');
        expect(function () {
            m.registerCommands([{ id: 'star2', combo: 'shift+8', callback: function () {} }]);
        }).to.throw(/already owned by command "star"/);

        expect(m.getCommands().map(function (c) { return c.id; })).to.deep.equal([
            'first', 'altOne', 'star'
        ]);
    });

    it('rejects illegal combinations without registering anything', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        var illegal = [
            { combo: '', name: 'empty string' },
            { combo: null, name: 'null' },
            { combo: 'ctrl', name: 'modifier only' },
            { combo: 'shift', name: 'shift only' },
            { combo: 'ctrl+k+j', name: 'two non-modifier keys' },
            { combo: 'a+b', name: 'two bare non-modifier keys' },
            { combo: 'ctrl+', name: 'trailing separator' },
            { combo: 'ctrl + k', name: 'spaced segment' },
            { combo: 'g t', name: 'space sequence' },
            { combo: 42, name: 'non string' }
        ];

        illegal.forEach(function (caseItem) {
            var before = m.getCommands().length;
            try {
                m.registerCommands([{ id: 'bad-' + caseItem.name.replace(/\s/g, '-'), combo: caseItem.combo, callback: function () {} }]);
                throw new Error('expected rejection for ' + caseItem.name);
            } catch (error) {
                expect(error.code, 'error code for ' + caseItem.name).to.equal('invalid-combo');
            }
            expect(m.getCommands().length, 'nothing registered for ' + caseItem.name).to.equal(before);
        });
    });

    it('requires a function callback and a non-empty string id', function () {
        var handle = createArea();
        var m = createInstance(handle.area);

        expect(function () {
            m.registerCommands([{ id: 'no-cb', combo: 'ctrl+k' }]);
        }).to.throw();
        expect(function () {
            m.registerCommands([{ id: '', combo: 'ctrl+k', callback: function () {} }]);
        }).to.throw();
    });
});

describe('managed command dispatch', function () {
    it('fires through real keydown events and through trigger with the canonical combo', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        var save = sandbox.spy();
        var find = sandbox.spy();
        m.registerCommands([
            { id: 'save', combo: 'ctrl+s', callback: save },
            { id: 'find', combo: 'ctrl+k', callback: find }
        ]);

        fireKey(handle.area, 'keydown', { keyCode: 83, key: 's', mods: ['ctrl'] });

        expect(save.callCount).to.equal(1);
        expect(save.args[0][0]).to.be.an.instanceOf(window.Event);
        expect(save.args[0][1]).to.equal('ctrl+s');
        expect(find.callCount).to.equal(0);

        m.trigger('ctrl+k');
        expect(find.callCount).to.equal(1);
        expect(find.args[0][1]).to.equal('ctrl+k');

        // trigger with the same canonical spelling the panel displays
        m.trigger('Ctrl+K');
        expect(find.callCount).to.equal(1, 'trigger uses the exact registered direct-map key');
    });
});

/* ------------------------------------------------------------------ */
/* recording session: grouping rules                                   */
/* ------------------------------------------------------------------ */

describe('rebinding recording', function () {
    it('publishes Ctrl+K only after split release and coalesces key repeats', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        var set = commandSet();
        m.registerCommands(set.commands);

        var onCandidate = sandbox.spy();
        var onEnd = sandbox.spy();
        var session = m.startRebindSession('save', { onCandidate: onCandidate, onEnd: onEnd });

        expect(session.active).to.equal(true);
        expect(m.getRebindSession()).to.equal(session);

        // Ctrl goes down, K goes down with several OS repeats, K is released
        // first and Ctrl is released afterwards (split release).
        recordGroup(session, handle.area, {
            mods: ['ctrl'],
            main: { code: 75, key: 'k' },
            repeats: 2,
            release: 'main-first'
        });

        expect(onCandidate.callCount).to.equal(1, 'exactly one candidate for the repeated group');
        var candidate = onCandidate.firstCall.args[0];
        expect(candidate.combo).to.equal('ctrl+k');
        expect(candidate.label).to.equal('Ctrl + K');
        expect(candidate.version).to.equal(m.getCommandRegistryVersion());
        expect(candidate.conflict).to.not.equal(null);
        expect(candidate.conflict.id).to.equal('find');
        expect(session.candidate).to.equal(candidate);

        // queries are unchanged before confirmation
        expect(m.getBinding('save')).to.equal('ctrl+s');
        expect(m.getBinding('find')).to.equal('ctrl+k');

        // this instance's commands did not run while recording
        expect(set.callbacks.save.callCount).to.equal(0);
        expect(set.callbacks.find.callCount).to.equal(0);

        // releasing the modifier first and the main key last yields the same
        // normalized candidate and does not split anything
        recordGroup(session, handle.area, {
            mods: ['ctrl'],
            main: { code: 75, key: 'k' },
            release: 'mod-first'
        });
        expect(onCandidate.callCount).to.equal(2);
        expect(onCandidate.secondCall.args[0].combo).to.equal('ctrl+k');
    });

    it('does not form a candidate when only modifier keys are pressed', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        m.registerCommands([{ id: 'save', combo: 'ctrl+s', callback: function () {} }]);
        var onCandidate = sandbox.spy();
        var session = m.startRebindSession('save', { onCandidate: onCandidate });

        fireKey(handle.area, 'keydown', { keyCode: 17, key: 'ctrl' });
        fireKey(handle.area, 'keyup', { keyCode: 17, key: 'ctrl' });
        fireKey(handle.area, 'keydown', { keyCode: 16, key: 'shift' });
        fireKey(handle.area, 'keyup', { keyCode: 16, key: 'shift' });

        expect(session.candidate).to.equal(null);
        expect(onCandidate.callCount).to.equal(0);
        expect(session.active).to.equal(true);
    });

    it('discards a group where two non-modifier keys overlap', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        m.registerCommands([{ id: 'save', combo: 'ctrl+s', callback: function () {} }]);
        var onCandidate = sandbox.spy();
        var session = m.startRebindSession('save', { onCandidate: onCandidate });

        // Ctrl + K held, then J joins (two non-modifier keys overlapping)
        fireKey(handle.area, 'keydown', { keyCode: 17, key: 'ctrl', mods: ['ctrl'] });
        fireKey(handle.area, 'keydown', { keyCode: 75, key: 'k', mods: ['ctrl'] });
        fireKey(handle.area, 'keydown', { keyCode: 74, key: 'j', mods: ['ctrl'] });
        fireKey(handle.area, 'keyup', { keyCode: 75, key: 'k', mods: ['ctrl'] });
        fireKey(handle.area, 'keyup', { keyCode: 74, key: 'j', mods: ['ctrl'] });
        fireKey(handle.area, 'keyup', { keyCode: 17, key: 'ctrl' });

        expect(session.candidate).to.equal(null);
        expect(onCandidate.callCount).to.equal(0);

        // a clean group afterwards is still collected
        recordGroup(session, handle.area, { mods: ['ctrl'], main: { code: 79, key: 'o' } });
        expect(onCandidate.callCount).to.equal(1);
        expect(session.candidate.combo).to.equal('ctrl+o');
    });

    it('treats a bare Escape keydown as cancel and leaves bindings untouched', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        var save = sandbox.spy();
        m.registerCommands([{ id: 'save', combo: 'ctrl+s', callback: save }]);
        var onEnd = sandbox.spy();
        var session = m.startRebindSession('save', { onEnd: onEnd });

        fireKey(handle.area, 'keydown', { keyCode: 27, key: 'Escape' });

        expect(session.active).to.equal(false);
        expect(session.ended).to.equal(true);
        expect(onEnd.callCount).to.equal(1);
        expect(onEnd.firstCall.args[0]).to.equal('escape');
        expect(m.getRebindSession()).to.equal(null);
        expect(m.getBinding('save')).to.equal('ctrl+s');

        // the instance is fully live again after cancellation
        fireKey(handle.area, 'keydown', { keyCode: 83, key: 's', mods: ['ctrl'] });
        expect(save.callCount).to.equal(1);
    });

    it('cancel() exits cleanly without applying the displayed candidate', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        var set = commandSet();
        m.registerCommands(set.commands);
        var onCommit = sandbox.spy();
        var onEnd = sandbox.spy();
        var session = m.startRebindSession('save', { onCommit: onCommit, onEnd: onEnd });

        recordGroup(session, handle.area, { mods: ['ctrl'], main: { code: 75, key: 'k' } });
        expect(session.candidate.conflict.id).to.equal('find');

        var result = session.cancel();
        expect(result.ok).to.equal(true);
        expect(result.reason).to.equal('cancel');
        expect(session.active).to.equal(false);
        expect(onCommit.callCount).to.equal(0);
        expect(onEnd.firstCall.args[0]).to.equal('cancel');

        expect(m.getBinding('save')).to.equal('ctrl+s');
        expect(m.getBinding('find')).to.equal('ctrl+k');

        fireKey(handle.area, 'keydown', { keyCode: 83, key: 's', mods: ['ctrl'] });
        expect(set.callbacks.save.callCount).to.equal(1);
    });
});

/* ------------------------------------------------------------------ */
/* confirmation: conflict / swap / free replace                        */
/* ------------------------------------------------------------------ */

describe('confirmation and exchange', function () {
    it('ordinary confirm on an occupied combo only reports the conflict', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        var set = commandSet();
        m.registerCommands(set.commands);
        var onCommit = sandbox.spy();
        var session = m.startRebindSession('save', { onCommit: onCommit });

        recordGroup(session, handle.area, { mods: ['ctrl'], main: { code: 75, key: 'k' } });

        var result = session.confirm();
        expect(result.ok).to.equal(false);
        expect(result.reason).to.equal('conflict');
        expect(result.conflict.id).to.equal('find');

        // no mutation, no notification, session stays open for a swap choice
        expect(onCommit.callCount).to.equal(0);
        expect(session.active).to.equal(true);
        expect(m.getBinding('save')).to.equal('ctrl+s');
        expect(m.getBinding('find')).to.equal('ctrl+k');
        expect(set.callbacks.save.callCount).to.equal(0);
        expect(set.callbacks.find.callCount).to.equal(0);
    });

    it('explicit swap exchanges both combos at once; callbacks follow ids and notification sees both mappings', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        var set = commandSet();
        m.registerCommands(set.commands);

        var notifications = [];
        var commitSpy = sandbox.spy(function (result) {
            notifications.push(result);

            // recording is already finished when the notification runs
            expect(session.active).to.equal(false);
            expect(m.getRebindSession()).to.equal(null);

            // queries inside the notification see both new mappings
            expect(m.getBinding('save')).to.equal('ctrl+k');
            expect(m.getBinding('find')).to.equal('ctrl+s');
            expect(result.mappings.save).to.equal('ctrl+k');
            expect(result.mappings.find).to.equal('ctrl+s');

            // trigger inside the notification sees the new mapping too and the
            // callbacks still follow their original ids
            m.trigger('ctrl+k'); // now save's combo -> save callback
            m.trigger('ctrl+s'); // now find's combo -> find callback
        });

        var session = m.startRebindSession('save', { onCommit: commitSpy });
        recordGroup(session, handle.area, { mods: ['ctrl'], main: { code: 75, key: 'k' } });

        var conflictResult = session.confirm();
        expect(conflictResult.ok).to.equal(false);
        expect(conflictResult.reason).to.equal('conflict');

        var swapResult = session.confirm({ swap: true });
        expect(swapResult.ok).to.equal(true);
        expect(swapResult.swap).to.not.equal(null);
        expect(swapResult.swap.combos).to.deep.equal({ save: 'ctrl+k', find: 'ctrl+s' });

        // exactly one success notification for the one successful commit
        expect(commitSpy.callCount).to.equal(1);
        expect(notifications[0].id).to.equal('save');

        // the triggers inside the notification already invoked callbacks in id order
        expect(set.order).to.deep.equal(['save', 'find']);
        expect(set.callbacks.save.callCount).to.equal(1);
        expect(set.callbacks.find.callCount).to.equal(1);

        // real key events after the commit follow the exchanged mapping
        fireKey(handle.area, 'keydown', { keyCode: 75, key: 'k', mods: ['ctrl'] });
        fireKey(handle.area, 'keydown', { keyCode: 83, key: 's', mods: ['ctrl'] });

        expect(set.order).to.deep.equal(['save', 'find', 'save', 'find']);
        expect(set.callbacks.save.callCount).to.equal(2);
        expect(set.callbacks.find.callCount).to.equal(2);
    });

    it('confirming a free candidate replaces the binding and removes the old engine binding', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        var save = sandbox.spy();
        m.registerCommands([{ id: 'save', combo: 'ctrl+s', callback: save }]);
        var commitSpy = sandbox.spy();
        var session = m.startRebindSession('save', { onCommit: commitSpy });

        recordGroup(session, handle.area, { mods: ['ctrl'], main: { code: 74, key: 'j' } });
        expect(session.candidate.conflict).to.equal(null);

        var result = session.confirm();
        expect(result.ok).to.equal(true);
        expect(result.combo).to.equal('ctrl+j');
        expect(commitSpy.callCount).to.equal(1);
        expect(m.getBinding('save')).to.equal('ctrl+j');

        // old combo no longer dispatches through real events or trigger
        fireKey(handle.area, 'keydown', { keyCode: 83, key: 's', mods: ['ctrl'] });
        m.trigger('ctrl+s');
        expect(save.callCount).to.equal(0);

        // new combo works through the real event entry
        fireKey(handle.area, 'keydown', { keyCode: 74, key: 'j', mods: ['ctrl'] });
        expect(save.callCount).to.equal(1);
        expect(save.args[0][1]).to.equal('ctrl+j');
    });
});

/* ------------------------------------------------------------------ */
/* stale confirmation                                                  */
/* ------------------------------------------------------------------ */

describe('stale confirmation', function () {
    it('failed setting operations keep the candidate token valid; successful updates invalidate it and refresh conflict info', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        var set = commandSet();
        m.registerCommands(set.commands);

        var session = m.startRebindSession('save', {});
        recordGroup(session, handle.area, { mods: ['ctrl'], main: { code: 75, key: 'k' } });
        var publishedVersion = session.candidate.version;

        // failed updates must not count as registry updates
        expect(function () {
            m.setCommandBinding('find', 'ctrl');
        }).to.throw(/exactly one non-modifier/);
        expect(function () {
            m.setCommandBinding('find', 'ctrl+s');
        }).to.throw(/already owned by command "save"/);
        expect(m.getCommandRegistryVersion()).to.equal(publishedVersion);

        // the old confirmation is still accepted as a plain conflict report
        var stillFresh = session.confirm();
        expect(stillFresh.ok).to.equal(false);
        expect(stillFresh.reason).to.equal('conflict');
        expect(stillFresh.conflict.id).to.equal('find');
        expect(session.active).to.equal(true);

        // another setting operation updates the registry (move away then back)
        var away = m.setCommandBinding('find', 'f2');
        expect(away.ok).to.equal(true);
        expect(m.getCommandRegistryVersion()).to.be.greaterThan(publishedVersion);
        var back = m.setCommandBinding('find', 'ctrl+k');
        expect(back.combo).to.equal('ctrl+k');

        var stale = session.confirm();
        expect(stale.ok).to.equal(false);
        expect(stale.reason).to.equal('stale');
        expect(stale.stale).to.equal(true);

        // conflict information was refreshed against the live registry
        expect(stale.conflict.id).to.equal('find');
        expect(session.candidate.conflict.id).to.equal('find');

        // the stale confirmation never mutated anything
        expect(m.getBinding('save')).to.equal('ctrl+s');
        expect(m.getBinding('find')).to.equal('ctrl+k');

        // the user restarts the session and can complete the exchange
        session.cancel();
        var nextSession = m.startRebindSession('save', {});
        recordGroup(nextSession, handle.area, { mods: ['ctrl'], main: { code: 75, key: 'k' } });
        var swapped = nextSession.confirm({ swap: true });
        expect(swapped.ok).to.equal(true);
        expect(m.getBinding('save')).to.equal('ctrl+k');
        expect(m.getBinding('find')).to.equal('ctrl+s');
    });

    it('refreshes the conflict to null when the occupant moved away after the candidate was published', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        var set = commandSet();
        m.registerCommands(set.commands);

        var session = m.startRebindSession('save', {});
        recordGroup(session, handle.area, { mods: ['ctrl'], main: { code: 75, key: 'k' } });
        expect(session.candidate.conflict.id).to.equal('find');

        m.setCommandBinding('find', 'f2');

        var stale = session.confirm();
        expect(stale.reason).to.equal('stale');
        expect(stale.conflict).to.equal(null);
        expect(session.candidate.conflict).to.equal(null);

        session.cancel();
        expect(m.getBinding('find')).to.equal('f2');
        expect(m.getBinding('save')).to.equal('ctrl+s');
    });
});

/* ------------------------------------------------------------------ */
/* composition (IME)                                                   */
/* ------------------------------------------------------------------ */

describe('composition input', function () {
    it('discards the group at compositionstart and collects nothing until composition ends', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        m.registerCommands([{ id: 'save', combo: 'ctrl+s', callback: function () {} }]);
        var onCandidate = sandbox.spy();
        var session = m.startRebindSession('save', { onCandidate: onCandidate });

        // a group is half-collected when composition starts
        fireKey(handle.area, 'keydown', { keyCode: 17, key: 'ctrl' });
        fireKey(handle.area, 'keydown', { keyCode: 75, key: 'k', mods: ['ctrl'] });
        handle.area.dispatchEvent(new window.CompositionEvent('compositionstart', { bubbles: true }));

        // the leftover key ups of the discarded group must not publish
        fireKey(handle.area, 'keyup', { keyCode: 75, key: 'k', mods: ['ctrl'] });
        fireKey(handle.area, 'keyup', { keyCode: 17, key: 'ctrl' });
        expect(onCandidate.callCount).to.equal(0);

        // keys arriving while composition is active (isComposing) are ignored
        fireKey(handle.area, 'keydown', { keyCode: 65, key: 'a', composing: true });
        fireKey(handle.area, 'keyup', { keyCode: 65, key: 'a', composing: true });
        expect(onCandidate.callCount).to.equal(0);

        handle.area.dispatchEvent(new window.CompositionEvent('compositionend', { bubbles: true }));

        // after composition ends a normal group is collected
        recordGroup(session, handle.area, { mods: ['ctrl'], main: { code: 75, key: 'k' } });
        expect(onCandidate.callCount).to.equal(1);
        expect(session.candidate.combo).to.equal('ctrl+k');
    });
});

/* ------------------------------------------------------------------ */
/* focus / blur / reset lifecycle                                      */
/* ------------------------------------------------------------------ */

describe('session lifecycle boundaries', function () {
    it('does not cancel when focus moves between buttons inside the area, but cancels when focus leaves', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        m.registerCommands([{ id: 'save', combo: 'ctrl+s', callback: function () {} }]);
        var onEnd = sandbox.spy();
        var session = m.startRebindSession('save', { onEnd: onEnd });

        var innerFocusOut = new window.FocusEvent('focusout', {
            bubbles: true,
            relatedTarget: handle.innerButton
        });
        handle.area.dispatchEvent(innerFocusOut);
        expect(session.active).to.equal(true, 'moving to an inner button must not cancel');
        expect(onEnd.callCount).to.equal(0);

        var outsideFocusOut = new window.FocusEvent('focusout', {
            bubbles: true,
            relatedTarget: handle.outsideInput
        });
        handle.area.dispatchEvent(outsideFocusOut);
        expect(session.active).to.equal(false);
        expect(onEnd.callCount).to.equal(1);
        expect(onEnd.firstCall.args[0]).to.equal('focus-out');
        expect(m.getRebindSession()).to.equal(null);
    });

    it('ends the session on window blur', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        m.registerCommands([{ id: 'save', combo: 'ctrl+s', callback: function () {} }]);
        var onEnd = sandbox.spy();
        var session = m.startRebindSession('save', { onEnd: onEnd });

        window.dispatchEvent(new window.Event('blur'));

        expect(session.active).to.equal(false);
        expect(onEnd.firstCall.args[0]).to.equal('window-blur');
    });

    it('ends the session when the instance is reset', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        m.registerCommands([{ id: 'save', combo: 'ctrl+s', callback: function () {} }]);
        var onEnd = sandbox.spy();
        var session = m.startRebindSession('save', { onEnd: onEnd });

        m.reset();

        expect(session.active).to.equal(false);
        expect(session.ended).to.equal(true);
        expect(onEnd.firstCall.args[0]).to.equal('reset');
        expect(m.getRebindSession()).to.equal(null);
    });
});

/* ------------------------------------------------------------------ */
/* multiple independent instances                                      */
/* ------------------------------------------------------------------ */

describe('multiple editor instances', function () {
    it('suspends only the instance owning the session; the other editor keeps working', function () {
        var handle1 = createArea();
        var handle2 = createArea();
        var m1 = createInstance(handle1.area);
        var m2 = createInstance(handle2.area);

        var spy1 = sandbox.spy();
        var spy2 = sandbox.spy();
        m1.registerCommands([{ id: 'editor1-cmd', combo: 'ctrl+k', callback: spy1 }]);
        m2.registerCommands([{ id: 'editor2-cmd', combo: 'ctrl+k', callback: spy2 }]);

        var session = m1.startRebindSession('editor1-cmd', {});

        // the independent editor's real event entry keeps firing its own
        // command even though the other instance is in a session
        recordGroup(session, handle2.area, { mods: ['ctrl'], main: { code: 75, key: 'k' } });
        expect(spy2.callCount).to.equal(1);
        m2.trigger('ctrl+k');
        expect(spy2.callCount).to.equal(2);

        // the session owner's own keyboard command is suppressed while the
        // session records the same physical group (the candidate is the
        // command's current combo, i.e. occupied by the target id itself)
        recordGroup(session, handle1.area, { mods: ['ctrl'], main: { code: 75, key: 'k' } });
        expect(spy1.callCount).to.equal(0);
        m1.trigger('ctrl+k');
        expect(spy1.callCount).to.equal(0);
        expect(session.candidate.combo).to.equal('ctrl+k');
        expect(session.candidate.conflict.id).to.equal('editor1-cmd');

        session.cancel();

        // the owner instance works again once the session ends
        fireKey(handle1.area, 'keydown', { keyCode: 75, key: 'k', mods: ['ctrl'] });
        expect(spy1.callCount).to.equal(1);

        // and the second instance was never affected
        expect(spy2.callCount).to.equal(2);
    });
});

/* ------------------------------------------------------------------ */
/* pause plugin + legacy bind/unbind/trigger/sequences                 */
/* ------------------------------------------------------------------ */

describe('coexistence with the pause plugin and legacy bindings', function () {
    it('restores the pre-session paused state and keeps legacy APIs working', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        var save = sandbox.spy();
        m.registerCommands([{ id: 'save', combo: 'ctrl+s', callback: save }]);

        // pause via the bundled pause plugin before opening a session
        m.pause();
        expect(m.paused).to.equal(true);
        fireKey(handle.area, 'keydown', { keyCode: 83, key: 's', mods: ['ctrl'] });
        expect(save.callCount).to.equal(0, 'pause plugin still suppresses managed commands');

        var onEnd = sandbox.spy();
        var session = m.startRebindSession('save', { onEnd: onEnd });
        expect(m.paused).to.equal(true);
        recordGroup(session, handle.area, { mods: ['ctrl'], main: { code: 74, key: 'j' } });
        session.cancel();

        // the pause state from before the session is restored exactly
        expect(m.paused).to.equal(true);
        expect(onEnd.firstCall.args[0]).to.equal('cancel');
        fireKey(handle.area, 'keydown', { keyCode: 83, key: 's', mods: ['ctrl'] });
        expect(save.callCount).to.equal(0, 'still paused after session restore');

        m.unpause();
        expect(m.paused).to.equal(false);
        fireKey(handle.area, 'keydown', { keyCode: 83, key: 's', mods: ['ctrl'] });
        expect(save.callCount).to.equal(1, 'commands work after unpause');

        // legacy single bind / unbind / trigger
        var legacyX = sandbox.spy();
        m.bind('x', legacyX);
        KeyEvent.simulate('X'.charCodeAt(0), 88, [], handle.area);
        expect(legacyX.callCount).to.equal(1);
        m.unbind('x');
        KeyEvent.simulate('X'.charCodeAt(0), 88, [], handle.area);
        expect(legacyX.callCount).to.equal(1, 'legacy unbind still works');

        var legacyY = sandbox.spy();
        m.bind('y', legacyY);
        m.trigger('y');
        expect(legacyY.callCount).to.equal(1, 'legacy trigger still works');

        // multi-step sequence still works
        var seqSpy = sandbox.spy();
        m.bind('g t', seqSpy);
        KeyEvent.simulate('G'.charCodeAt(0), 71, [], handle.area);
        expect(seqSpy.callCount).to.equal(0);
        KeyEvent.simulate('T'.charCodeAt(0), 84, [], handle.area);
        expect(seqSpy.callCount).to.equal(1, 'legacy multi-step sequence still fires');
    });

    it('a commit clears pending legacy sequence progress without dropping legacy bindings', function () {
        var clock = sandbox.useFakeTimers();
        var handle = createArea();
        var m = createInstance(handle.area);
        var save = sandbox.spy();
        m.registerCommands([{ id: 'save', combo: 'ctrl+s', callback: save }]);

        var seqSpy = sandbox.spy();
        m.bind('g t', seqSpy);

        // type the first key of the legacy sequence and let part of its timer run
        KeyEvent.simulate('G'.charCodeAt(0), 71, [], handle.area);
        clock.tick(500);
        expect(seqSpy.callCount).to.equal(0);

        // rebind save to a free combo and commit; the commit must clear the
        // waiting sequence progress (and its reset timer) via targeted cleanup
        var session = m.startRebindSession('save', {});
        recordGroup(session, handle.area, { mods: ['ctrl'], main: { code: 75, key: 'k' } });
        var result = session.confirm();
        expect(result.ok).to.equal(true);
        expect(m.getBinding('save')).to.equal('ctrl+k');

        // the pending sequence timer must not be able to mutate the next round
        clock.tick(5000);

        // the old managed combo is gone
        fireKey(handle.area, 'keydown', { keyCode: 83, key: 's', mods: ['ctrl'] });
        m.trigger('ctrl+s');
        expect(save.callCount).to.equal(0);

        // a lone trailing "t" from the old partial sequence must not fire it
        KeyEvent.simulate('T'.charCodeAt(0), 84, [], handle.area);
        expect(seqSpy.callCount).to.equal(0, 'stale sequence progress was cleared');

        // typing the whole legacy sequence fresh still triggers it, proving the
        // legacy binding was preserved rather than reset() away
        KeyEvent.simulate('G'.charCodeAt(0), 71, [], handle.area);
        KeyEvent.simulate('T'.charCodeAt(0), 84, [], handle.area);
        expect(seqSpy.callCount).to.equal(1, 'fresh legacy sequence still triggers');

        // the new managed mapping works through real events
        fireKey(handle.area, 'keydown', { keyCode: 75, key: 'k', mods: ['ctrl'] });
        expect(save.callCount).to.equal(1);

        clock.restore();
    });
});

/* ------------------------------------------------------------------ */
/* race safety and re-recording from the commit notification           */
/* ------------------------------------------------------------------ */

describe('session race safety', function () {
    it('leftover keyup events after cancel cannot publish or affect the next session', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        m.registerCommands([{ id: 'save', combo: 'ctrl+s', callback: function () {} }]);
        var onCandidate = sandbox.spy();

        var first = m.startRebindSession('save', { onCandidate: onCandidate });
        fireKey(handle.area, 'keydown', { keyCode: 17, key: 'ctrl' });
        fireKey(handle.area, 'keydown', { keyCode: 75, key: 'k', mods: ['ctrl'] });
        first.cancel();

        // stale keyups for the abandoned group arrive after teardown
        fireKey(handle.area, 'keyup', { keyCode: 75, key: 'k', mods: ['ctrl'] });
        fireKey(handle.area, 'keyup', { keyCode: 17, key: 'ctrl' });

        expect(first.candidate).to.equal(null);
        expect(onCandidate.callCount).to.equal(0);

        var second = m.startRebindSession('save', { onCandidate: onCandidate });
        recordGroup(second, handle.area, { mods: ['ctrl'], main: { code: 74, key: 'j' } });
        expect(onCandidate.callCount).to.equal(1);
        expect(second.candidate.combo).to.equal('ctrl+j');
        var result = second.confirm();
        expect(result.ok).to.equal(true);
        expect(m.getBinding('save')).to.equal('ctrl+j');
    });

    it('restarting recording immediately inside the commit notification is reliable and orders callbacks correctly', function () {
        var handle = createArea();
        var m = createInstance(handle.area);
        var set = commandSet();
        m.registerCommands(set.commands);

        var commitLog = [];
        var endSpy = sandbox.spy();
        var session2 = null;

        var commitSpy = sandbox.spy(function (result) {
            commitLog.push(result.id + '->' + result.combo + (result.swap ? '/swap:' + result.swap.b : ''));

            expect(m.getBinding(result.id)).to.equal(result.combo);

            if (result.swap && result.swap.b === 'find') {
                // first commit: save exchanges with find (save -> ctrl+k)
                expect(m.getBinding('find')).to.equal('ctrl+s');
                m.trigger('ctrl+k'); // save callback
                m.trigger('ctrl+s'); // find callback

                // immediately start another recording session from the notification
                session2 = m.startRebindSession('save', { onCommit: commitSpy, onEnd: endSpy });
                expect(session2.active).to.equal(true);
            } else if (result.swap && result.swap.b === 'open') {
                // second commit: save exchanges with open (save currently ctrl+k)
                expect(m.getBinding('open')).to.equal('ctrl+k');
                m.trigger('ctrl+o'); // save callback
                m.trigger('ctrl+k'); // open callback
            }
        });

        var session1 = m.startRebindSession('save', { onCommit: commitSpy, onEnd: endSpy });

        // first recording: Ctrl+K is occupied by find -> swap
        recordGroup(session1, handle.area, { mods: ['ctrl'], main: { code: 75, key: 'k' }, repeats: 1 });
        var firstCommit = session1.confirm({ swap: true });
        expect(firstCommit.ok).to.equal(true);

        // the re-entrant session was created synchronously in the notification
        expect(commitSpy.callCount).to.equal(1);
        expect(session2).to.not.equal(null);
        expect(session2.active).to.equal(true);
        expect(m.getRebindSession()).to.equal(session2);

        // second recording: Ctrl+O is occupied by open -> swap again
        recordGroup(session2, handle.area, { mods: ['ctrl'], main: { code: 79, key: 'o' } });
        var secondCommit = session2.confirm({ swap: true });
        expect(secondCommit.ok).to.equal(true);

        expect(commitSpy.callCount).to.equal(2, 'one notification per successful commit');
        expect(commitLog).to.deep.equal([
            'save->ctrl+k/swap:find',
            'save->ctrl+o/swap:open'
        ]);

        // exact command invocation order from the in-notification triggers
        expect(set.order).to.deep.equal(['save', 'find', 'save', 'open']);
        expect(set.callbacks.save.callCount).to.equal(2);
        expect(set.callbacks.find.callCount).to.equal(1);
        expect(set.callbacks.open.callCount).to.equal(1);

        // final mapping state
        expect(m.getBinding('save')).to.equal('ctrl+o');
        expect(m.getBinding('find')).to.equal('ctrl+s');
        expect(m.getBinding('open')).to.equal('ctrl+k');

        // real events after both commits append in the expected id order
        fireKey(handle.area, 'keydown', { keyCode: 79, key: 'o', mods: ['ctrl'] }); // ctrl+o -> save
        fireKey(handle.area, 'keydown', { keyCode: 83, key: 's', mods: ['ctrl'] }); // ctrl+s -> find
        fireKey(handle.area, 'keydown', { keyCode: 75, key: 'k', mods: ['ctrl'] }); // ctrl+k -> open

        expect(set.order).to.deep.equal([
            'save', 'find', 'save', 'open',
            'save', 'find', 'open'
        ]);
        expect(set.callbacks.save.callCount).to.equal(3);
        expect(set.callbacks.find.callCount).to.equal(2);
        expect(set.callbacks.open.callCount).to.equal(2);
    });
});

/* ------------------------------------------------------------------ */
/* the shipped example page                                            */
/* ------------------------------------------------------------------ */

describe('examples/rebinding.html', function () {
    var html;
    before(function () {
        html = fs.readFileSync(path.join(__dirname, '..', 'examples', 'rebinding.html'), 'utf8');
    });

    it('exists and wires the core, pause plugin and the required UI regions', function () {
        expect(html).to.contain('<title>');
        expect(html).to.contain('../mousetrap.js');
        expect(html).to.contain('../plugins/pause/mousetrap-pause.js');

        // two independent editor areas
        expect(html).to.match(/id="editor1"/);
        expect(html).to.match(/id="editor2"/);

        // the rebinding panel with candidate / conflict / actions
        expect(html).to.match(/id="rebind-panel"/);
        expect(html).to.match(/id="candidate-display"/);
        expect(html).to.match(/id="conflict-line"/);
        expect(html).to.match(/id="btn-confirm"/);
        expect(html).to.match(/id="btn-swap"/);
        expect(html).to.match(/id="btn-cancel"/);

        // focus-outside observation target and pause controls
        expect(html).to.match(/id="outside-focus"/);
        expect(html).to.match(/id="pause1"/);
        expect(html).to.match(/id="pause2"/);

        // no remote runtime dependencies
        expect(html).to.not.match(/src="https?:\/\//);
        expect(html).to.not.match(/href="https?:\/\//);
    });
});
