/**@license
 *       __ _____                     ________                              __
 *      / // _  /__ __ _____ ___ __ _/__  ___/__ ___ ______ __ __  __ ___  / /
 *  __ / // // // // // _  // _// // / / // _  // _//     // //  \/ // _ \/ /
 * /  / // // // // // ___// / / // / / // ___// / / / / // // /\  // // / /__
 * \___//____ \\___//____//_/ _\_  / /_//____//_/ /_/ /_//_//_/ /_/ \__\_\___/
 *           \/              /____/
 *
 * This file is part of jQuery Terminal. http://terminal.jcubic.pl
 * Copyright (c) 2010-2026 Jakub T. Jankiewicz <http://jcubic.pl/me>
 * Released under the MIT license
 *
 * Tests for read() lifecycle: each read() call is a session bound to its own
 * interpreter frame on the stack. Submit, signal abort, CTRL+D, host pop()
 * and destroy() each end only the sessions they belong to and they do it
 * exactly once.
 */
/* global global, it, expect, describe, require, jest, beforeEach, afterEach,
          window, document, $, setTimeout */

function Storage() {}
Storage.prototype.getItem = function(name) {
    return this[name];
};
Storage.prototype.setItem = function(name, value) {
    return this[name] = value;
};
Storage.prototype.removeItem = function(name) {
    return delete this[name];
};
Storage.prototype.clear = function() {
    var self = this;
    Object.getOwnPropertyNames(this).forEach(function(name) {
        delete self[name];
    });
};
// https://github.com/tmpvar/jsdom/issues/135

(function() {
    var style_descriptor = Object.getOwnPropertyDescriptor(window.HTMLElement.prototype, 'style');

    Object.defineProperties(window.HTMLElement.prototype, {
        offsetLeft: {
            get: function() { return parseFloat(window.getComputedStyle(this).marginLeft) || 0; }
        },
        offsetTop: {
            get: function() { return parseFloat(window.getComputedStyle(this).marginTop) || 0; }
        },
        offsetHeight: {
            get: function() { return parseFloat(window.getComputedStyle(this).height) || 0; }
        },
        offsetWidth: {
            get: function() { return parseFloat(window.getComputedStyle(this).width) || 0; }
        },
        // this will test if setting 1ch change value to 1ch which don't work in jsdom used by jest
        style: {
            get: function getter() {
                if (this.__style) {
                    return this.__style;
                }
                var self = this;
                var attr = {};
                function set_style_attr() {
                    var str = Object.keys(attr).map((key) => `${key}: ${attr[key]}`).join(';') + ';';
                    self.setAttribute('style', str);
                }
                var mapping = {
                    backgroundClip: 'background-clip',
                    className: 'class'
                };
                var reversed_mapping = {};
                Object.keys(mapping).forEach(key => {
                    reversed_mapping[mapping[key]] = key;
                });
                function disable(fn) {
                    // temporary disable proxy
                    Object.defineProperty(window.HTMLElement.prototype, "style", style_descriptor);
                    var ret = fn();
                    Object.defineProperty(window.HTMLElement.prototype, "style", {
                        get: getter
                    });
                    return ret;
                }
                return this.__style = new Proxy({}, {
                    set: function(target, name, value) {
                        name = mapping[name] || name;
                        if (!value) {
                            delete target[name];
                            delete attr[name];
                        } else {
                            attr[name] = target[name] = value;
                        }
                        set_style_attr();
                        disable(function() {
                            self.style[name] = name;
                        });
                        return true;
                    },
                    get: function(target, name) {
                        if (name === 'setProperty') {
                            return function(name, value) {
                                attr[name] = target[name] = value;
                                set_style_attr();
                            };
                        } else if (target[name]) {
                            return target[name];
                        } else {
                            return disable(function() {
                                return self.style[name];
                            });
                        }
                    },
                    deleteProperty: function(target, name) {
                        name = reversed_mapping[name] || name;
                        delete target[name];
                        delete attr[name];
                        set_style_attr();
                    }
                });
            }
        }
    });
})();

