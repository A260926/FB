/* global describe, it, expect, beforeEach, afterEach, jest, setTimeout,
          setImmediate, jQuery, $, wcwidth */
/**@license
 * Tests for the read() session lifecycle.
 *
 * Every read() is a session bound to a single interpreter stack frame with
 * its own AbortSignal, deferred and callbacks. The tests drive real
 * terminal.read()/terminal.exec(), keyboard input and the public
 * push()/pop() API and assert promise results, callback invocation counts,
 * the active prompt, mask, history toggle and interpreter stack depth.
 */
(function setup_jsdom() {
    var style_descriptor = Object.getOwnPropertyDescriptor(
        window.HTMLElement.prototype, 'style'
    );
    Object.defineProperties(window.HTMLElement.prototype, {
        offsetLeft: {
            get: function() {
                return parseFloat(window.getComputedStyle(this).marginLeft) || 0;
            }
        },
        offsetTop: {
            get: function() {
                return parseFloat(window.getComputedStyle(this).marginTop) || 0;
            }
        },
        offsetHeight: {
            get: function() {
                return parseFloat(window.getComputedStyle(this).height) || 0;
            }
        },
        offsetWidth: {
            get: function() {
                return parseFloat(window.getComputedStyle(this).width) || 0;
            }
        },
        style: {
            get: function getter() {
                if (this.__style) {
                    return this.__style;
                }
                var node = this;
                var attr = {};
                function set_style_attr() {
                    var str = Object.keys(attr).map(function(key) {
                        return key + ': ' + attr[key];
                    }).join(';') + ';';
                    node.setAttribute('style', str);
                }
                return this.__style = new Proxy(style_descriptor.get.call(this), {
                    get: function(target, name) {
                        if (name === 'setProperty') {
                            return function(name, value) {
                                attr[name] = target[name] = value;
                                set_style_attr();
                            };
                        } else if (target[name]) {
                            return target[name];
                        }
                    },
                    set: function(target, name, value) {
                        if (!value) {
                            delete target[name];
                            delete attr[name];
                        } else {
                            attr[name] = target[name] = value;
                        }
                        set_style_attr();
                        return true;
                    }
                });
            }
        }
    });
})();

window.Element.prototype.getBoundingClientRect = function() {
    var self = $(this);
    return { width: self.width(), height: self.height() };
};
window.Element.prototype.getClientRects = function() {
    var self = $(this);
    return [{ width: self.offsetWidth, height: self.offsetHeight }];
};

function MemoryStorage() {}
MemoryStorage.prototype.getItem = function(name) {
    return this[name];
};
MemoryStorage.prototype.setItem = function(name, value) {
    this[name] = value;
};
MemoryStorage.prototype.removeItem = function(name) {
    delete this[name];
};
var memory_storage = new MemoryStorage();
Object.defineProperty(window, 'localStorage', { value: memory_storage });
Object.defineProperty(global, 'localStorage', { value: memory_storage });
window.alert = global.alert = function() {};

global.location = global.window.location;
global.document = window.document;
global.jQuery = global.$ = require('jquery');
global.wcwidth = require('wcwidth');

window.Image = class Image {};
global.OffscreenCanvas = function(width, height) {
    return {
        width: width,
        height: height,
        getContext: function() { return {}; },
        convertToBlob: function() { return Promise.resolve('<BLOB>'); }
    };
};
window.HTMLCanvasElement.prototype.getContext = function() { return {}; };
window.HTMLCanvasElement.prototype.toBlob = function(fn) { fn('<BLOB>'); };
global.URL = window.URL = {
    createObjectURL: function() { return 'data:image/jpg,'; },
    revokeObjectURL: function() {}
};

require('../js/jquery.terminal-src')(global.$);

