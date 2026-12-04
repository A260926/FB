/*global define:false */
/**
 * Copyright 2012-2017 Craig Campbell
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 * Mousetrap is a simple keyboard shortcut library for Javascript with
 * no external dependencies
 *
 * @version 1.6.5
 * @url craig.is/killing/mice
 */
(function(window, document, undefined) {

    // Check if mousetrap is used inside browser, if not, return
    if (!window) {
        return;
    }

    /**
     * mapping of special keycodes to their corresponding keys
     *
     * everything in this dictionary cannot use keypress events
     * so it has to be here to map to the correct keycodes for
     * keyup/keydown events
     *
     * @type {Object}
     */
    var _MAP = {
        8: 'backspace',
        9: 'tab',
        13: 'enter',
        16: 'shift',
        17: 'ctrl',
        18: 'alt',
        20: 'capslock',
        27: 'esc',
        32: 'space',
        33: 'pageup',
        34: 'pagedown',
        35: 'end',
        36: 'home',
        37: 'left',
        38: 'up',
        39: 'right',
        40: 'down',
        45: 'ins',
        46: 'del',
        91: 'meta',
        93: 'meta',
        224: 'meta'
    };

    /**
     * mapping for special characters so they can support
     *
     * this dictionary is only used incase you want to bind a
     * keyup or keydown event to one of these keys
     *
     * @type {Object}
     */
    var _KEYCODE_MAP = {
        106: '*',
        107: '+',
        109: '-',
        110: '.',
        111 : '/',
        186: ';',
        187: '=',
        188: ',',
        189: '-',
        190: '.',
        191: '/',
        192: '`',
        219: '[',
        220: '\\',
        221: ']',
        222: '\''
    };

    /**
     * this is a mapping of keys that require shift on a US keypad
     * back to the non shift equivelents
     *
     * this is so you can use keyup events with these keys
     *
     * note that this will only work reliably on US keyboards
     *
     * @type {Object}
     */
    var _SHIFT_MAP = {
        '~': '`',
        '!': '1',
        '@': '2',
        '#': '3',
        '$': '4',
        '%': '5',
        '^': '6',
        '&': '7',
        '*': '8',
        '(': '9',
        ')': '0',
        '_': '-',
        '+': '=',
        ':': ';',
        '\"': '\'',
        '<': ',',
        '>': '.',
        '?': '/',
        '|': '\\'
    };

    /**
     * this is a list of special strings you can use to map
     * to modifier keys when you specify your keyboard shortcuts
     *
     * @type {Object}
     */
    var _SPECIAL_ALIASES = {
        'option': 'alt',
        'command': 'meta',
        'return': 'enter',
        'escape': 'esc',
        'plus': '+',
        'mod': /Mac|iPod|iPhone|iPad/.test(navigator.platform) ? 'meta' : 'ctrl'
    };

    /**
     * variable to store the flipped version of _MAP from above
     * needed to check if we should use keypress or not when no action
     * is specified
     *
     * @type {Object|undefined}
     */
    var _REVERSE_MAP;

    /**
     * loop through the f keys, f1 to f19 and add them to the map
     * programatically
     */
    for (var i = 1; i < 20; ++i) {
        _MAP[111 + i] = 'f' + i;
    }

    /**
     * loop through to map numbers on the numeric keypad
     */
    for (i = 0; i <= 9; ++i) {

        // This needs to use a string cause otherwise since 0 is falsey
        // mousetrap will never fire for numpad 0 pressed as part of a keydown
        // event.
        //
        // @see https://github.com/ccampbell/mousetrap/pull/258
        _MAP[i + 96] = i.toString();
    }

    /**
     * cross browser add event method
     *
     * @param {Element|HTMLDocument} object
     * @param {string} type
     * @param {Function} callback
     * @returns void
     */
    function _addEvent(object, type, callback) {
        if (object.addEventListener) {
            object.addEventListener(type, callback, false);
            return;
        }

        object.attachEvent('on' + type, callback);
    }

    /**
     * takes the event and returns the key character
     *
     * @param {Event} e
     * @return {string}
     */
    function _characterFromEvent(e) {

        // for keypress events we should return the character as is
        if (e.type == 'keypress') {
            var character = String.fromCharCode(e.which);

            // if the shift key is not pressed then it is safe to assume
            // that we want the character to be lowercase.  this means if
            // you accidentally have caps lock on then your key bindings
            // will continue to work
            //
            // the only side effect that might not be desired is if you
            // bind something like 'A' cause you want to trigger an
            // event when capital A is pressed caps lock will no longer
            // trigger the event.  shift+a will though.
            if (!e.shiftKey) {
                character = character.toLowerCase();
            }

            return character;
        }

        // for non keypress events the special maps are needed
        if (_MAP[e.which]) {
            return _MAP[e.which];
        }

        if (_KEYCODE_MAP[e.which]) {
            return _KEYCODE_MAP[e.which];
        }

        // if it is not in the special map

        // with keydown and keyup events the character seems to always
        // come in as an uppercase character whether you are pressing shift
        // or not.  we should make sure it is always lowercase for comparisons
        return String.fromCharCode(e.which).toLowerCase();
    }

    /**
     * checks if two arrays are equal
     *
     * @param {Array} modifiers1
     * @param {Array} modifiers2
     * @returns {boolean}
     */
    function _modifiersMatch(modifiers1, modifiers2) {
        return modifiers1.sort().join(',') === modifiers2.sort().join(',');
    }

    /**
     * takes a key event and figures out what the modifiers are
     *
     * @param {Event} e
     * @returns {Array}
     */
    function _eventModifiers(e) {
        var modifiers = [];

        if (e.shiftKey) {
            modifiers.push('shift');
        }

        if (e.altKey) {
            modifiers.push('alt');
        }

        if (e.ctrlKey) {
            modifiers.push('ctrl');
        }

        if (e.metaKey) {
            modifiers.push('meta');
        }

        return modifiers;
    }

    /**
     * prevents default for this event
     *
     * @param {Event} e
     * @returns void
     */
    function _preventDefault(e) {
        if (e.preventDefault) {
            e.preventDefault();
            return;
        }

        e.returnValue = false;
    }

    /**
     * stops propogation for this event
     *
     * @param {Event} e
     * @returns void
     */
    function _stopPropagation(e) {
        if (e.stopPropagation) {
            e.stopPropagation();
            return;
        }

        e.cancelBubble = true;
    }

    /**
     * determines if the keycode specified is a modifier key or not
     *
     * @param {string} key
     * @returns {boolean}
     */
    function _isModifier(key) {
        return key == 'shift' || key == 'ctrl' || key == 'alt' || key == 'meta';
    }

    /**
     * reverses the map lookup so that we can look for specific keys
     * to see what can and can't use keypress
     *
     * @return {Object}
     */
    function _getReverseMap() {
        if (!_REVERSE_MAP) {
            _REVERSE_MAP = {};
            for (var key in _MAP) {

                // pull out the numeric keypad from here cause keypress should
                // be able to detect the keys from the character
                if (key > 95 && key < 112) {
                    continue;
                }

                if (_MAP.hasOwnProperty(key)) {
                    _REVERSE_MAP[_MAP[key]] = key;
                }
            }
        }
        return _REVERSE_MAP;
    }

    /**
     * picks the best action based on the key combination
     *
     * @param {string} key - character for key
     * @param {Array} modifiers
     * @param {string=} action passed in
     */
    function _pickBestAction(key, modifiers, action) {

        // if no action was picked in we should try to pick the one
        // that we think would work best for this key
        if (!action) {
            action = _getReverseMap()[key] ? 'keydown' : 'keypress';
        }

        // modifier keys don't work as expected with keypress,
        // switch to keydown
        if (action == 'keypress' && modifiers.length) {
            action = 'keydown';
        }

        return action;
    }

    /**
     * Converts from a string key combination to an array
     *
     * @param  {string} combination like "command+shift+l"
     * @return {Array}
     */
    function _keysFromString(combination) {
        if (combination === '+') {
            return ['+'];
        }

        combination = combination.replace(/\+{2}/g, '+plus');
        return combination.split('+');
    }

    /**
     * Gets info for a specific key combination
     *
     * @param  {string} combination key combination ("command+s" or "a" or "*")
     * @param  {string=} action
     * @returns {Object}
     */
    function _getKeyInfo(combination, action) {
        var keys;
        var key;
        var i;
        var modifiers = [];

        // take the keys from this pattern and figure out what the actual
        // pattern is all about
        keys = _keysFromString(combination);

        for (i = 0; i < keys.length; ++i) {
            key = keys[i];

            // normalize key names
            if (_SPECIAL_ALIASES[key]) {
                key = _SPECIAL_ALIASES[key];
            }

            // if this is not a keypress event then we should
            // be smart about using shift keys
            // this will only work for US keyboards however
            if (action && action != 'keypress' && _SHIFT_MAP[key]) {
                key = _SHIFT_MAP[key];
                modifiers.push('shift');
            }

            // if this key is a modifier then add it to the list of modifiers
            if (_isModifier(key)) {
                modifiers.push(key);
            }
        }

        // depending on what the key combination is
        // we will try to pick the best event for it
        action = _pickBestAction(key, modifiers, action);

        return {
            key: key,
            modifiers: modifiers,
            action: action
        };
    }

    /**
     * canonical ordering used for the managed command registry.  Modifier
     * names are always Mousetrap's own canonical names (ctrl/alt/shift/meta)
     * after alias resolution, so equivalent spellings collide.
     *
     * @type {Object}
     */
    var _REBIND_MODIFIER_ORDER = { ctrl: 0, alt: 1, shift: 2, meta: 3 };

    /**
     * builds a typed error for the managed command / rebinding API
     *
     * @param {string} code
     * @param {string} message
     * @param {Object=} details
     * @return {Error}
     */
    function _rebindError(code, message, details) {
        var error = new Error(message);
        error.code = code;
        error.details = details || {};
        return error;
    }

    /**
     * parses and validates a single-segment combination for a managed command.
     *
     * The combination is interpreted with Mousetrap's own names, aliases and
     * modifier meanings.  A managed combination must contain exactly one
     * non-modifier key (a single segment joined with "+"; spaces denote
     * multi-step sequences and are rejected here).  Shifted symbol spellings
     * such as "*" or "plus" are canonicalised to their physical key form
     * (e.g. "shift+8" / "shift+=") so that equivalent spellings compare equal.
     *
     * @param {string} combination
     * @return {{canonical: string, key: string, modifiers: Array<string>}}
     * @throws {Error} code "invalid-combo" when the combination is not legal
     */
    function _parseManagedCombo(combination) {
        if (typeof combination !== 'string' || !combination.length) {
            throw _rebindError('invalid-combo', 'A key combination must be a non-empty string', { combination: combination });
        }

        var raw = combination.replace(/^\s+|\s+$/g, '');
        if (!raw) {
            throw _rebindError('invalid-combo', 'A key combination must not be empty', { combination: combination });
        }

        // managed bindings are single-segment combos; "a b" is a sequence and
        // must go through the legacy bind() API instead
        if (/\s/.test(raw)) {
            throw _rebindError('invalid-combo', 'Managed combinations must be a single segment (use "+" not spaces)', { combination: combination });
        }

        // key names in Mousetrap's maps are lowercase; accept uppercase
        // spellings such as "Ctrl+K" as well
        var keys = _keysFromString(raw.toLowerCase());
        var modifiers = [];
        var mainKeys = [];
        var i;
        var key;

        for (i = 0; i < keys.length; ++i) {
            key = keys[i];

            if (key === '') {
                throw _rebindError('invalid-combo', 'Key combination contains an empty key', { combination: combination });
            }

            // normalize key names / aliases exactly like _getKeyInfo
            if (_SPECIAL_ALIASES[key]) {
                key = _SPECIAL_ALIASES[key];
            }

            // interpret shifted symbols by their physical key (keydown style),
            // e.g. "*" -> "8" with shift, "+" -> "=" with shift
            if (_SHIFT_MAP[key]) {
                key = _SHIFT_MAP[key];
                if (modifiers.indexOf('shift') === -1) {
                    modifiers.push('shift');
                }
            }

            if (_isModifier(key)) {
                if (modifiers.indexOf(key) === -1) {
                    modifiers.push(key);
                }
            } else {
                mainKeys.push(key);
            }
        }

        if (mainKeys.length === 0) {
            throw _rebindError('invalid-combo', 'Key combination must contain exactly one non-modifier key (modifier-only combinations are not allowed)', { combination: combination });
        }

        if (mainKeys.length > 1) {
            throw _rebindError('invalid-combo', 'Key combination must contain exactly one non-modifier key, got "' + mainKeys.join('", "') + '"', { combination: combination, keys: mainKeys });
        }

        modifiers.sort(function(a, b) {
            return (_REBIND_MODIFIER_ORDER[a] || 99) - (_REBIND_MODIFIER_ORDER[b] || 99);
        });

        var canonical = modifiers.length ? modifiers.join('+') + '+' + mainKeys[0] : mainKeys[0];

        return { canonical: canonical, key: mainKeys[0], modifiers: modifiers };
    }

    /**
     * turns a canonical combination into a human friendly label for the panel
     *
     * @param {string} canonical
     * @return {string}
     */
    function _rebindComboLabel(canonical) {
        var labelModifiers = { ctrl: 'Ctrl', alt: 'Alt', shift: 'Shift', meta: 'Meta' };

        return canonical.split('+').map(function(part) {
            if (labelModifiers[part]) {
                return labelModifiers[part];
            }
            if (part.length === 1) {
                return part.toUpperCase();
            }
            return part.charAt(0).toUpperCase() + part.slice(1);
        }).join(' + ');
    }

    function _belongsTo(element, ancestor) {
        if (element === null || element === document) {
            return false;
        }

        if (element === ancestor) {
            return true;
        }

        return _belongsTo(element.parentNode, ancestor);
    }

    function Mousetrap(targetElement) {
        var self = this;

        targetElement = targetElement || document;

        if (!(self instanceof Mousetrap)) {
            return new Mousetrap(targetElement);
        }

        /**
         * element to attach key events to
         *
         * @type {Element}
         */
        self.target = targetElement;

        /**
         * a list of all the callbacks setup via Mousetrap.bind()
         *
         * @type {Object}
         */
        self._callbacks = {};

        /**
         * direct map of string combinations to callbacks used for trigger()
         *
         * @type {Object}
         */
        self._directMap = {};

        /**
         * stable command registry for the rebinding feature.  Each entry is
         * keyed by a stable command id and holds the canonical single-segment
         * combination plus the command's execute callback.
         *
         * @type {Object<string, Object>}
         */
        self._commands = {};

        /**
         * reverse index mapping a canonical combination to the id of the
         * managed command that currently owns it
         *
         * @type {Object<string, string>}
         */
        self._commandComboIndex = {};

        /**
         * monotonically increasing version of the managed registry.  every
         * successful registration / update / commit bumps it; failed
         * validations do not.  rebinding candidates carry the version they
         * were published at so stale confirmations can be rejected.
         *
         * @type {number}
         */
        self._commandRegistryVersion = 0;

        /**
         * the active rebinding session, or null when no session is running
         *
         * @type {Object|null}
         */
        self._rebindSession = null;

        /**
         * keeps track of what level each sequence is at since multiple
         * sequences can start out with the same sequence
         *
         * @type {Object}
         */
        var _sequenceLevels = {};

        /**
         * variable to store the setTimeout call
         *
         * @type {null|number}
         */
        var _resetTimer;

        /**
         * temporary state where we will ignore the next keyup
         *
         * @type {boolean|string}
         */
        var _ignoreNextKeyup = false;

        /**
         * temporary state where we will ignore the next keypress
         *
         * @type {boolean}
         */
        var _ignoreNextKeypress = false;

        /**
         * are we currently inside of a sequence?
         * type of action ("keyup" or "keydown" or "keypress") or false
         *
         * @type {boolean|string}
         */
        var _nextExpectedAction = false;

        /**
         * resets all sequence counters except for the ones passed in
         *
         * @param {Object} doNotReset
         * @returns void
         */
        function _resetSequences(doNotReset) {
            doNotReset = doNotReset || {};

            var activeSequences = false,
                key;

            for (key in _sequenceLevels) {
                if (doNotReset[key]) {
                    activeSequences = true;
                    continue;
                }
                _sequenceLevels[key] = 0;
            }

            if (!activeSequences) {
                _nextExpectedAction = false;
            }
        }

        /**
         * clears only the in-flight multi-step sequence progress (levels,
         * expected action and the reset timer).  Unlike reset() this keeps all
         * bound callbacks and legacy bindings intact, so a sequence that was
         * interrupted by a rebind commit can simply be typed again.
         *
         * @returns void
         */
        self._clearSequenceProgress = function() {
            clearTimeout(_resetTimer);
            _resetTimer = null;

            for (var key in _sequenceLevels) {
                if (_sequenceLevels.hasOwnProperty(key)) {
                    _sequenceLevels[key] = 0;
                }
            }

            _nextExpectedAction = false;
            _ignoreNextKeyup = false;
            _ignoreNextKeypress = false;
        };

        /**
         * finds all callbacks that match based on the keycode, modifiers,
         * and action
         *
         * @param {string} character
         * @param {Array} modifiers
         * @param {Event|Object} e
         * @param {string=} sequenceName - name of the sequence we are looking for
         * @param {string=} combination
         * @param {number=} level
         * @returns {Array}
         */
        function _getMatches(character, modifiers, e, sequenceName, combination, level) {
            var i;
            var callback;
            var matches = [];
            var action = e.type;

            // if there are no events related to this keycode
            if (!self._callbacks[character]) {
                return [];
            }

            // if a modifier key is coming up on its own we should allow it
            if (action == 'keyup' && _isModifier(character)) {
                modifiers = [character];
            }

            // loop through all callbacks for the key that was pressed
            // and see if any of them match
            for (i = 0; i < self._callbacks[character].length; ++i) {
                callback = self._callbacks[character][i];

                // if a sequence name is not specified, but this is a sequence at
                // the wrong level then move onto the next match
                if (!sequenceName && callback.seq && _sequenceLevels[callback.seq] != callback.level) {
                    continue;
                }

                // if the action we are looking for doesn't match the action we got
                // then we should keep going
                if (action != callback.action) {
                    continue;
                }

                // if this is a keypress event and the meta key and control key
                // are not pressed that means that we need to only look at the
                // character, otherwise check the modifiers as well
                //
                // chrome will not fire a keypress if meta or control is down
                // safari will fire a keypress if meta or meta+shift is down
                // firefox will fire a keypress if meta or control is down
                if ((action == 'keypress' && !e.metaKey && !e.ctrlKey) || _modifiersMatch(modifiers, callback.modifiers)) {

                    // when you bind a combination or sequence a second time it
                    // should overwrite the first one.  if a sequenceName or
                    // combination is specified in this call it does just that
                    //
                    // @todo make deleting its own method?
                    var deleteCombo = !sequenceName && callback.combo == combination;
                    var deleteSequence = sequenceName && callback.seq == sequenceName && callback.level == level;
                    if (deleteCombo || deleteSequence) {
                        self._callbacks[character].splice(i, 1);
                    }

                    matches.push(callback);
                }
            }

            return matches;
        }

        /**
         * actually calls the callback function
         *
         * if your callback function returns false this will use the jquery
         * convention - prevent default and stop propogation on the event
         *
         * @param {Function} callback
         * @param {Event} e
         * @returns void
         */
        function _fireCallback(callback, e, combo, sequence) {

            // if this event should not happen stop here
            if (self.stopCallback(e, e.target || e.srcElement, combo, sequence)) {
                return;
            }

            if (callback(e, combo) === false) {
                _preventDefault(e);
                _stopPropagation(e);
            }
        }

        /**
         * handles a character key event
         *
         * @param {string} character
         * @param {Array} modifiers
         * @param {Event} e
         * @returns void
         */
        self._handleKey = function(character, modifiers, e) {

            // while a rebinding session is active this instance's keyboard
            // commands (legacy bind() and managed commands alike) must not run;
            // the session's own real-event recorder collects the keys instead.
            // a different Mousetrap instance bound to another element is not
            // affected because it has its own closure and session state.
            if (self._rebindSession && self._rebindSession.active) {
                return;
            }

            var callbacks = _getMatches(character, modifiers, e);
            var i;
            var doNotReset = {};
            var maxLevel = 0;
            var processedSequenceCallback = false;

            // Calculate the maxLevel for sequences so we can only execute the longest callback sequence
            for (i = 0; i < callbacks.length; ++i) {
                if (callbacks[i].seq) {
                    maxLevel = Math.max(maxLevel, callbacks[i].level);
                }
            }

            // loop through matching callbacks for this key event
            for (i = 0; i < callbacks.length; ++i) {

                // fire for all sequence callbacks
                // this is because if for example you have multiple sequences
                // bound such as "g i" and "g t" they both need to fire the
                // callback for matching g cause otherwise you can only ever
                // match the first one
                if (callbacks[i].seq) {

                    // only fire callbacks for the maxLevel to prevent
                    // subsequences from also firing
                    //
                    // for example 'a option b' should not cause 'option b' to fire
                    // even though 'option b' is part of the other sequence
                    //
                    // any sequences that do not match here will be discarded
                    // below by the _resetSequences call
                    if (callbacks[i].level != maxLevel) {
                        continue;
                    }

                    processedSequenceCallback = true;

                    // keep a list of which sequences were matches for later
                    doNotReset[callbacks[i].seq] = 1;
                    _fireCallback(callbacks[i].callback, e, callbacks[i].combo, callbacks[i].seq);
                    continue;
                }

                // if there were no sequence matches but we are still here
                // that means this is a regular match so we should fire that
                if (!processedSequenceCallback) {
                    _fireCallback(callbacks[i].callback, e, callbacks[i].combo);
                }
            }

            // if the key you pressed matches the type of sequence without
            // being a modifier (ie "keyup" or "keypress") then we should
            // reset all sequences that were not matched by this event
            //
            // this is so, for example, if you have the sequence "h a t" and you
            // type "h e a r t" it does not match.  in this case the "e" will
            // cause the sequence to reset
            //
            // modifier keys are ignored because you can have a sequence
            // that contains modifiers such as "enter ctrl+space" and in most
            // cases the modifier key will be pressed before the next key
            //
            // also if you have a sequence such as "ctrl+b a" then pressing the
            // "b" key will trigger a "keypress" and a "keydown"
            //
            // the "keydown" is expected when there is a modifier, but the
            // "keypress" ends up matching the _nextExpectedAction since it occurs
            // after and that causes the sequence to reset
            //
            // we ignore keypresses in a sequence that directly follow a keydown
            // for the same character
            var ignoreThisKeypress = e.type == 'keypress' && _ignoreNextKeypress;
            if (e.type == _nextExpectedAction && !_isModifier(character) && !ignoreThisKeypress) {
                _resetSequences(doNotReset);
            }

            _ignoreNextKeypress = processedSequenceCallback && e.type == 'keydown';
        };

        /**
         * handles a keydown event
         *
         * @param {Event} e
         * @returns void
         */
        function _handleKeyEvent(e) {

            // normalize e.which for key events
            // @see http://stackoverflow.com/questions/4285627/javascript-keycode-vs-charcode-utter-confusion
            if (typeof e.which !== 'number') {
                e.which = e.keyCode;
            }

            var character = _characterFromEvent(e);

            // no character found then stop
            if (!character) {
                return;
            }

            // need to use === for the character check because the character can be 0
            if (e.type == 'keyup' && _ignoreNextKeyup === character) {
                _ignoreNextKeyup = false;
                return;
            }

            self.handleKey(character, _eventModifiers(e), e);
        }

        /**
         * called to set a 1 second timeout on the specified sequence
         *
         * this is so after each key press in the sequence you have 1 second
         * to press the next key before you have to start over
         *
         * @returns void
         */
        function _resetSequenceTimer() {
            clearTimeout(_resetTimer);
            _resetTimer = setTimeout(_resetSequences, 1000);
        }

        /**
         * binds a key sequence to an event
         *
         * @param {string} combo - combo specified in bind call
         * @param {Array} keys
         * @param {Function} callback
         * @param {string=} action
         * @returns void
         */
        function _bindSequence(combo, keys, callback, action) {

            // start off by adding a sequence level record for this combination
            // and setting the level to 0
            _sequenceLevels[combo] = 0;

            /**
             * callback to increase the sequence level for this sequence and reset
             * all other sequences that were active
             *
             * @param {string} nextAction
             * @returns {Function}
             */
            function _increaseSequence(nextAction) {
                return function() {
                    _nextExpectedAction = nextAction;
                    ++_sequenceLevels[combo];
                    _resetSequenceTimer();
                };
            }

            /**
             * wraps the specified callback inside of another function in order
             * to reset all sequence counters as soon as this sequence is done
             *
             * @param {Event} e
             * @returns void
             */
            function _callbackAndReset(e) {
                _fireCallback(callback, e, combo);

                // we should ignore the next key up if the action is key down
                // or keypress.  this is so if you finish a sequence and
                // release the key the final key will not trigger a keyup
                if (action !== 'keyup') {
                    _ignoreNextKeyup = _characterFromEvent(e);
                }

                // weird race condition if a sequence ends with the key
                // another sequence begins with
                setTimeout(_resetSequences, 10);
            }

            // loop through keys one at a time and bind the appropriate callback
            // function.  for any key leading up to the final one it should
            // increase the sequence. after the final, it should reset all sequences
            //
            // if an action is specified in the original bind call then that will
            // be used throughout.  otherwise we will pass the action that the
            // next key in the sequence should match.  this allows a sequence
            // to mix and match keypress and keydown events depending on which
            // ones are better suited to the key provided
            for (var i = 0; i < keys.length; ++i) {
                var isFinal = i + 1 === keys.length;
                var wrappedCallback = isFinal ? _callbackAndReset : _increaseSequence(action || _getKeyInfo(keys[i + 1]).action);
                _bindSingle(keys[i], wrappedCallback, action, combo, i);
            }
        }

        /**
         * binds a single keyboard combination
         *
         * @param {string} combination
         * @param {Function} callback
         * @param {string=} action
         * @param {string=} sequenceName - name of sequence if part of sequence
         * @param {number=} level - what part of the sequence the command is
         * @returns void
         */
        function _bindSingle(combination, callback, action, sequenceName, level) {

            // store a direct mapped reference for use with Mousetrap.trigger
            self._directMap[combination + ':' + action] = callback;

            // make sure multiple spaces in a row become a single space
            combination = combination.replace(/\s+/g, ' ');

            var sequence = combination.split(' ');
            var info;

            // if this pattern is a sequence of keys then run through this method
            // to reprocess each pattern one key at a time
            if (sequence.length > 1) {
                _bindSequence(combination, sequence, callback, action);
                return;
            }

            info = _getKeyInfo(combination, action);

            // make sure to initialize array if this is the first time
            // a callback is added for this key
            self._callbacks[info.key] = self._callbacks[info.key] || [];

            // remove an existing match if there is one
            _getMatches(info.key, info.modifiers, {type: info.action}, sequenceName, combination, level);

            // add this call back to the array
            // if it is a sequence put it at the beginning
            // if not put it at the end
            //
            // this is important because the way these are processed expects
            // the sequence ones to come first
            self._callbacks[info.key][sequenceName ? 'unshift' : 'push']({
                callback: callback,
                modifiers: info.modifiers,
                action: info.action,
                seq: sequenceName,
                level: level,
                combo: combination
            });
        }

        /**
         * binds multiple combinations to the same callback
         *
         * @param {Array} combinations
         * @param {Function} callback
         * @param {string|undefined} action
         * @returns void
         */
        self._bindMultiple = function(combinations, callback, action) {
            for (var i = 0; i < combinations.length; ++i) {
                _bindSingle(combinations[i], callback, action);
            }
        };

        // start!
        _addEvent(targetElement, 'keypress', _handleKeyEvent);
        _addEvent(targetElement, 'keydown', _handleKeyEvent);
        _addEvent(targetElement, 'keyup', _handleKeyEvent);
    }

    /**
     * binds an event to mousetrap
     *
     * can be a single key, a combination of keys separated with +,
     * an array of keys, or a sequence of keys separated by spaces
     *
     * be sure to list the modifier keys first to make sure that the
     * correct key ends up getting bound (the last key in the pattern)
     *
     * @param {string|Array} keys
     * @param {Function} callback
     * @param {string=} action - 'keypress', 'keydown', or 'keyup'
     * @returns void
     */
    Mousetrap.prototype.bind = function(keys, callback, action) {
        var self = this;
        keys = keys instanceof Array ? keys : [keys];
        self._bindMultiple.call(self, keys, callback, action);
        return self;
    };

    /**
     * unbinds an event to mousetrap
     *
     * the unbinding sets the callback function of the specified key combo
     * to an empty function and deletes the corresponding key in the
     * _directMap dict.
     *
     * TODO: actually remove this from the _callbacks dictionary instead
     * of binding an empty function
     *
     * the keycombo+action has to be exactly the same as
     * it was defined in the bind method
     *
     * @param {string|Array} keys
     * @param {string} action
     * @returns void
     */
    Mousetrap.prototype.unbind = function(keys, action) {
        var self = this;
        return self.bind.call(self, keys, function() {}, action);
    };

    /**
     * triggers an event that has already been bound
     *
     * @param {string} keys
     * @param {string=} action
     * @returns void
     */
    Mousetrap.prototype.trigger = function(keys, action) {
        var self = this;

        // rebinding sessions suppress programmatic triggers on this instance
        // as well as real key commands; the notification of a successful
        // commit runs only after the session has been torn down.
        if (self._rebindSession && self._rebindSession.active) {
            return self;
        }

        if (self._directMap[keys + ':' + action]) {
            self._directMap[keys + ':' + action]({}, keys);
        }
        return self;
    };

    Mousetrap.prototype.reset = function() {
        var self = this;

        // resetting the instance ends any active rebinding session exactly
        // like focus loss / window blur do
        if (self._rebindSession) {
            var resetSession = self._rebindSession;
            self._teardownRebindSession(resetSession);
            resetSession.active = false;
            resetSession.ended = true;
            self._rebindSession = null;
            if (typeof resetSession.options.onEnd === 'function') {
                resetSession.options.onEnd('reset', { id: resetSession.commandId });
            }
        }

        self._callbacks = {};
        self._directMap = {};
        self._commands = {};
        self._commandComboIndex = {};
        self._commandRegistryVersion = 0;
        return self;
    };

    /* =====================================================================
     * Stable command IDs, binding queries and rebinding sessions
     * ===================================================================== */

    /**
     * returns a shallow snapshot of a managed command (safe for UI rendering)
     *
     * @param {Object} command
     * @return {Object}
     */
    function _commandSnapshot(command) {
        return {
            id: command.id,
            combo: command.canonical,
            canonical: command.canonical,
            label: command.label
        };
    }

    /**
     * rebuilds the canonical combo -> command id index from the registry
     *
     * @returns void
     */
    Mousetrap.prototype._rebuildCommandComboIndex = function() {
        var self = this;
        var index = {};
        for (var id in self._commands) {
            if (self._commands.hasOwnProperty(id)) {
                index[self._commands[id].canonical] = id;
            }
        }
        self._commandComboIndex = index;
    };

    /**
     * removes the engine binding (callback bucket entry and direct map entry)
     * owned by a managed command wrapper for a specific canonical combo
     *
     * @param {Object} command
     * @param {string} canonical
     * @returns void
     */
    Mousetrap.prototype._removeCommandEngineBinding = function(command, canonical) {
        var self = this;
        var info = _getKeyInfo(canonical);
        var list = self._callbacks[info.key];
        var i;

        if (list) {
            for (i = list.length - 1; i >= 0; --i) {
                if (list[i].callback === command.wrapper) {
                    list.splice(i, 1);
                }
            }
        }

        delete self._directMap[canonical + ':' + undefined];
    };

    /**
     * creates the stable execute wrapper for a command.  The wrapper always
     * dispatches through the command's current callback looked up by id, so
     * when two commands exchange combos their callbacks keep following their
     * original ids.
     *
     * @param {string} id
     * @return {Function}
     */
    Mousetrap.prototype._createCommandWrapper = function(id) {
        var self = this;
        var wrapper = function(e, combo) {
            var command = self._commands[id];
            if (!command || typeof command.callback !== 'function') {
                return;
            }
            return command.callback(e, combo, { id: id, combo: command.canonical });
        };
        wrapper._rebindCommandId = id;
        return wrapper;
    };

    /**
     * registers a whole group of commands atomically.
     *
     * Every command needs a stable unique id, one single-segment combination
     * (exactly one non-modifier key, Mousetrap names/aliases/modifiers) and an
     * execute callback.  If any item has a duplicate id (within the batch or
     * against an existing command), an equivalent combination or an illegal
     * combination the entire batch is rejected and nothing is registered.
     *
     * @param {Array<{id: string, combo: string, callback: Function, label?: string}>} commands
     * @return {Mousetrap} this instance
     * @throws {Error} with .code "duplicate-id" | "duplicate-combo" | "invalid-combo" | "invalid-command"
     */
    Mousetrap.prototype.registerCommands = function(commands) {
        var self = this;

        if (!(commands instanceof Array)) {
            throw _rebindError('invalid-command', 'registerCommands expects an array of command descriptors');
        }

        var draft = {};
        var draftIndex = {};
        var i;
        var descriptor;
        var id;
        var parsed;
        var ownerId;

        // ---- validate the complete batch before touching any state ----
        for (i = 0; i < commands.length; ++i) {
            descriptor = commands[i] || {};
            id = descriptor.id;

            if (typeof id !== 'string' || !id.length) {
                throw _rebindError('invalid-command', 'Every command needs a non-empty string id', { index: i });
            }

            if (draft[id] || self._commands[id]) {
                throw _rebindError('duplicate-id', 'Duplicate command id "' + id + '" - the whole registration group was rejected', { id: id });
            }

            if (typeof descriptor.callback !== 'function') {
                throw _rebindError('invalid-command', 'Command "' + id + '" needs an execute callback function', { id: id });
            }

            parsed = _parseManagedCombo(descriptor.combo);

            ownerId = draftIndex[parsed.canonical] || self._commandComboIndex[parsed.canonical];
            if (ownerId) {
                throw _rebindError('duplicate-combo', 'Combination "' + descriptor.combo + '" normalizes to "' + parsed.canonical + '" which is already owned by command "' + ownerId + '" - the whole registration group was rejected', {
                    id: id,
                    combo: parsed.canonical,
                    owner: ownerId
                });
            }

            draft[id] = {
                id: id,
                canonical: parsed.canonical,
                combo: parsed.canonical,
                label: descriptor.label || _rebindComboLabel(parsed.canonical),
                callback: descriptor.callback,
                wrapper: null
            };
            draftIndex[parsed.canonical] = id;
        }

        // ---- commit the validated group ----
        for (id in draft) {
            if (!draft.hasOwnProperty(id)) {
                continue;
            }
            var command = draft[id];
            command.wrapper = self._createCommandWrapper(id);
            self._commands[id] = command;

            // managed combos are arranged through the same engine as legacy
            // bind() calls so real events and trigger() see the mapping
            self.bind(command.canonical, command.wrapper);
        }

        self._rebuildCommandComboIndex();
        self._commandRegistryVersion++;
        return self;
    };

    /**
     * returns all registered command snapshots in registration order
     *
     * @return {Array<Object>}
     */
    Mousetrap.prototype.getCommands = function() {
        var self = this;
        var result = [];
        for (var id in self._commands) {
            if (self._commands.hasOwnProperty(id)) {
                result.push(_commandSnapshot(self._commands[id]));
            }
        }
        return result;
    };

    /**
     * returns a command snapshot by stable id, or null when unknown
     *
     * @param {string} id
     * @return {Object|null}
     */
    Mousetrap.prototype.getCommand = function(id) {
        var self = this;
        return self._commands[id] ? _commandSnapshot(self._commands[id]) : null;
    };

    /**
     * queries the canonical combination currently bound to a command id
     *
     * @param {string} id
     * @return {string|null}
     */
    Mousetrap.prototype.getBinding = function(id) {
        var self = this;
        return self._commands[id] ? self._commands[id].canonical : null;
    };

    /**
     * queries the stable id of the managed command owning a combination.
     * The lookup normalizes the input first so equivalent spellings match.
     *
     * @param {string} combination
     * @return {string|null}
     */
    Mousetrap.prototype.getBindingOwner = function(combination) {
        var self = this;
        try {
            var parsed = _parseManagedCombo(combination);
            return self._commandComboIndex[parsed.canonical] || null;
        } catch (error) {
            return null;
        }
    };

    /**
     * updates a single command's binding through a validated setting operation.
     * Successful updates bump the registry version and invalidate candidates
     * published by an active session; failed validation changes nothing.
     *
     * @param {string} id
     * @param {string} combination
     * @return {{ok: boolean, id: string, combo: string, version: number}}
     * @throws {Error} code "unknown-command" | "invalid-combo" | "duplicate-combo"
     */
    Mousetrap.prototype.setCommandBinding = function(id, combination) {
        var self = this;
        var command = self._commands[id];

        if (!command) {
            throw _rebindError('unknown-command', 'Unknown command id "' + id + '"', { id: id });
        }

        var parsed = _parseManagedCombo(combination);
        var ownerId = self._commandComboIndex[parsed.canonical];
        if (ownerId && ownerId !== id) {
            throw _rebindError('duplicate-combo', 'Combination "' + parsed.canonical + '" is already owned by command "' + ownerId + '"', {
                id: id,
                combo: parsed.canonical,
                owner: ownerId
            });
        }

        if (parsed.canonical === command.canonical) {
            return { ok: true, id: id, combo: command.canonical, version: self._commandRegistryVersion, unchanged: true };
        }

        self._removeCommandEngineBinding(command, command.canonical);

        command.canonical = parsed.canonical;
        command.combo = parsed.canonical;
        command.label = _rebindComboLabel(parsed.canonical);

        self.bind(command.canonical, command.wrapper);
        self._rebuildCommandComboIndex();
        self._commandRegistryVersion++;

        return { ok: true, id: id, combo: command.canonical, version: self._commandRegistryVersion };
    };

    /**
     * recomputes the conflict information of the session's current candidate
     * against the live registry (used when a stale confirmation is rejected)
     *
     * @param {Object} session
     * @returns void
     */
    Mousetrap.prototype._refreshRebindCandidate = function(session) {
        var self = this;
        if (!session.candidate) {
            return;
        }
        var ownerId = self._commandComboIndex[session.candidate.combo] || null;
        session.candidate.conflict = ownerId ? {
            id: ownerId,
            combo: session.candidate.combo,
            label: self._commands[ownerId] ? self._commands[ownerId].label : _rebindComboLabel(session.candidate.combo)
        } : null;
    };

    /**
     * removes all DOM listeners of a session and releases its suspension.
     * Safe to call more than once.
     *
     * @param {Object} session
     * @returns void
     */
    Mousetrap.prototype._teardownRebindSession = function(session) {
        var self = this;
        var i;

        if (session._listeners) {
            for (i = 0; i < session._listeners.length; ++i) {
                var entry = session._listeners[i];
                if (entry.target.removeEventListener) {
                    entry.target.removeEventListener(entry.type, entry.handler, false);
                } else if (entry.target.detachEvent) {
                    entry.target.detachEvent('on' + entry.type, entry.handler);
                }
            }
            session._listeners = [];
        }

        // restore the pause state the instance had before the session.  the
        // pause plugin stores this same flag on the instance.
        self.paused = session._previousPaused;

        if (self._rebindSession === session) {
            self._rebindSession = null;
        }
    };

    /**
     * ends a session without committing (cancel / focus loss / window blur /
     * reset / replacement by a new session)
     *
     * @param {Object} session
     * @param {string} reason
     * @returns {Object} result
     */
    Mousetrap.prototype._endRebindSession = function(session, reason) {
        var self = this;
        if (!session || session.ended) {
            return { ok: false, reason: 'ended' };
        }

        self._teardownRebindSession(session);
        session.active = false;
        session.ended = true;

        if (typeof session.options.onEnd === 'function') {
            session.options.onEnd(reason, { id: session.commandId, session: session });
        }

        return { ok: true, canceled: true, reason: reason, id: session.commandId };
    };

    /**
     * validates and applies a confirmation.  without swap an occupied candidate
     * only reports the conflict; with swap:true both commands exchange their
     * combinations atomically while their callbacks stay bound to their ids.
     *
     * @param {Object} session
     * @param {Object=} options
     * @return {Object} result
     */
    Mousetrap.prototype._confirmRebindSession = function(session, options) {
        var self = this;
        options = options || {};

        if (!session || session.ended) {
            return { ok: false, reason: 'ended' };
        }

        var candidate = session.candidate;
        if (!candidate) {
            return { ok: false, reason: 'no-candidate' };
        }

        // any successful registry update (including an update that moved the
        // binding away and back) invalidates the candidate token
        if (candidate.version !== self._commandRegistryVersion) {
            self._refreshRebindCandidate(session);
            return {
                ok: false,
                reason: 'stale',
                stale: true,
                conflict: session.candidate.conflict,
                candidate: session.candidate
            };
        }

        var targetId = session.commandId;
        var target = self._commands[targetId];
        if (!target) {
            self._endRebindSession(session, 'error');
            return { ok: false, reason: 'unknown-command' };
        }

        var nextCanonical = candidate.combo;
        var occupantId = self._commandComboIndex[nextCanonical] || null;

        if (occupantId && occupantId !== targetId && !options.swap) {
            // ordinary confirmation only reports the conflict, nothing changes
            return {
                ok: false,
                reason: 'conflict',
                conflict: { id: occupantId, combo: nextCanonical }
            };
        }

        var swapInfo = null;
        var previousCombo = target.canonical;

        if (occupantId && occupantId !== targetId && options.swap) {
            var other = self._commands[occupantId];

            // remove both old engine bindings first, then rebind both sides so
            // the exchange is atomic from the engine's point of view
            self._removeCommandEngineBinding(target, target.canonical);
            self._removeCommandEngineBinding(other, other.canonical);

            var targetOld = target.canonical;
            var otherOld = other.canonical;

            target.canonical = otherOld;
            target.combo = otherOld;
            target.label = _rebindComboLabel(otherOld);

            other.canonical = targetOld;
            other.combo = targetOld;
            other.label = _rebindComboLabel(targetOld);

            self.bind(target.canonical, target.wrapper);
            self.bind(other.canonical, other.wrapper);

            var swappedCombos = {};
            swappedCombos[targetId] = target.canonical;
            swappedCombos[occupantId] = other.canonical;
            swapInfo = { a: targetId, b: occupantId, combos: swappedCombos };
        } else if (target.canonical !== nextCanonical) {
            self._removeCommandEngineBinding(target, target.canonical);

            target.canonical = nextCanonical;
            target.combo = nextCanonical;
            target.label = _rebindComboLabel(nextCanonical);

            self.bind(nextCanonical, target.wrapper);
        }

        self._rebuildCommandComboIndex();
        self._commandRegistryVersion++;

        // a commit must also drop sequence progress that was waiting before the
        // commit (e.g. the first key of a legacy "g t" sequence).  legacy
        // bindings themselves are preserved - reset() is deliberately not used.
        self._clearSequenceProgress();

        var mappings = {};
        for (var id in self._commands) {
            if (self._commands.hasOwnProperty(id)) {
                mappings[id] = self._commands[id].canonical;
            }
        }

        // end recording (detach listeners, release suspension and restore the
        // previous pause state) BEFORE the success notification so that queries
        // and trigger() inside the notification already see the new mappings
        self._teardownRebindSession(session);
        session.active = false;
        session.ended = true;

        var result = {
            ok: true,
            committed: true,
            id: targetId,
            combo: target.canonical,
            previousCombo: previousCombo,
            swap: swapInfo,
            mappings: mappings,
            version: self._commandRegistryVersion
        };

        // exactly one success notification per commit; starting a new session
        // from inside this callback is supported because teardown is complete
        if (typeof session.options.onCommit === 'function') {
            session.options.onCommit(result);
        }
        if (typeof session.options.onEnd === 'function') {
            session.options.onEnd('committed', result);
        }

        return result;
    };

    /**
     * starts a rebinding session for one registered command.
     *
     * The session listens to real keydown/keyup events on the target area
     * (defaults to the element this Mousetrap instance was constructed with).
     * A candidate is published only after every key of a pressed group has been
     * released; OS repeats are coalesced, modifier-only groups and groups with
     * more than one non-modifier key produce no candidate.  Escape cancels,
     * composition input is ignored until composition ends and a composition
     * start discards the group being collected.  Focus leaving the area,
     * window blur and instance reset end the session; moving focus between
     * buttons inside the area does not.
     *
     * @param {string} commandId
     * @param {Object=} options - { area, focusArea, onCandidate, onCommit, onEnd }
     * @return {Object} session handle with candidate/active/confirm/cancel/refreshConflict
     * @throws {Error} code "unknown-command" when the id is not registered
     */
    Mousetrap.prototype.startRebindSession = function(commandId, options) {
        var self = this;
        options = options || {};

        var command = self._commands[commandId];
        if (!command) {
            throw _rebindError('unknown-command', 'Cannot start a rebinding session for unknown command id "' + commandId + '"', { id: commandId });
        }

        // only one session per instance; replacing an active one ends it quietly
        if (self._rebindSession && self._rebindSession.active) {
            self._endRebindSession(self._rebindSession, 'replaced');
        }

        var area = options.area || self.target;
        var focusArea = options.focusArea || area;
        var win = window;

        var session = {
            id: 'rebind-' + commandId + '-' + (self._commandRegistryVersion) + '-' + Date.now(),
            commandId: commandId,
            options: options,
            area: area,
            focusArea: focusArea,
            active: true,
            ended: false,
            candidate: null,
            // distinct key names accumulated in the current press group
            groupKeys: {},
            // key names currently physically held down
            held: {},
            composing: false,
            _listeners: [],
            _previousPaused: !!self.paused
        };

        self._rebindSession = session;

        // cooperate with the pause plugin's flag: sessions force the instance
        // into the paused state and restore the prior value on exit
        self.paused = true;

        function track(target, type, handler) {
            _addEvent(target, type, handler);
            session._listeners.push({ target: target, type: type, handler: handler });
        }

        function eventCharacter(e) {
            if (typeof e.which !== 'number') {
                e.which = e.keyCode;
            }
            return _characterFromEvent(e);
        }

        function heldCount() {
            var count = 0;
            for (var name in session.held) {
                if (session.held.hasOwnProperty(name)) {
                    count++;
                }
            }
            return count;
        }

        function hasModifierHeld() {
            for (var heldName in session.held) {
                if (session.held.hasOwnProperty(heldName) && _isModifier(heldName)) {
                    return true;
                }
            }
            return false;
        }

        function discardGroup() {
            session.groupKeys = {};
            session.held = {};
        }

        function publishGroup() {
            var names = [];
            for (var n in session.groupKeys) {
                if (session.groupKeys.hasOwnProperty(n)) {
                    names.push(n);
                }
            }

            // a new group starts from a clean slate regardless of outcome
            session.groupKeys = {};
            session.held = {};

            var modifiers = [];
            var mainKeys = [];
            var i;

            for (i = 0; i < names.length; ++i) {
                if (_isModifier(names[i])) {
                    if (modifiers.indexOf(names[i]) === -1) {
                        modifiers.push(names[i]);
                    }
                } else {
                    mainKeys.push(names[i]);
                }
            }

            // only modifiers pressed -> no candidate
            if (mainKeys.length === 0) {
                return;
            }

            // more than one non-modifier key in the group (overlapping presses
            // or an ambiguous burst) -> discard this group
            if (mainKeys.length > 1) {
                return;
            }

            modifiers.sort(function(a, b) {
                return (_REBIND_MODIFIER_ORDER[a] || 99) - (_REBIND_MODIFIER_ORDER[b] || 99);
            });

            var recorded = modifiers.length ? modifiers.join('+') + '+' + mainKeys[0] : mainKeys[0];

            var parsed;
            try {
                parsed = _parseManagedCombo(recorded);
            } catch (error) {
                return;
            }

            var ownerId = self._commandComboIndex[parsed.canonical] || null;
            session.candidate = {
                combo: parsed.canonical,
                label: _rebindComboLabel(parsed.canonical),
                version: self._commandRegistryVersion,
                conflict: ownerId ? {
                    id: ownerId,
                    combo: parsed.canonical,
                    label: self._commands[ownerId] ? self._commands[ownerId].label : _rebindComboLabel(parsed.canonical)
                } : null
            };

            if (typeof options.onCandidate === 'function') {
                options.onCandidate(session.candidate);
            }
        }

        function onKeyDown(e) {
            if (!session.active || self._rebindSession !== session) {
                return;
            }

            // composition (IME) input is never collected until it ends, and an
            // in-progress group is discarded when composition starts
            if (session.composing || e.isComposing) {
                return;
            }

            var name = eventCharacter(e);
            if (!name) {
                return;
            }

            // bare Escape cancels the session; Escape combined with modifiers
            // is still a valid single non-modifier key candidate
            if (name === 'esc' && !hasModifierHeld()) {
                _preventDefault(e);
                self._endRebindSession(session, 'escape');
                return;
            }

            // OS key repeat and duplicate down events must not split a group
            if (e.repeat || session.held[name]) {
                session.held[name] = true;
                _preventDefault(e);
                return;
            }

            session.held[name] = true;
            session.groupKeys[name] = true;
            _preventDefault(e);
        }

        function onKeyUp(e) {
            if (!session.active || self._rebindSession !== session) {
                return;
            }

            if (session.composing || e.isComposing) {
                return;
            }

            var name = eventCharacter(e);
            if (!name) {
                return;
            }

            delete session.held[name];

            // publish only once every key of the group has been lifted
            if (heldCount() === 0) {
                publishGroup();
            }
        }

        function onCompositionStart() {
            if (!session.active || self._rebindSession !== session) {
                return;
            }
            session.composing = true;
            discardGroup();
        }

        function onCompositionEnd() {
            session.composing = false;
        }

        function onFocusOut(e) {
            if (!session.active || self._rebindSession !== session) {
                return;
            }
            var related = e.relatedTarget || null;

            // moving focus between buttons / elements inside the recording
            // area must not cancel
            if (related && _belongsTo(related, session.focusArea)) {
                return;
            }

            self._endRebindSession(session, 'focus-out');
        }

        function onWindowBlur() {
            if (!session.active || self._rebindSession !== session) {
                return;
            }
            self._endRebindSession(session, 'window-blur');
        }

        track(area, 'keydown', onKeyDown);
        track(area, 'keyup', onKeyUp);
        track(area, 'compositionstart', onCompositionStart);
        track(area, 'compositionend', onCompositionEnd);
        track(area, 'focusout', onFocusOut);
        if (win && win.addEventListener) {
            track(win, 'blur', onWindowBlur);
        }

        session.confirm = function(confirmOptions) {
            return self._confirmRebindSession(session, confirmOptions);
        };
        session.confirmSwap = function() {
            return self._confirmRebindSession(session, { swap: true });
        };
        session.cancel = function() {
            return self._endRebindSession(session, 'cancel');
        };
        session.refreshConflict = function() {
            self._refreshRebindCandidate(session);
            return session.candidate;
        };

        return session;
    };

    /**
     * cancels the active rebinding session on this instance, if any
     *
     * @return {Object}
     */
    Mousetrap.prototype.cancelRebindSession = function() {
        var self = this;
        if (!self._rebindSession) {
            return { ok: false, reason: 'no-session' };
        }
        return self._endRebindSession(self._rebindSession, 'cancel');
    };

    /**
     * returns the active session handle or null
     *
     * @return {Object|null}
     */
    Mousetrap.prototype.getRebindSession = function() {
        var self = this;
        return self._rebindSession && self._rebindSession.active ? self._rebindSession : null;
    };

    /**
     * returns the current managed registry version (increments on every
     * successful registration / update / commit)
     *
     * @return {number}
     */
    Mousetrap.prototype.getCommandRegistryVersion = function() {
        return this._commandRegistryVersion;
    };

    /**
     * should we stop this event before firing off callbacks
     *
     * @param {Event} e
     * @param {Element} element
     * @return {boolean}
     */
    Mousetrap.prototype.stopCallback = function(e, element) {
        var self = this;

        // if the element has the class "mousetrap" then no need to stop
        if ((' ' + element.className + ' ').indexOf(' mousetrap ') > -1) {
            return false;
        }

        if (_belongsTo(element, self.target)) {
            return false;
        }

        // Events originating from a shadow DOM are re-targetted and `e.target` is the shadow host,
        // not the initial event target in the shadow tree. Note that not all events cross the
        // shadow boundary.
        // For shadow trees with `mode: 'open'`, the initial event target is the first element in
        // the event’s composed path. For shadow trees with `mode: 'closed'`, the initial event
        // target cannot be obtained.
        if ('composedPath' in e && typeof e.composedPath === 'function') {
            // For open shadow trees, update `element` so that the following check works.
            var initialEventTarget = e.composedPath()[0];
            if (initialEventTarget !== e.target) {
                element = initialEventTarget;
            }
        }

        // stop for input, select, and textarea
        return element.tagName == 'INPUT' || element.tagName == 'SELECT' || element.tagName == 'TEXTAREA' || element.isContentEditable;
    };

    /**
     * exposes _handleKey publicly so it can be overwritten by extensions
     */
    Mousetrap.prototype.handleKey = function() {
        var self = this;
        return self._handleKey.apply(self, arguments);
    };

    /**
     * allow custom key mappings
     */
    Mousetrap.addKeycodes = function(object) {
        for (var key in object) {
            if (object.hasOwnProperty(key)) {
                _MAP[key] = object[key];
            }
        }
        _REVERSE_MAP = null;
    };

    /**
     * Init the global mousetrap functions
     *
     * This method is needed to allow the global mousetrap functions to work
     * now that mousetrap is a constructor function.
     */
    Mousetrap.init = function() {
        var documentMousetrap = Mousetrap(document);
        for (var method in documentMousetrap) {
            if (method.charAt(0) !== '_') {
                Mousetrap[method] = (function(method) {
                    return function() {
                        return documentMousetrap[method].apply(documentMousetrap, arguments);
                    };
                } (method));
            }
        }
    };

    Mousetrap.init();

    // expose mousetrap to the global object
    window.Mousetrap = Mousetrap;

    // expose as a common js module
    if (typeof module !== 'undefined' && module.exports) {
        module.exports = Mousetrap;
    }

    // expose mousetrap as an AMD module
    if (typeof define === 'function' && define.amd) {
        define(function() {
            return Mousetrap;
        });
    }
}) (typeof window !== 'undefined' ? window : null, typeof  window !== 'undefined' ? document : null);