global.window.Element.prototype.getBoundingClientRect = function() {
    var self = $(this);
    return {width: self.width(), height: self.height()};
};
global.window.Element.prototype.getClientRects = function() {
    var self = $(this);
    var node = this;
    while(node) {
        if(node === document) {
            break;
        }
        // don't know why but style is sometimes undefined
        if (!node.style || node.style.display === 'none' ||
            node.style.visibility === 'hidden') {
            return [];
        }
        node = node.parentNode;
    }
    return [{width: self.offseWidth, height: self.offsetHeight}];
};
var storage = new Storage();
Object.defineProperty(window, 'localStorage', { value: storage });
Object.defineProperty(global, 'localStorage', { value: storage });
global.alert = window.alert = function(string) {
    console.log(string);
};

// fake native key prop
var proto = window.KeyboardEvent.prototype;
var get = Object.getOwnPropertyDescriptor(proto, 'key').get;
get.toString = function() { return 'function() { [native code] }'; };
Object.defineProperty(proto, 'key', {get: get});

global.location = global.window.location;
global.document = window.document;
global.jQuery = global.$ = require("jquery");
global.wcwidth = require('wcwidth');

require('../js/jquery.terminal-src')(global.$);

jest.setTimeout(20000);

// -----------------------------------------------------------------------------
// test helpers (same approach as terminal.spec.js)
// -----------------------------------------------------------------------------
function count(spy) {
    if (spy.mock) {
        return spy.mock.calls.length;
    }
    return spy.calls.length;
}
function keydown(ctrl, alt, shift, which, key) {
    var e = $.Event("keydown");
    e.ctrlKey = ctrl;
    e.altKey = alt;
    e.shiftKey = shift;
    if (typeof which === 'string') {
        key = which;
        which = key.toUpperCase().charCodeAt(0);
    }
    e.key = key;
    e.which = e.keyCode = which;
    return e;
}
function keypress(key, code) {
    var e = $.Event("keypress");
    e.key = key;
    if (code === true) {
        e.which = e.keyCode = key.charCodeAt(0);
    } else {
        e.which = e.keyCode = (code || 0);
    }
    return e;
}
function shortcut(ctrl, alt, shift, which, key) {
    var doc = $(document.documentElement || window);
    if (typeof which === 'string') {
        key = which;
        which = key.toUpperCase().charCodeAt(0);
    }
    doc.trigger(keydown(ctrl, alt, shift, which, key));
    doc.trigger(keypress(key));
    doc.trigger($.Event("keyup"));
}
function enter_key() {
    shortcut(false, false, false, 13, 'enter');
}
function enter(term, text) {
    term.insert(text).focus();
    enter_key();
}
function ctrl_d() {
    // invoke_key doesn't work here because this shortcut don't use keymap
    shortcut(true, false, false, 'd');
}
// jQuery 3.x call then() handlers from a setTimeout, one tick let them run
function tick() {
    return new Promise(function(resolve) {
        setTimeout(resolve, 0);
    });
}
// thenable adoption of a promise returned from then() handler add
// another setTimeout hop, wait long enough for the whole chain
function delay(time) {
    return new Promise(function(resolve) {
        setTimeout(resolve, time);
    });
}
// record promise settlement, jQuery Deferred call done() and fail()
// callbacks synchronously so the state is up to date right after the
// action that settle the promise
function watch(promise) {
    var state = {
        settled: false,
        resolved: false,
        rejected: false
    };
    promise.done(function(value) {
        state.settled = true;
        state.resolved = true;
        state.value = value;
    }).fail(function(reason) {
        state.settled = true;
        state.rejected = true;
        state.reason = reason;
    });
    return state;
}
function callbacks() {
    return {
        success: jest.fn(),
        cancel: jest.fn()
    };
}

// -----------------------------------------------------------------------------
var terms;
beforeEach(function() {
    terms = [];
});
afterEach(function() {
    terms.forEach(function(term) {
        try {
            term.destroy();
        } catch (e) {
            // already destroyed by the test
        }
    });
});
function make_terminal(interpreter, options) {
    var settings = $.extend({
        prompt: '$ ',
        greetings: false
    }, options);
    var term = $('<div/>').terminal(interpreter, settings);
    terms.push(term);
    return term;
}