jest.setTimeout(20000);

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------
function delay(ms) {
    return new Promise(function(resolve) {
        if (!ms && typeof setImmediate !== 'undefined') {
            setImmediate(resolve);
        } else {
            setTimeout(resolve, ms === undefined ? 10 : ms);
        }
    });
}
function settle() {
    // a couple of macrotasks so push/pop ready queues and promise chains run
    return delay(10);
}
function keydown_event(ctrl, alt, shift, which, key) {
    var e = $.Event('keydown');
    e.ctrlKey = !!ctrl;
    e.altKey = !!alt;
    e.shiftKey = !!shift;
    if (typeof which === 'string') {
        key = which;
        which = key.toUpperCase().charCodeAt(0);
    }
    e.key = key;
    e.which = e.keyCode = which;
    return e;
}
function enter(term, text) {
    term.insert(text).focus();
    var doc = $(document.documentElement || window);
    doc.trigger(keydown_event(false, false, false, 13, 'enter'));
    doc.trigger($.Event('keyup'));
}
function ctrl_d() {
    var doc = $(document.documentElement || window);
    doc.trigger(keydown_event(true, false, false, 'd'));
    doc.trigger($.Event('keyup'));
}
function settled(promise) {
    return promise.then(
        function(value) { return { state: 'fulfilled', value: value }; },
        function(reason) { return { state: 'rejected', reason: reason }; }
    );
}
async function is_pending(promise) {
    var pending = true;
    await Promise.race([
        promise.then(function() { pending = false; }, function() { pending = false; }),
        delay(10)
    ]);
    return pending;
}
function create_terminal(interpreter, options) {
    return $('<div/>').terminal(
        interpreter || {},
        $.extend({ greetings: false }, options || {})
    );
}
function calls(spy) {
    return spy.mock.calls.length;
}