// -----------------------------------------------------------------------------
describe('read lifecycle', function() {
    describe('single read', function() {
        it('should resolve with typed input and restore prompt, history and level', function() {
            var term = make_terminal($.noop);
            var cb = callbacks();
            var state = watch(term.read('name: ', cb.success, cb.cancel));
            expect(term.get_prompt()).toEqual('name: ');
            expect(term.level()).toEqual(2);
            expect(term.history().enabled()).toBe(false);
            enter(term, 'lorem ipsum');
            expect(state.resolved).toBe(true);
            expect(state.value).toEqual('lorem ipsum');
            expect(count(cb.success)).toBe(1);
            expect(cb.success).toHaveBeenCalledWith('lorem ipsum');
            expect(count(cb.cancel)).toBe(0);
            expect(term.get_prompt()).toEqual('$ ');
            expect(term.level()).toEqual(1);
            expect(term.history().enabled()).toBe(true);
        });
        it('should resolve with empty string on empty submit', function() {
            var term = make_terminal($.noop);
            var cb = callbacks();
            var state = watch(term.read('name: ', cb.success, cb.cancel));
            term.focus();
            enter_key();
            expect(state.resolved).toBe(true);
            expect(state.value).toEqual('');
            expect(count(cb.success)).toBe(1);
            expect(cb.success).toHaveBeenCalledWith('');
            expect(count(cb.cancel)).toBe(0);
            expect(term.get_prompt()).toEqual('$ ');
            expect(term.level()).toBe(1);
        });
        it('should cancel with CTRL+D', function() {
            var term = make_terminal($.noop);
            var cb = callbacks();
            var state = watch(term.read('foo: ', cb.success, cb.cancel));
            term.focus();
            ctrl_d();
            expect(state.rejected).toBe(true);
            expect(state.reason.name).toEqual('AbortError');
            expect(count(cb.success)).toBe(0);
            expect(count(cb.cancel)).toBe(1);
            expect(term.get_prompt()).toEqual('$ ');
            expect(term.level()).toEqual(1);
            expect(term.history().enabled()).toBe(true);
        });
        it('should resolve pending read with exec', async function() {
            var term = make_terminal($.noop);
            var cb = callbacks();
            var state = watch(term.read('input: ', {
                success: cb.success,
                cancel: cb.cancel
            }));
            expect(term.get_prompt()).toEqual('input: ');
            expect(term.level()).toEqual(2);
            await term.exec('foo bar');
            expect(state.resolved).toBe(true);
            expect(state.value).toEqual('foo bar');
            expect(count(cb.success)).toBe(1);
            expect(count(cb.cancel)).toBe(0);
            expect(term.level()).toEqual(1);
            expect(term.get_prompt()).toEqual('$ ');
        });
        it('should reject with reason when signal is already aborted', function() {
            var term = make_terminal($.noop);
            var controller = new AbortController();
            var reason = new Error('gone');
            controller.abort(reason);
            var cb = callbacks();
            var state = watch(term.read('foo: ', {
                signal: controller.signal,
                cancel: cb.cancel
            }));
            expect(state.rejected).toBe(true);
            expect(state.reason).toBe(reason);
            // read never started so no frame was pushed
            expect(term.level()).toEqual(1);
            expect(term.get_prompt()).toEqual('$ ');
        });
        it('should pass signal.reason as is to the promise', function() {
            var term = make_terminal($.noop);
            var controller = new AbortController();
            var reason = new Error('custom reason');
            var state = watch(term.read('foo: ', { signal: controller.signal }));
            controller.abort(reason);
            expect(state.rejected).toBe(true);
            expect(state.reason).toBe(reason);
            expect(term.level()).toEqual(1);
        });
        it('should reject with AbortError when aborted without reason', function() {
            var term = make_terminal($.noop);
            var controller = new AbortController();
            var state = watch(term.read('foo: ', { signal: controller.signal }));
            controller.abort();
            expect(state.rejected).toBe(true);
            // native AbortController use DOMException AbortError as default reason
            expect(state.reason.name).toEqual('AbortError');
            expect(term.level()).toEqual(1);
        });
    });
    // -------------------------------------------------------------------------
    describe('chained read', function() {
        it('should keep next read prompt when read is started in success callback', function() {
            var term = make_terminal($.noop);
            var cb = {
                first: callbacks(),
                second: callbacks()
            };
            var second;
            var first = watch(term.read('first: ', function() {
                cb.first.success.apply(null, arguments);
                second = watch(term.read('second: ', cb.second.success, cb.second.cancel));
            }, cb.first.cancel));
            enter(term, 'one');
            // the frame of the first read is gone, the new read own the input
            expect(first.resolved).toBe(true);
            expect(term.get_prompt()).toEqual('second: ');
            expect(term.level()).toEqual(2);
            enter(term, 'two');
            expect(second.resolved).toBe(true);
            expect(second.value).toEqual('two');
            expect(count(cb.second.success)).toBe(1);
            expect(count(cb.second.cancel)).toBe(0);
            expect(term.get_prompt()).toEqual('$ ');
            expect(term.level()).toEqual(1);
        });
        it('should keep next read prompt when read is started in promise then', async function() {
            var term = make_terminal($.noop);
            var second;
            var first = watch(term.read('first: ').then(function(value) {
                second = watch(term.read('second: '));
                return value;
            }));
            enter(term, 'one');
            // then() handlers are called from a setTimeout by jQuery
            await tick();
            expect(first.resolved).toBe(true);
            expect(term.get_prompt()).toEqual('second: ');
            expect(term.level()).toEqual(2);
            enter(term, 'two');
            expect(second.resolved).toBe(true);
            expect(second.value).toEqual('two');
            expect(term.get_prompt()).toEqual('$ ');
            expect(term.level()).toEqual(1);
        });
        it('should ask series of questions from interpreter command', async function() {
            var answers = [];
            var term = make_terminal({
                ask: function() {
                    var term = this;
                    return term.read('first: ').then(function(one) {
                        answers.push(one);
                        return term.read('second: ');
                    }).then(function(two) {
                        answers.push(two);
                        term.echo(answers.join(','));
                    });
                }
            });
            term.exec('ask');
            expect(term.get_prompt()).toEqual('first: ');
            expect(term.level()).toEqual(2);
            enter(term, '1');
            await tick();
            expect(term.get_prompt()).toEqual('second: ');
            expect(term.level()).toEqual(2);
            enter(term, '2');
            await delay(50);
            expect(answers).toEqual(['1', '2']);
            expect(term.get_prompt()).toEqual('$ ');
            expect(term.level()).toEqual(1);
            expect(term.get_output()).toContain('1,2');
        });
        it('should keep pushed interpreter when push is called in success callback', function() {
            var term = make_terminal($.noop);
            var state = watch(term.read('confirm: ', function() {
                term.push($.noop, {
                    prompt: 'app> ',
                    name: 'app'
                });
            }));
            enter(term, 'yes');
            expect(state.resolved).toBe(true);
            // the frame of the finished read didn't pop the new interpreter
            expect(term.get_prompt()).toEqual('app> ');
            expect(term.name()).toEqual('app');
            expect(term.level()).toEqual(2);
        });
        it('should let success callback pop the interpreter below', function() {
            var term = make_terminal($.noop);
            term.push($.noop, {
                prompt: 'app> ',
                name: 'app'
            });
            var state = watch(term.read('confirm: ', function() {
                term.pop();
            }));
            expect(term.level()).toEqual(3);
            enter(term, 'yes');
            expect(state.resolved).toBe(true);
            // read removed its own frame and the callback removed the app
            expect(term.level()).toEqual(1);
            expect(term.get_prompt()).toEqual('$ ');
        });
        it('should keep read started in cancel callback', function() {
            var term = make_terminal($.noop);
            var controller = new AbortController();
            var second;
            var first = watch(term.read('first: ', {
                signal: controller.signal,
                cancel: function() {
                    second = watch(term.read('second: '));
                }
            }));
            controller.abort();
            expect(first.rejected).toBe(true);
            expect(term.get_prompt()).toEqual('second: ');
            expect(term.level()).toEqual(2);
            enter(term, 'two');
            expect(second.resolved).toBe(true);
            expect(second.value).toEqual('two');
            expect(term.get_prompt()).toEqual('$ ');
            expect(term.level()).toEqual(1);
        });
        it('should let success callback destroy the terminal', function() {
            var term = make_terminal($.noop);
            var destroyed = false;
            var state = watch(term.read('confirm: ', function() {
                term.destroy();
                destroyed = true;
            }));
            enter(term, 'yes');
            expect(state.resolved).toBe(true);
            expect(destroyed).toBe(true);
        });
        it('should let success callback abort other pending read', function() {
            var term = make_terminal($.noop);
            var cb = {
                a: callbacks(),
                b: callbacks()
            };
            var a = watch(term.read('a: ', cb.a.success, cb.a.cancel));
            var b = watch(term.read('b: ', function() {
                cb.b.success.apply(null, arguments);
                term.abort();
            }, cb.b.cancel));
            enter(term, 'hello');
            // b is already settled when its callback abort the read below
            expect(b.resolved).toBe(true);
            expect(a.rejected).toBe(true);
            expect(a.reason.name).toEqual('AbortError');
            expect(count(cb.a.cancel)).toBe(1);
            expect(count(cb.a.success)).toBe(0);
            expect(count(cb.b.cancel)).toBe(0);
            expect(term.get_prompt()).toEqual('$ ');
            expect(term.level()).toEqual(1);
        });
    });
    // -------------------------------------------------------------------------
    describe('stacked read', function() {
        it('should abort lower read without touching the upper one', function() {
            var term = make_terminal($.noop);
            var lower = new AbortController();
            var upper = new AbortController();
            var cb = {
                lower: callbacks(),
                upper: callbacks()
            };
            var lower_state = watch(term.read('a: ', {
                signal: lower.signal,
                success: cb.lower.success,
                cancel: cb.lower.cancel
            }));
            var upper_state = watch(term.read('b: ', {
                signal: upper.signal,
                success: cb.upper.success,
                cancel: cb.upper.cancel
            }));
            expect(term.level()).toEqual(3);
            expect(term.get_prompt()).toEqual('b: ');
            lower.abort();
            // only the lower frame is gone
            expect(lower_state.rejected).toBe(true);
            expect(count(cb.lower.cancel)).toBe(1);
            expect(count(cb.lower.success)).toBe(0);
            expect(term.level()).toEqual(2);
            // the upper read keep its prompt and history setting
            expect(term.get_prompt()).toEqual('b: ');
            expect(term.history().enabled()).toBe(false);
            expect(upper_state.settled).toBe(false);
            // the upper read still receive input
            enter(term, 'hello');
            expect(upper_state.resolved).toBe(true);
            expect(upper_state.value).toEqual('hello');
            expect(count(cb.upper.success)).toBe(1);
            expect(count(cb.upper.cancel)).toBe(0);
            // and it return to the interpreter below the cancelled read
            expect(term.get_prompt()).toEqual('$ ');
            expect(term.level()).toEqual(1);
            expect(term.history().enabled()).toBe(true);
        });
        it('should keep mask of the upper read when lower read is aborted', function() {
            var term = make_terminal($.noop);
            var lower = new AbortController();
            expect(term.get_mask()).toBe(false);
            term.read('a: ', { signal: lower.signal });
            term.set_mask('*');
            var upper_state = watch(term.read('pass: '));
            expect(term.get_mask()).toBe('*');
            lower.abort();
            // mask of the upper read is not touched by the abort
            expect(term.get_prompt()).toEqual('pass: ');
            expect(term.get_mask()).toBe('*');
            expect(term.level()).toEqual(2);
            enter(term, 'secret');
            expect(upper_state.resolved).toBe(true);
            expect(upper_state.value).toEqual('secret');
            // mask saved on the base interpreter is restored
            expect(term.get_mask()).toBe(false);
            expect(term.level()).toEqual(1);
        });
        it('should return to nearest living predecessor', function() {
            var term = make_terminal($.noop);
            var signals = {
                a: new AbortController(),
                b: new AbortController(),
                c: new AbortController()
            };
            var states = {
                a: watch(term.read('a: ', { signal: signals.a.signal })),
                b: watch(term.read('b: ', { signal: signals.b.signal })),
                c: watch(term.read('c: ', { signal: signals.c.signal }))
            };
            expect(term.level()).toEqual(4);
            signals.b.abort();
            expect(states.b.rejected).toBe(true);
            expect(term.level()).toEqual(3);
            expect(term.get_prompt()).toBe('c: ');
            enter(term, 'three');
            expect(states.c.resolved).toBe(true);
            // b is gone so c return directly to a
            expect(term.get_prompt()).toBe('a: ');
            expect(term.level()).toEqual(2);
            enter(term, 'one');
            expect(states.a.resolved).toBe(true);
            expect(states.a.value).toEqual('one');
            expect(term.get_prompt()).toBe('$ ');
            expect(term.level()).toEqual(1);
        });
        it('should not pop pushed interpreter when aborting read below it', function() {
            var term = make_terminal($.noop);
            var controller = new AbortController();
            var cb = callbacks();
            var state = watch(term.read('question: ', {
                signal: controller.signal,
                cancel: cb.cancel
            }));
            term.push($.noop, {
                prompt: 'app> ',
                name: 'app'
            });
            expect(term.level()).toEqual(3);
            controller.abort();
            expect(state.rejected).toBe(true);
            expect(count(cb.cancel)).toBe(1);
            // the interpreter pushed on top of the read stay intact
            expect(term.level()).toEqual(2);
            expect(term.get_prompt()).toEqual('app> ');
            expect(term.name()).toEqual('app');
            // and below the interpreter is the base one, not the read
            term.pop();
            expect(term.level()).toEqual(1);
            expect(term.get_prompt()).toEqual('$ ');
        });
        it('should abort only the upper read when its signal is aborted', function() {
            var term = make_terminal($.noop);
            var lower = new AbortController();
            var upper = new AbortController();
            var lower_state = watch(term.read('a: ', { signal: lower.signal }));
            var upper_state = watch(term.read('b: ', { signal: upper.signal }));
            upper.abort();
            expect(upper_state.rejected).toBe(true);
            expect(lower_state.settled).toBe(false);
            expect(term.get_prompt()).toEqual('a: ');
            expect(term.level()).toEqual(2);
            enter(term, 'hello');
            expect(lower_state.resolved).toBe(true);
            expect(lower_state.value).toEqual('hello');
            expect(term.level()).toEqual(1);
        });
        it('should cancel all stacked read with CTRL+D', function() {
            var term = make_terminal($.noop);
            var cb = {
                a: callbacks(),
                b: callbacks()
            };
            var states = {
                a: watch(term.read('a: ', cb.a.success, cb.a.cancel)),
                b: watch(term.read('b: ', cb.b.success, cb.b.cancel))
            };
            term.focus();
            ctrl_d();
            expect(states.a.rejected).toBe(true);
            expect(states.b.rejected).toBe(true);
            expect(states.a.reason.name).toEqual('AbortError');
            expect(states.b.reason.name).toEqual('AbortError');
            expect(count(cb.a.cancel)).toBe(1);
            expect(count(cb.b.cancel)).toBe(1);
            expect(term.get_prompt()).toEqual('$ ');
            expect(term.level()).toEqual(1);
        });
        it('should ignore abort of already settled signal', function() {
            var term = make_terminal($.noop);
            var controller = new AbortController();
            var cb = callbacks();
            var state = watch(term.read('a: ', {
                signal: controller.signal,
                success: cb.success,
                cancel: cb.cancel
            }));
            enter(term, 'hello');
            expect(state.resolved).toBe(true);
            // abort after normal submit don't call cancel and don't pop anything
            controller.abort();
            expect(count(cb.cancel)).toBe(0);
            expect(term.level()).toEqual(1);
            // and it don't cancel read that was started later
            var second = watch(term.read('b: '));
            controller.abort();
            expect(second.settled).toBe(false);
            expect(term.get_prompt()).toEqual('b: ');
            expect(term.level()).toEqual(2);
            enter(term, 'world');
            expect(second.resolved).toBe(true);
            expect(term.level()).toEqual(1);
        });
        it('should ignore repeated abort of the same signal', function() {
            var term = make_terminal($.noop);
            var controller = new AbortController();
            var cb = callbacks();
            var state = watch(term.read('a: ', {
                signal: controller.signal,
                cancel: cb.cancel
            }));
            controller.abort();
            controller.abort();
            expect(state.rejected).toBe(true);
            expect(count(cb.cancel)).toBe(1);
            // a read started after the abort is not affected by another abort
            var second = watch(term.read('b: '));
            controller.abort();
            expect(second.settled).toBe(false);
            expect(term.get_prompt()).toEqual('b: ');
            expect(term.level()).toEqual(2);
            expect(count(cb.cancel)).toBe(1);
        });
    });
    // -------------------------------------------------------------------------
    describe('host pop and destroy', function() {
        it('should treat host pop of the read frame as cancel', function() {
            var term = make_terminal($.noop);
            var cb = callbacks();
            var state = watch(term.read('foo: ', cb.success, cb.cancel));
            expect(term.level()).toEqual(2);
            term.pop();
            expect(state.rejected).toBe(true);
            expect(state.reason.name).toEqual('AbortError');
            expect(count(cb.cancel)).toBe(1);
            expect(count(cb.success)).toBe(0);
            expect(term.get_prompt()).toEqual('$ ');
            expect(term.level()).toEqual(1);
            expect(term.history().enabled()).toBe(true);
        });
        it('should cancel only the popped read when reads are stacked', function() {
            var term = make_terminal($.noop);
            var cb = {
                a: callbacks(),
                b: callbacks()
            };
            var a = watch(term.read('a: ', cb.a.success, cb.a.cancel));
            var b = watch(term.read('b: ', cb.b.success, cb.b.cancel));
            term.pop();
            expect(b.rejected).toBe(true);
            expect(b.reason.name).toEqual('AbortError');
            expect(count(cb.b.cancel)).toBe(1);
            expect(a.settled).toBe(false);
            expect(count(cb.a.cancel)).toBe(0);
            expect(term.get_prompt()).toEqual('a: ');
            expect(term.level()).toEqual(2);
            // the read below is still waiting for input
            enter(term, 'hello');
            expect(a.resolved).toBe(true);
            expect(a.value).toEqual('hello');
            expect(term.level()).toEqual(1);
        });
        it('should cancel all pending read of the instance on destroy', function() {
            var term = make_terminal($.noop);
            var other = make_terminal($.noop, { prompt: 'other$ ' });
            var cb = {
                a: callbacks(),
                b: callbacks(),
                other: callbacks()
            };
            var a = watch(term.read('a: ', cb.a.success, cb.a.cancel));
            var b = watch(term.read('b: ', cb.b.success, cb.b.cancel));
            var surviving = watch(other.read('question: ', {
                success: cb.other.success,
                cancel: cb.other.cancel
            }));
            term.destroy();
            expect(a.rejected).toBe(true);
            expect(b.rejected).toBe(true);
            expect(a.reason.name).toEqual('AbortError');
            expect(b.reason.name).toEqual('AbortError');
            expect(count(cb.a.cancel)).toBe(1);
            expect(count(cb.b.cancel)).toBe(1);
            expect(count(cb.a.success)).toBe(0);
            expect(count(cb.b.success)).toBe(0);
            // the read of the other terminal is not touched
            expect(surviving.settled).toBe(false);
            expect(count(cb.other.cancel)).toBe(0);
            expect(other.get_prompt()).toEqual('question: ');
            expect(other.level()).toEqual(2);
            enter(other, 'hello');
            expect(surviving.resolved).toBe(true);
            expect(surviving.value).toEqual('hello');
            expect(count(cb.other.success)).toBe(1);
            expect(other.get_prompt()).toEqual('other$ ');
            expect(other.level()).toEqual(1);
        });
    });
    // -------------------------------------------------------------------------
    describe('history', function() {
        it('should keep history disabled of interpreter with history: false', function() {
            var term = make_terminal($.noop);
            term.push($.noop, {
                prompt: 'app> ',
                name: 'app',
                history: false
            });
            expect(term.history().enabled()).toBe(false);
            var state = watch(term.read('question: '));
            expect(term.history().enabled()).toBe(false);
            enter(term, 'answer');
            expect(state.resolved).toBe(true);
            // history is not enabled even if global history option is true
            expect(term.get_prompt()).toEqual('app> ');
            expect(term.history().enabled()).toBe(false);
            expect(term.level()).toEqual(2);
        });
        it('should restore history of interpreter without history setting', function() {
            var term = make_terminal($.noop);
            term.push($.noop, {
                prompt: 'app> ',
                name: 'app'
            });
            expect(term.history().enabled()).toBe(true);
            var state = watch(term.read('question: '));
            expect(term.history().enabled()).toBe(false);
            enter(term, 'answer');
            expect(state.resolved).toBe(true);
            expect(term.get_prompt()).toEqual('app> ');
            expect(term.history().enabled()).toBe(true);
            expect(term.level()).toEqual(2);
        });
        it('should keep history disabled until last stacked read is done', function() {
            var term = make_terminal($.noop);
            term.read('a: ');
            term.read('b: ');
            expect(term.history().enabled()).toBe(false);
            enter(term, 'one');
            expect(term.get_prompt()).toEqual('a: ');
            expect(term.history().enabled()).toBe(false);
            enter(term, 'two');
            expect(term.get_prompt()).toEqual('$ ');
            expect(term.history().enabled()).toBe(true);
        });
    });
});