describe('read() lifecycle sessions', function() {
    var term;
    afterEach(function() {
        if (term) {
            try {
                term.destroy();
            } catch (e) {
                // terminal already destroyed inside the test
            }
            term = null;
        }
    });

    it('resolves one read with the value and restores the base frame', async function() {
        term = create_terminal({}, { history: true });
        var success = jest.fn();
        var cancel = jest.fn();
        var promise = term.read('name: ', success, cancel);
        await settle();

        expect(term.get_prompt()).toEqual('name: ');
        expect(term.level()).toEqual(2);
        expect(term.history().enabled()).toEqual(false);
        expect(term.export_view().interpreters.top().name).toEqual('read');

        enter(term, 'alice');
        var result = await settled(promise);
        await settle();

        expect(result).toEqual({ state: 'fulfilled', value: 'alice' });
        expect(calls(success)).toEqual(1);
        expect(success.mock.calls[0][0]).toEqual('alice');
        expect(calls(cancel)).toEqual(0);
        expect(term.level()).toEqual(1);
        expect(term.get_prompt()).toEqual('> ');
        expect(term.history().enabled()).toEqual(true);
    });

    it('fulfills an empty string submission instead of cancelling', async function() {
        term = create_terminal();
        var success = jest.fn();
        var promise = term.read('in: ', success);
        await settle();

        enter(term, '');
        var result = await settled(promise);

        expect(result.state).toEqual('fulfilled');
        expect(result.value).toEqual('');
        expect(calls(success)).toEqual(1);
        expect(success.mock.calls[0][0]).toEqual('');
        expect(term.level()).toEqual(1);
    });

    it('cancels with AbortError on CTRL+D exactly once', async function() {
        term = create_terminal();
        var success = jest.fn();
        var cancel = jest.fn();
        var promise = term.read('in: ', success, cancel);
        await settle();

        ctrl_d();
        var result = await settled(promise);
        await settle();

        expect(result.state).toEqual('rejected');
        expect(result.reason.name).toEqual('AbortError');
        expect(calls(success)).toEqual(0);
        expect(calls(cancel)).toEqual(1);
        expect(term.level()).toEqual(1);
        expect(term.get_prompt()).toEqual('> ');
    });

    it('keeps the prompt of a second read() started inside success()', async function() {
        term = create_terminal();
        var success2 = jest.fn();
        var cancel2 = jest.fn();
        var promise1 = term.read('a: ', function(value) {
            term.read('b: ', success2, cancel2);
        });
        await settle();
        expect(term.get_prompt()).toEqual('a: ');
        expect(term.level()).toEqual(2);

        enter(term, 'first');
        await settle();
        // the old frame is gone and the new session owns the input
        expect(term.get_prompt()).toEqual('b: ');
        expect(term.level()).toEqual(2);
        expect(await settled(promise1)).toEqual({
            state: 'fulfilled',
            value: 'first'
        });

        enter(term, 'second');
        await settle();
        expect(calls(success2)).toEqual(1);
        expect(success2.mock.calls[0][0]).toEqual('second');
        expect(calls(cancel2)).toEqual(0);
        expect(term.level()).toEqual(1);
        expect(term.get_prompt()).toEqual('> ');
    });

    it('cancels only the lower stacked read and keeps the upper one working',
       async function() {
        term = create_terminal();
        var ac1 = new AbortController();
        var ac2 = new AbortController();
        var s1 = jest.fn();
        var c1 = jest.fn();
        var s2 = jest.fn();
        var c2 = jest.fn();
        var p1 = term.read('a: ', {
            signal: ac1.signal, success: s1, cancel: c1
        });
        var p2 = term.read('b: ', {
            signal: ac2.signal, success: s2, cancel: c2
        });
        await settle();
        expect(term.level()).toEqual(3);
        expect(term.get_prompt()).toEqual('b: ');

        var reason = new Error('lower frame cancelled');
        ac1.abort(reason);
        var r1 = await settled(p1);
        await settle();

        expect(r1.state).toEqual('rejected');
        expect(r1.reason).toBe(reason);
        expect(calls(c1)).toEqual(1);
        expect(calls(s1)).toEqual(0);
        // upper read is untouched and still receives input
        expect(term.level()).toEqual(2);
        expect(term.get_prompt()).toEqual('b: ');
        expect(calls(c2)).toEqual(0);
        expect(await is_pending(p2)).toEqual(true);

        enter(term, 'answer-b');
        var r2 = await settled(p2);
        await settle();
        expect(r2).toEqual({ state: 'fulfilled', value: 'answer-b' });
        expect(calls(s2)).toEqual(1);
        expect(calls(c2)).toEqual(0);
        expect(term.level()).toEqual(1);
        expect(term.get_prompt()).toEqual('> ');
    });

    it('cancels only the upper stacked read and returns to the lower one',
       async function() {
        term = create_terminal();
        var ac1 = new AbortController();
        var ac2 = new AbortController();
        var c1 = jest.fn();
        var s2 = jest.fn();
        var c2 = jest.fn();
        var p1 = term.read('a: ', { signal: ac1.signal, cancel: c1 });
        var p2 = term.read('b: ', {
            signal: ac2.signal, success: s2, cancel: c2
        });
        await settle();
        expect(term.get_prompt()).toEqual('b: ');

        ac2.abort(new Error('upper frame cancelled'));
        var r2 = await settled(p2);
        await settle();

        expect(r2.reason.message).toEqual('upper frame cancelled');
        expect(calls(c2)).toEqual(1);
        expect(calls(s2)).toEqual(0);
        // the lower read survives and becomes the active prompt again
        expect(calls(c1)).toEqual(0);
        expect(await is_pending(p1)).toEqual(true);
        expect(term.level()).toEqual(2);
        expect(term.get_prompt()).toEqual('a: ');

        enter(term, 'answer-a');
        expect(await settled(p1)).toEqual({
            state: 'fulfilled',
            value: 'answer-a'
        });
        expect(term.level()).toEqual(1);
    });

    it('never re-runs callbacks or pops other frames when a finished signal aborts',
       async function() {
        term = create_terminal();
        var ac1 = new AbortController();
        var ac2 = new AbortController();
        var c1 = jest.fn();
        var s2 = jest.fn();
        var p1 = term.read('a: ', { signal: ac1.signal, cancel: c1 });
        var p2 = term.read('b: ', { signal: ac2.signal, success: s2 });
        await settle();

        ac1.abort(new Error('one'));
        await settled(p1);
        await settle();
        enter(term, 'done');
        await settled(p2);
        await settle();
        expect(calls(c1)).toEqual(1);
        expect(calls(s2)).toEqual(1);
        expect(term.level()).toEqual(1);

        // signals abort again after their sessions have ended
        ac1.abort(new Error('two'));
        ac2.abort(new Error('three'));
        await settle();

        expect(calls(c1)).toEqual(1);
        expect(calls(s2)).toEqual(1);
        expect(term.level()).toEqual(1);
        expect(term.get_prompt()).toEqual('> ');
    });

    it('treats a host pop() of the current read as a targeted cancellation',
       async function() {
        term = create_terminal();
        term.push(function() {}, { name: 'wizard', prompt: 'wiz> ' });
        await settle();
        var s1 = jest.fn();
        var c1 = jest.fn();
        var c2 = jest.fn();
        var p1 = term.read('a: ', { success: s1, cancel: c1 });
        var p2 = term.read('b: ', { cancel: c2 });
        await settle();
        expect(term.level()).toEqual(4);

        term.pop();
        var r2 = await settled(p2);
        await settle();

        expect(r2.state).toEqual('rejected');
        expect(r2.reason.name).toEqual('AbortError');
        expect(calls(c2)).toEqual(1);
        // the lower read and the ordinary push() interpreter survive
        expect(calls(c1)).toEqual(0);
        expect(calls(s1)).toEqual(0);
        expect(await is_pending(p1)).toEqual(true);
        expect(term.level()).toEqual(3);
        expect(term.get_prompt()).toEqual('a: ');

        enter(term, 'a-value');
        await settled(p1);
        await settle();
        expect(calls(s1)).toEqual(1);
        expect(term.level()).toEqual(2);
        expect(term.get_prompt()).toEqual('wiz> ');

        term.pop();
        await settle();
        expect(term.level()).toEqual(1);
        expect(term.get_prompt()).toEqual('> ');
    });

    it('restores prompt, mask and history of the nearest surviving predecessor',
       async function() {
        term = create_terminal({}, { history: true });
        term.set_mask('#');
        await settle();
        expect(term.get_mask()).toEqual('#');

        var p1 = term.read('a: ');
        await settle();
        expect(term.get_mask()).toEqual('#');
        expect(term.history().enabled()).toEqual(false);

        var p2 = term.read('b: ', { mask: true });
        await settle();
        expect(term.get_mask()).toEqual('*');
        expect(term.history().enabled()).toEqual(false);

        enter(term, 'secret');
        await settled(p2);
        await settle();
        // back on the a: frame: its stored mask and disabled history return
        expect(term.get_prompt()).toEqual('a: ');
        expect(term.get_mask()).toEqual('#');
        expect(term.history().enabled()).toEqual(false);

        enter(term, 'open');
        await settled(p1);
        await settle();
        expect(term.level()).toEqual(1);
        expect(term.get_mask()).toEqual('#');
        expect(term.history().enabled()).toEqual(true);
    });

    it('accepts a custom mask character and restores it through stacked reads',
       async function() {
        term = create_terminal();
        var p1 = term.read('a: ');
        var p2 = term.read('b: ', { mask: '?' });
        await settle();
        expect(term.get_mask()).toEqual('?');

        enter(term, 'x');
        await settled(p2);
        await settle();
        expect(term.get_prompt()).toEqual('a: ');
        expect(term.get_mask()).toEqual(false);

        enter(term, 'y');
        await settled(p1);
        await settle();
        expect(term.get_mask()).toEqual(false);
        expect(term.level()).toEqual(1);
    });

    it('restores history to the actual returned interpreter, not the global flag',
       async function() {
        term = create_terminal({}, { history: true });
        term.push(function() {}, {
            name: 'no-history',
            prompt: 'nh> ',
            history: false
        });
        await settle();
        expect(term.get_prompt()).toEqual('nh> ');
        expect(term.history().enabled()).toEqual(false);

        var promise = term.read('a: ');
        await settle();
        expect(term.history().enabled()).toEqual(false);

        enter(term, 'value');
        await settled(promise);
        await settle();
        // predecessor explicitly disabled history: it must stay disabled
        expect(term.get_prompt()).toEqual('nh> ');
        expect(term.history().enabled()).toEqual(false);
        expect(term.level()).toEqual(2);

        term.pop();
        await settle();
        expect(term.history().enabled()).toEqual(true);
        expect(term.level()).toEqual(1);
    });

    it('forwards the signal reason verbatim and uses AbortError for host removal',
       async function() {
        term = create_terminal();
        var ac = new AbortController();
        var promise = term.read('a: ', { signal: ac.signal });
        await settle();

        var reason = new TypeError('custom reason');
        ac.abort(reason);
        var result = await settled(promise);
        expect(result.state).toEqual('rejected');
        expect(result.reason).toBe(reason);
        expect(result.reason.name).toEqual('TypeError');

        // host pop with a non aborted signal yields an AbortError
        var p2 = term.read('b: ');
        await settle();
        term.pop();
        var r2 = await settled(p2);
        expect(r2.state).toEqual('rejected');
        expect(r2.reason.name).toEqual('AbortError');
    });

    it('can be driven through exec() and keyboard input inside an interpreter',
       async function() {
        term = create_terminal({
            ask: function() {
                return this.read('q: ').then(function(value) {
                    this.echo('got ' + value);
                }.bind(this));
            }
        }, { history: true });

        var exec_promise = term.exec('ask');
        await settle();
        expect(term.get_prompt()).toEqual('q: ');
        expect(term.level()).toEqual(2);
        expect(term.history().enabled()).toEqual(false);

        enter(term, 'hello');
        await exec_promise;
        await settle(30);

        expect(term.get_output()).toMatch(/got hello/);
        expect(term.level()).toEqual(1);
        expect(term.get_prompt()).toEqual('> ');
        expect(term.history().enabled()).toEqual(true);
    });

    it('returns to each surviving predecessor when frames end out of order',
       async function() {
        term = create_terminal();
        term.push(function() {}, { name: 'wizard', prompt: 'wiz> ' });
        var pa = term.read('a: ');
        var pb = term.read('b: ');
        await settle();
        expect(term.level()).toEqual(4);
        expect(term.get_prompt()).toEqual('b: ');

        enter(term, 'b-value');
        await settled(pb);
        await settle();
        expect(term.level()).toEqual(3);
        expect(term.get_prompt()).toEqual('a: ');

        // a new read on top of the still waiting a: frame, then cancel it
        var ac2 = new AbortController();
        var pc = term.read('c: ', { signal: ac2.signal });
        await settle();
        expect(term.get_prompt()).toEqual('c: ');
        ac2.abort(new Error('c cancel'));
        await settled(pc);
        await settle();
        expect(term.get_prompt()).toEqual('a: ');
        expect(term.level()).toEqual(3);

        enter(term, 'a-value');
        await settled(pa);
        await settle();
        expect(term.get_prompt()).toEqual('wiz> ');
        expect(term.level()).toEqual(2);

        term.pop();
        await settle();
        expect(term.get_prompt()).toEqual('> ');
        expect(term.level()).toEqual(1);
    });

    it('allows reentrant push/pop inside the success callback', async function() {
        term = create_terminal();
        term.push(function() {}, { name: 'wizard', prompt: 'wiz> ' });
        var promise = term.read('a: ', function() {
            // runs after the read frame already exited and state settled
            expect(term.get_prompt()).toEqual('wiz> ');
            term.pop();
        });
        await settle();
        expect(term.level()).toEqual(3);

        enter(term, 'value');
        await settled(promise);
        await settle();
        expect(term.level()).toEqual(1);
        expect(term.get_prompt()).toEqual('> ');

        // a fresh read still works, no dangling session left behind
        var next = term.read('again: ');
        await settle();
        expect(term.get_prompt()).toEqual('again: ');
        expect(term.level()).toEqual(2);
        enter(term, 'ok');
        expect(await settled(next)).toEqual({
            state: 'fulfilled',
            value: 'ok'
        });
    });

    it('allows a cancel callback to abort another stacked read', async function() {
        term = create_terminal();
        var ac1 = new AbortController();
        var ac2 = new AbortController();
        var c1 = jest.fn(function() {
            ac2.abort(new Error('chained cancel'));
        });
        var c2 = jest.fn();
        var p1 = term.read('a: ', { signal: ac1.signal, cancel: c1 });
        var p2 = term.read('b: ', { signal: ac2.signal, cancel: c2 });
        await settle();

        ac1.abort(new Error('first'));
        var r1 = await settled(p1);
        var r2 = await settled(p2);
        await settle();

        expect(r1.reason.message).toEqual('first');
        expect(r2.reason.message).toEqual('chained cancel');
        expect(calls(c1)).toEqual(1);
        expect(calls(c2)).toEqual(1);
        expect(term.level()).toEqual(1);
        expect(term.get_prompt()).toEqual('> ');
    });

    it('allows a cancel callback to destroy the instance without throwing',
       async function() {
        term = create_terminal();
        var cancel = jest.fn(function() {
            term.destroy();
        });
        var promise = term.read('a: ', { cancel: cancel });
        await settle();

        ctrl_d();
        var result = await settled(promise);
        await settle();

        expect(result.state).toEqual('rejected');
        expect(result.reason.name).toEqual('AbortError');
        expect(calls(cancel)).toEqual(1);
        term = null; // afterEach must not destroy again
    });

    it('destroy() cancels every read of this terminal only', async function() {
        var term1 = create_terminal({}, { id: 1 });
        var term2 = create_terminal({}, { id: 2 });
        var c1a = jest.fn();
        var c1b = jest.fn();
        var c2 = jest.fn();
        var p1a = term1.read('a: ', { cancel: c1a });
        var p1b = term1.read('b: ', { cancel: c1b });
        var p2 = term2.read('x: ', { cancel: c2 });
        await settle();

        term1.destroy();
        var r1a = await settled(p1a);
        var r1b = await settled(p1b);
        await settle(30);

        expect(r1a.state).toEqual('rejected');
        expect(r1a.reason.name).toEqual('AbortError');
        expect(r1b.state).toEqual('rejected');
        expect(r1b.reason.name).toEqual('AbortError');
        expect(calls(c1a)).toEqual(1);
        expect(calls(c1b)).toEqual(1);
        // the other terminal keeps its waiting read and its prompt
        expect(await is_pending(p2)).toEqual(true);
        expect(calls(c2)).toEqual(0);
        expect(term2.get_prompt()).toEqual('x: ');
        expect(term2.level()).toEqual(2);

        enter(term2, 'other-value');
        expect(await settled(p2)).toEqual({
            state: 'fulfilled',
            value: 'other-value'
        });
        term2.destroy();
        term = null;
    });

    it('reset() cancels reads whose frames it removes', async function() {
        term = create_terminal();
        var cancel = jest.fn();
        var promise = term.read('a: ', { cancel: cancel });
        await settle();
        expect(term.level()).toEqual(2);

        term.reset();
        var result = await settled(promise);
        await settle();

        expect(result.state).toEqual('rejected');
        expect(result.reason.name).toEqual('AbortError');
        expect(calls(cancel)).toEqual(1);
        expect(term.level()).toEqual(1);
        expect(term.get_prompt()).toEqual('> ');
    });

    it('keeps abort() scoped to one terminal instance', async function() {
        var term1 = create_terminal({}, { id: 1 });
        var term2 = create_terminal({}, { id: 2 });
        // default signals come from each instance's own signal() controller
        var p1 = term1.read('a: ');
        var p2 = term2.read('x: ');
        await settle();

        term1.abort('one only');
        var r1 = await settled(p1);
        await settle(20);

        expect(r1.state).toEqual('rejected');
        expect(r1.reason.name).toEqual('AbortError');
        expect(await is_pending(p2)).toEqual(true);
        expect(term2.get_prompt()).toEqual('x: ');
        expect(term2.level()).toEqual(2);

        enter(term2, 'two');
        expect(await settled(p2)).toEqual({
            state: 'fulfilled',
            value: 'two'
        });
        term2.destroy();
        term = null;
    });

    it('releases its abort listener once the session has ended', async function() {
        term = create_terminal();
        var ac = new AbortController();
        var remove_spy = jest.spyOn(ac.signal, 'removeEventListener');
        var promise = term.read('a: ', { signal: ac.signal });
        await settle();

        enter(term, 'x');
        await settled(promise);
        await settle();

        expect(remove_spy).toHaveBeenCalledWith('abort', expect.any(Function));
        remove_spy.mockRestore();
    });

    it('rejects immediately on an already aborted signal without a frame',
       async function() {
        term = create_terminal();
        var ac = new AbortController();
        var reason = new Error('pre aborted');
        ac.abort(reason);
        var success = jest.fn();
        var cancel = jest.fn();
        var level_before = term.level();

        var promise = term.read('a: ', {
            signal: ac.signal, success: success, cancel: cancel
        });
        var result = await settled(promise);
        await settle();

        expect(result.state).toEqual('rejected');
        expect(result.reason).toBe(reason);
        expect(calls(cancel)).toEqual(1);
        expect(calls(success)).toEqual(0);
        expect(term.level()).toEqual(level_before);
        expect(term.get_prompt()).toEqual('> ');
    });

    it('uses CTRL+D to cancel each stacked default-signal read in turn',
       async function() {
        term = create_terminal();
        var c1 = jest.fn();
        var c2 = jest.fn();
        var p1 = term.read('a: ', { cancel: c1 });
        var p2 = term.read('b: ', { cancel: c2 });
        await settle();
        expect(term.level()).toEqual(3);
        expect(term.get_prompt()).toEqual('b: ');

        ctrl_d();
        var r2 = await settled(p2);
        await settle();
        expect(r2.state).toEqual('rejected');
        expect(r2.reason.name).toEqual('AbortError');
        expect(calls(c2)).toEqual(1);
        expect(calls(c1)).toEqual(0);
        expect(term.get_prompt()).toEqual('a: ');
        expect(term.level()).toEqual(2);

        ctrl_d();
        var r1 = await settled(p1);
        await settle();
        expect(r1.state).toEqual('rejected');
        expect(r1.reason.name).toEqual('AbortError');
        expect(calls(c1)).toEqual(1);
        expect(term.get_prompt()).toEqual('> ');
        expect(term.level()).toEqual(1);
    });

    it('cancels CTRL+D on an external signal without aborting that signal',
       async function() {
        term = create_terminal();
        var ac = new AbortController();
        var cancel = jest.fn();
        var promise = term.read('a: ', { signal: ac.signal, cancel: cancel });
        await settle();

        ctrl_d();
        var result = await settled(promise);
        await settle();

        expect(result.state).toEqual('rejected');
        expect(result.reason.name).toEqual('AbortError');
        expect(calls(cancel)).toEqual(1);
        // the signal is not ours to abort
        expect(ac.signal.aborted).toEqual(false);
        expect(term.level()).toEqual(1);

        // aborting the now finished signal does not invoke cancel again
        ac.abort(new Error('late'));
        await settle();
        expect(calls(cancel)).toEqual(1);
    });
});
