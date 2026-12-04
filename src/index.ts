import {
  KeyCodeInfo,
  HotkeysEvent,
  UnbindInfo,
  HotkeysOptions,
  KeyHandler,
  HotkeysInterface,
  SetScope,
  GetScope,
  GetPressedKeyCodes,
  GetPressedKeyString,
  GetAllKeyCodes,
  Filter,
  IsPressed,
  DeleteScope,
  Unbind,
  HotkeysAPI,
  HotkeysInstance,
  NoConflict,
} from './types';
import { addEvent, removeEvent, getMods, getKeys, compareArray, getLayoutIndependentKeyCode } from './utils';
import { _keyMap, _modifier, modifierMap } from './var';

/** Default hotkey scope */
const DEFAULT_SCOPE = 'all';

interface ElementListenerEntry {
  keydownListener: EventListener;
  keyupListenr: EventListener;
  capture: boolean;
}

interface WindowCleanupEntry {
  listener: EventListener;
  capture: boolean;
}

interface FullscreenListenerEntry {
  fullscreen: EventListener;
  webkit: EventListener;
}

/**
 * Every runtime piece of state that used to live in module-level singletons
 * is held here, one record per hotkeys instance. Two instances (even on the
 * same Document) never share handlers, pressed keys, physical-key identity,
 * modifier flags, scope, filter slot or listener registrations.
 */
interface InstanceState {
  doc: Document | undefined;
  win: Window | undefined;
  /** When true, bound elements are validated against `doc` before any binding changes. */
  strictDocument: boolean;
  /** Map of registered hotkeys, keyed by the final key code. */
  handlers: Record<string | number, HotkeysEvent[]>;
  /** Record the pressed keys */
  downKeys: number[];
  /** Logical code captured for a physical `event.code` on its accepted keydown. */
  physicalKeyCodes: Map<string, number>;
  /** One event can reach several elements; each instance resolves it once. */
  resolvedEventKeys: WeakMap<KeyboardEvent, number>;
  /** Modifier key state: shift/alt/ctrl/meta key codes -> pressed. */
  mods: Record<number, boolean>;
  /** Current scope (defaults to 'all'). */
  scope: string;
  /** Map to record elements with bound events */
  elementEventMap: Map<HTMLElement | Document, ElementListenerEntry>;
  /** Window focus/blur cleanup listeners owned by this instance. */
  focusListeners: WindowCleanupEntry | null;
  /** Document fullscreen change cleanup listeners owned by this instance. */
  fullscreenListeners: FullscreenListenerEntry | null;
  /** Window afterprint cleanup listener owned by this instance. */
  printListener: EventListener | null;
  /** Whether dispose() has run; the instance rejects mutating calls afterwards. */
  disposed: boolean;
}

/** Return key code (static key tables are shared immutable lookup data). */
const code = (x: string): number =>
  _keyMap[x.toLowerCase()] ||
  _modifier[x.toLowerCase()] ||
  x.toUpperCase().charCodeAt(0);

const getKey = (x: number): string | undefined =>
  Object.keys(_keyMap).find((k) => _keyMap[k] === x);
const getModifier = (x: number): string | undefined =>
  Object.keys(_modifier).find((k) => _modifier[k] === x);

/** The built-in filter: ignore form controls and editable surfaces. */
const defaultFilter: Filter = (event) => {
  // Shadow DOM retargets event.target to the host; composedPath()[0] is the inner element when the root is open.
  const target = ((event.composedPath && event.composedPath()[0]) ||
    event.target ||
    event.srcElement) as HTMLElement;
  const { tagName } = target;
  let flag = true;
  const isInput =
    tagName === 'INPUT' &&
    ![
      'checkbox',
      'radio',
      'range',
      'button',
      'file',
      'reset',
      'submit',
      'color',
    ].includes((target as HTMLInputElement).type);
  // ignore: isContentEditable === 'true', <input> and <textarea> when readOnly state is false, <select>
  if (
    target.isContentEditable ||
    ((isInput || tagName === 'TEXTAREA' || tagName === 'SELECT') &&
      !(target as HTMLInputElement | HTMLTextAreaElement).readOnly)
  ) {
    flag = false;
  }
  return flag;
};

/**
 * Build a fully independent hotkeys callable backed by `doc`.
 *
 * The default export is created with the ambient document and keeps the
 * historical global/window behaviour (including the legacy permissive element
 * handling). `createHotkeys(document)` goes through the same factory with
 * `strictDocument` enabled and never touches any window global.
 */
function createInstance(doc?: Document, options: { strictDocument?: boolean } = {}): HotkeysInstance {
  const strictDocument = options.strictDocument === true;
  const ambientWindow: Window | undefined = typeof window !== 'undefined' ? window : undefined;
  const ambientDocument: Document | undefined = typeof document !== 'undefined' ? document : undefined;
  const stateDoc: Document | undefined = doc ?? ambientDocument;
  const stateWin: Window | undefined = stateDoc ? (stateDoc.defaultView ?? ambientWindow) : ambientWindow;

  const state: InstanceState = {
    doc: stateDoc,
    win: stateWin,
    strictDocument,
    handlers: {},
    downKeys: [],
    physicalKeyCodes: new Map<string, number>(),
    resolvedEventKeys: new WeakMap<KeyboardEvent, number>(),
    mods: {
      16: false,
      18: false,
      17: false,
      91: false,
    },
    scope: DEFAULT_SCOPE,
    elementEventMap: new Map<HTMLElement | Document, ElementListenerEntry>(),
    focusListeners: null,
    fullscreenListeners: null,
    printListener: null,
    disposed: false,
  };

  const disposedError = (method: string): Error =>
    new Error(
      `hotkeys-js: ${method}() was called on a disposed hotkeys instance; ` +
      'create a new instance with createHotkeys(document).'
    );

  const assertActive = (method: string): void => {
    if (state.disposed) throw disposedError(method);
  };

  /**
   * Validate that a binding element belongs to this instance's Document.
   * Cross-document elements (for example an element from a sibling iframe) are
   * rejected before any handler or listener is created.
   */
  function assertElementBelongsToDocument(element: HTMLElement | Document | undefined): void {
    if (!strictDocument || !state.doc || typeof element === 'undefined') return;
    if (element === state.doc) return;
    const ownerDocument = (element as Node).ownerDocument;
    if (ownerDocument !== state.doc) {
      throw new Error(
        'hotkeys-js: the element passed to the `element` option must belong to the Document ' +
        'that createHotkeys(document) was created with; cross-document elements are not allowed.'
      );
    }
  }

  /** Set or get the current scope (defaults to 'all') */
  const setScope: SetScope = (scope) => {
    assertActive('setScope');
    state.scope = scope || DEFAULT_SCOPE;
  };
  /** Get the current scope */
  const getScope: GetScope = () => {
    return state.scope || DEFAULT_SCOPE;
  };
  /** Get the key codes of the currently pressed keys */
  const getPressedKeyCodes: GetPressedKeyCodes = () => {
    return state.downKeys.slice(0);
  };

  const getPressedKeyString: GetPressedKeyString = () => {
    return state.downKeys.map(
      (c) => getKey(c) || getModifier(c) || String.fromCharCode(c)
    );
  };

  const getAllKeyCodes: GetAllKeyCodes = () => {
    const result: KeyCodeInfo[] = [];
    Object.keys(state.handlers).forEach((k) => {
      state.handlers[k].forEach(({ key, scope, mods, shortcut, splitKey }) => {
        result.push({
          scope,
          shortcut,
          mods,
          keys: key.split(splitKey).map((v) => code(v)),
        });
      });
    });
    return result;
  };

  /** Determine whether the pressed key matches a specific key, returns true or false */
  const isPressed: IsPressed = (keyCode) => {
    if (typeof keyCode === 'string') {
      keyCode = code(keyCode); // Convert to key code
    }
    return state.downKeys.indexOf(keyCode) !== -1;
  };

  /** Clear every stuck-key record and modifier flag (focus/fullscreen/print resets). */
  function clearStuckKeys(): void {
    state.downKeys = [];
    state.physicalKeyCodes.clear();
    for (const k in state.mods) {
      if (Object.prototype.hasOwnProperty.call(state.mods, k)) {
        state.mods[Number(k)] = false;
      }
    }
    for (const k in _modifier) {
      if (Object.prototype.hasOwnProperty.call(_modifier, k)) {
        (hotkeys as any)[k] = false;
      }
    }
  }

  /** Loop through and delete all handlers with the specified scope */
  const deleteScope: DeleteScope = (scope, newScope) => {
    // A disposed instance has no scopes left; cleanup-style calls stay safe.
    if (state.disposed) return;
    let handlers: HotkeysEvent[];
    let i: number;

    // If no scope is specified, get the current scope
    if (!scope) scope = getScope();

    for (const key in state.handlers) {
      if (Object.prototype.hasOwnProperty.call(state.handlers, key)) {
        handlers = state.handlers[key];
        for (i = 0; i < handlers.length; ) {
          if (handlers[i].scope === scope) {
            const deleteItems = handlers.splice(i, 1);
            deleteItems.forEach(({ element }) => removeKeyEvent(element));
          } else {
            i++;
          }
        }
      }
    }

    // If the current scope has been deleted, reset the scope to 'all'
    if (getScope() === scope) setScope(newScope || DEFAULT_SCOPE);
  };

  function clearPhysicalKeyCodes(): void {
    state.physicalKeyCodes.clear();
  }

  /**
   * Code used for both keydown and keyup.
   * An accepted keydown stores the code it actually tracked. Later events for
   * that physical key, including repeats, reuse it until keyup or a reset.
   * Without `event.code`, resolution stays on the event itself.
   */
  function eventKeyCode(event: KeyboardEvent): number {
    const cached = state.resolvedEventKeys.get(event);
    if (cached !== undefined) return cached;

    const physicalCode = event.code;
    const remembered = physicalCode ? state.physicalKeyCodes.get(physicalCode) : undefined;
    const key = remembered !== undefined
      ? remembered
      : getLayoutIndependentKeyCode(event, _keyMap, _modifier);
    state.resolvedEventKeys.set(event, key);
    return key;
  }

  /** Clear modifier keys */
  function clearModifier(event: KeyboardEvent): void {
    let key = eventKeyCode(event);

    if (event.key && event.key.toLowerCase() === 'capslock') {
      // Ensure that when capturing keystrokes in modern browsers,
      // uppercase and lowercase letters (such as R and r) return the same key value.
      // https://github.com/jaywcjlove/hotkeys-js/pull/514
      // https://developer.mozilla.org/en-US/docs/Web/API/KeyboardEvent/key
      key = code(event.key);
    }
    const i = state.downKeys.indexOf(key);

    // Remove the pressed key from the list
    if (i >= 0) {
      state.downKeys.splice(i, 1);
    }
    // Special handling for the command key: fix the issue where keyup only triggers once for command combos
    if (event.key && event.key.toLowerCase() === 'meta') {
      state.downKeys.splice(0, state.downKeys.length);
      // Other physical keys never receive keyup while command is held.
      clearPhysicalKeyCodes();
    } else if (event.code) {
      state.physicalKeyCodes.delete(event.code);
    }

    // Clear modifier keys: shiftKey, altKey, ctrlKey, (command || metaKey)
    if (key === 93 || key === 224) key = 91;
    if (key in state.mods) {
      state.mods[key] = false;

      // Reset the modifier key status to false on this instance's aliases
      for (const k in _modifier)
        if (_modifier[k] === key) (hotkeys as any)[k] = false;
    }
  }

  const unbind: Unbind = (
    keysInfo?: string | UnbindInfo | UnbindInfo[],
    ...args: any[]
  ): void => {
    // After dispose every listener and handler is already gone; unbind stays
    // callable (and repeatable) without throwing.
    if (state.disposed) return;
    // unbind(), unbind all keys
    if (typeof keysInfo === 'undefined') {
      Object.keys(state.handlers).forEach((key) => {
        if (Array.isArray(state.handlers[key])) {
          state.handlers[key].forEach((info) => eachUnbind(info));
        }
        delete state.handlers[key];
      });
      removeKeyEvent(null);
    } else if (Array.isArray(keysInfo)) {
      // support like : unbind([{key: 'ctrl+a', scope: 's1'}, {key: 'ctrl-a', scope: 's2', splitKey: '-'}])
      keysInfo.forEach((info) => {
        if (info.key) eachUnbind(info);
      });
    } else if (typeof keysInfo === 'object') {
      // support like unbind({key: 'ctrl+a, ctrl+b', scope:'abc'})
      if (keysInfo.key) eachUnbind(keysInfo);
    } else if (typeof keysInfo === 'string') {
      // support old method
      let [scope, method] = args;
      if (typeof scope === 'function') {
        method = scope;
        scope = '';
      }
      eachUnbind({
        key: keysInfo,
        scope,
        method,
        splitKey: '+',
      });
    }
  };

  /** Unbind hotkeys for a specific scope */
  const eachUnbind = ({
    key,
    scope,
    method,
    splitKey = '+',
  }: UnbindInfo): void => {
    const multipleKeys = getKeys(key);
    multipleKeys.forEach((originKey) => {
      const unbindKeys = originKey.split(splitKey);
      const len = unbindKeys.length;
      const lastKey = unbindKeys[len - 1];
      const keyCode = lastKey === '*' ? '*' : code(lastKey);
      if (!state.handlers[keyCode]) return;
      // If scope is not provided, get the current scope
      if (!scope) scope = getScope();
      const keyCodes = unbindKeys.map(code);
      const unbindElements: (HTMLElement | Document)[] = [];
      state.handlers[keyCode] = state.handlers[keyCode].filter((record) => {
        // Check if the method matches; if method is provided, must be equal to unbind
        const isMatchingMethod = method ? record.method === method : true;
        const isUnbind =
          isMatchingMethod &&
          record.scope === scope &&
          compareArray(record.key.split(record.splitKey).map(code), keyCodes);
        if (isUnbind) unbindElements.push(record.element);
        return !isUnbind;
      });
      unbindElements.forEach((element) => removeKeyEvent(element));
    });
  };

  /** Handle the callback function for the corresponding hotkey */
  function eventHandler(
    event: KeyboardEvent,
    handler: HotkeysEvent,
    scope: string,
    element: HTMLElement | Document,
    downKeys: number[],
    mods: Record<number, boolean>
  ): void {
    if (handler.element !== element) {
      return;
    }
    let modifiersMatch: boolean;
    const isModifierOnly =
      handler.mods.length === 0 &&
      handler.key.split(handler.splitKey).length === 1 &&
      code(handler.key) in state.mods;

    // Check if it is within the current scope
    if (handler.scope === scope || handler.scope === 'all') {
      // Check whether modifier keys match (returns true if they do)
      modifiersMatch = handler.mods.length > 0;

      for (const y in mods) {
        if (Object.prototype.hasOwnProperty.call(mods, y)) {
          if (
            (!mods[y] && handler.mods.indexOf(+y) > -1) ||
            (mods[y] && handler.mods.indexOf(+y) === -1)
          ) {
            modifiersMatch = false;
          }
        }
      }

      if (
        (handler.mods.length === 0 &&
          (isModifierOnly || (!mods[16] && !mods[18] && !mods[17] && !mods[91]))) ||
        modifiersMatch ||
        handler.shortcut === '*'
      ) {
        handler.keys = [];
        handler.keys = handler.keys.concat(downKeys);
        if (handler.method(event, handler) === false) {
          if (event.preventDefault) event.preventDefault();
          else event.returnValue = false;
          if (event.stopPropagation) event.stopPropagation();
          if (event.cancelBubble) event.cancelBubble = true;
        }
      }
    }
  }

  /** Handle the keydown/keyup event for this instance's listeners */
  function dispatch(
    this: any,
    event: KeyboardEvent,
    element: HTMLElement | Document
  ): void {
    if (state.disposed) return;
    const asterisk = state.handlers['*'];
    let key = eventKeyCode(event);

    // Ensure that when capturing keystrokes in modern browsers,
    // uppercase and lowercase letters (such as R and r) return the same key value.
    // https://github.com/jaywcjlove/hotkeys-js/pull/514
    // https://developer.mozilla.org/en-US/docs/Web/API/KeyboardEvent/key
    // CapsLock key
    // There's an issue where `keydown` and `keyup` events are not triggered after CapsLock is enabled to activate uppercase.
    if (event.key && event.key.toLowerCase() === 'capslock') {
      return;
    }
    // Form control filter: by default, shortcut keys are not triggered in form elements.
    // Each instance owns its rewritable filter slot.
    const filterFn = (hotkeys as HotkeysInstance).filter || defaultFilter;
    if (!filterFn.call(this, event)) return;

    // In Gecko (Firefox), the command key code is 224; unify it with WebKit (Chrome)
    // In WebKit, left and right command keys have different codes
    if (key === 93 || key === 224) key = 91;
    // Only an accepted keydown owns the physical-key identity. Filtered presses,
    // CapsLock, and IME 229 are left untracked so keyup can fall back.
    if (
      event.type === 'keydown' &&
      event.code &&
      key !== 229 &&
      !state.physicalKeyCodes.has(event.code)
    ) {
      state.physicalKeyCodes.set(event.code, key);
    }

    /**
     * Collect bound keys
     * If an Input Method Editor is processing key input and the event is keydown, return 229.
     * https://stackoverflow.com/questions/25043934/is-it-ok-to-ignore-keydown-events-with-keycode-229
     * http://lists.w3.org/Archives/Public/www-dom/2010JulSep/att-0182/keyCode-spec.html
     */
    if (state.downKeys.indexOf(key) === -1 && key !== 229) state.downKeys.push(key);
    /**
     * Jest test cases are required.
     * ===============================
     */
    ['metaKey', 'ctrlKey', 'altKey', 'shiftKey'].forEach((keyName) => {
      const keyNum = (modifierMap as any)[keyName] as number;
      if ((event as any)[keyName] && state.downKeys.indexOf(keyNum) === -1) {
        state.downKeys.push(keyNum);
      } else if (!(event as any)[keyName] && state.downKeys.indexOf(keyNum) > -1) {
        state.downKeys.splice(state.downKeys.indexOf(keyNum), 1);
      } else if (keyName === 'metaKey' && (event as any)[keyName]) {
        // If the command key is pressed, clear all non-modifier keys except the current event key.
        // This is because keyup for non-modifier keys will NEVER be triggered when command is pressed.
        // This is a known browser limitation.
        state.downKeys = state.downKeys.filter((k) => k in modifierMap || k === key);
      }
    });
    /**
     * -------------------------------
     */
    if (key in state.mods) {
      state.mods[key] = true;
      // Register special modifier keys to this instance's callable object
      for (const k in _modifier) {
        if (Object.prototype.hasOwnProperty.call(_modifier, k)) {
          const eventKey = (modifierMap as any)[_modifier[k]] as string;
          (hotkeys as any)[k] = (event as any)[eventKey];
        }
      }

      if (!asterisk && !(key in state.handlers)) return;
    }

    // Bind the modifier keys in modifierMap to the event
    for (const e in state.mods) {
      if (Object.prototype.hasOwnProperty.call(state.mods, e)) {
        state.mods[e] = (event as any)[(modifierMap as any)[e]];
      }
    }
    /**
     * https://github.com/jaywcjlove/hotkeys/pull/129
     * This solves the issue in Firefox on Windows where hotkeys corresponding to special characters would not trigger.
     * An example of this is ctrl+alt+m on a Swedish keyboard which is used to type μ.
     * Browser support: https://caniuse.com/#feat=keyboardevent-getmodifierstate
     */
    if (
      event.getModifierState &&
      !(event.altKey && !event.ctrlKey) &&
      event.getModifierState('AltGraph')
    ) {
      if (state.downKeys.indexOf(17) === -1) {
        state.downKeys.push(17);
      }

      if (state.downKeys.indexOf(18) === -1) {
        state.downKeys.push(18);
      }

      state.mods[17] = true;
      state.mods[18] = true;
    }

    const downKeys = event.type === 'keyup' ? state.downKeys.slice() : state.downKeys;
    // Keyup handlers must see modifiers from before clearModifier. A copy lets
    // the released modifier stay set for this event only.
    let mods: Record<number, boolean> = state.mods;
    if (event.type === 'keyup') {
      mods = {};
      for (const modKey in state.mods) {
        if (Object.prototype.hasOwnProperty.call(state.mods, modKey)) {
          mods[modKey] = state.mods[modKey];
        }
      }
    }
    if (event.type === 'keyup' && key in state.mods) {
      if (downKeys.indexOf(key) === -1) downKeys.push(key);
      mods[key] = true;
    }
    if (event.type === 'keyup') clearModifier(event);

    // Get the current scope (defaults to 'all')
    const scope = getScope();
    // Handle any hotkeys registered as '*'
    if (asterisk) {
      for (let i = 0; i < asterisk.length; i++) {
        if (
          (event.type === 'keydown' && asterisk[i].keydown) ||
          (event.type === 'keyup' && asterisk[i].keyup)
        ) {
          eventHandler(event, asterisk[i], scope, element, downKeys, mods);
        }
      }
    }
    // If the key is not registered, return
    if (!(key in state.handlers)) return;

    const handlerKey = state.handlers[key];
    const keyLen = handlerKey.length;
    for (let i = 0; i < keyLen; i++) {
      if (
        (event.type === 'keydown' && handlerKey[i].keydown) ||
        (event.type === 'keyup' && handlerKey[i].keyup)
      ) {
        if (handlerKey[i].key) {
          const record = handlerKey[i];
          const { splitKey } = record;
          const keyShortcut = record.key.split(splitKey);
          const downKeysCurrent: number[] = []; // Store the current key codes
          for (let a = 0; a < keyShortcut.length; a++) {
            downKeysCurrent.push(code(keyShortcut[a]));
          }
          if (downKeysCurrent.sort().join('') === downKeys.slice().sort().join('')) {
            // Match found, call the handler
            eventHandler(event, record, scope, element, downKeys, mods);
          }
        }
      }
    }
  }

  const hotkeys = function hotkeys(
    key: string,
    option?: string | HotkeysOptions | KeyHandler,
    method?: KeyHandler
  ): void {
    assertActive('hotkeys');
    /** List of hotkeys to handle */
    const keys = getKeys(key);
    let mods: number[] = [];
    /** Default scope is 'all', meaning effective in all scopes */
    let scope: string = DEFAULT_SCOPE;
    /** Element to which the hotkey events are bound */
    let element: HTMLElement | Document | undefined = state.doc;
    let i = 0;
    let keyup = false;
    let keydown = true;
    let splitKey = '+';
    let capture = false;
    /** Allow only a single callback */
    let single = false;

    // Determine if the second argument is a function (no options provided)
    if (method === undefined && typeof option === 'function') {
      method = option;
    }

    // Parse options object
    if (Object.prototype.toString.call(option) === '[object Object]') {
      const opts = option as HotkeysOptions;
      if (opts.scope) scope = opts.scope; // Set scope
      if (opts.element) element = opts.element; // Set binding element
      if (opts.keyup) keyup = opts.keyup;
      if (opts.keydown !== undefined) keydown = opts.keydown;
      if (opts.capture !== undefined) capture = opts.capture;
      if (typeof opts.splitKey === 'string') splitKey = opts.splitKey;
      if (opts.single === true) single = true;
    }

    if (typeof option === 'string') scope = option;

    // Reject cross-document elements before touching any binding.
    assertElementBelongsToDocument(element);

    // Binding a new shortcut resets this instance's transient pressed state
    // (historical behaviour), but never touches any other instance.
    state.downKeys = [];
    clearPhysicalKeyCodes();

    // If only one callback is allowed, unbind the existing one first
    if (single) unbind({ key, scope, splitKey });

    // Handle each hotkey
    for (; i < keys.length; i++) {
      const currentKey = keys[i].split(splitKey); // Split into individual keys
      mods = [];

      // If it's a combination, extract modifier keys
      if (currentKey.length > 1) mods = getMods(_modifier, currentKey);

      // Convert non-modifier key to key code
      let finalKey: string | number = currentKey[currentKey.length - 1];
      finalKey = finalKey === '*' ? '*' : code(finalKey); // '*' means match all hotkeys

      // Initialize handler array if this key has no handlers yet
      if (!(finalKey in state.handlers)) state.handlers[finalKey] = [];

      state.handlers[finalKey].push({
        keyup,
        keydown,
        scope,
        mods,
        shortcut: keys[i],
        method: method!,
        key: keys[i],
        splitKey,
        element: element as HTMLElement | Document,
      });
    }
    // Register hotkey event listeners on the bound element (default: this Document)
    if (typeof element !== 'undefined' && typeof state.win !== 'undefined') {
      if (!state.elementEventMap.has(element)) {
        const keydownListener = (event: Event = (state.win as any).event) =>
          dispatch(event as KeyboardEvent, element as HTMLElement | Document);
        const keyupListenr = (event: Event = (state.win as any).event) => {
          dispatch(event as KeyboardEvent, element as HTMLElement | Document);
          clearModifier(event as KeyboardEvent);
        };
        state.elementEventMap.set(element, { keydownListener, keyupListenr, capture });
        addEvent(element, 'keydown', keydownListener, capture);
        addEvent(element, 'keyup', keyupListenr, capture);
      }
      // Clear keys and modifiers when focus changes because keyup may happen outside the page.
      // Each instance registers its own listener on its own Document's defaultView.
      if (!state.focusListeners) {
        const listener = (event: Event) => {
          if (event.target !== state.win) return;
          clearStuckKeys();
        };
        state.focusListeners = { listener, capture };
        addEvent(state.win, 'focus', listener, capture);
        addEvent(state.win, 'blur', listener, capture);
      }
      // Register fullscreen change once per instance: keyup can be lost when entering fullscreen (e.g. Alt+F), so clear stuck keys
      if (!state.fullscreenListeners && state.doc) {
        const onFullscreenChange = () => {
          clearStuckKeys();
        };
        const fullscreenListener = onFullscreenChange as EventListener;
        const webkitListener = onFullscreenChange as EventListener;
        state.doc.addEventListener('fullscreenchange', fullscreenListener);
        state.doc.addEventListener('webkitfullscreenchange', webkitListener);
        state.fullscreenListeners = { fullscreen: fullscreenListener, webkit: webkitListener };
      }
      // Register afterprint once per instance: the print dialog swallows keyup and Chrome sends no focus event after it, so clear stuck keys
      if (!state.printListener && state.win) {
        const listener: EventListener = () => {
          clearStuckKeys();
        };
        state.printListener = listener;
        addEvent(state.win, 'afterprint', listener);
      }
    }
  } as HotkeysInstance;

  function trigger(shortcut: string, scope: string = DEFAULT_SCOPE): void {
    assertActive('trigger');
    const doc = state.doc;
    if (!doc) {
      throw new Error('hotkeys-js: trigger() requires a Document context');
    }
    const previousKeys = state.downKeys;
    const previousMods: Record<number, boolean> = {};
    for (const k in state.mods) previousMods[k] = state.mods[k];
    const previousModifiers: Record<string, boolean | undefined> = {};
    for (const k in _modifier) previousModifiers[k] = (hotkeys as any)[k];

    // Exact separators take priority; wildcard-only triggers use their own.
    const handlers = Object.values(state.handlers).flat();
    const binding = handlers.find(
      (item) => item.scope === scope && item.shortcut === shortcut
    ) || handlers.find((item) => item.scope === scope && item.shortcut === '*');
    const keys = shortcut.split(binding ? binding.splitKey : '+');
    const keyName = keys[keys.length - 1];
    const keyCode = code(keyName);
    const eventCode = /^[a-z]$/i.test(keyName)
      ? `Key${keyName.toUpperCase()}`
      : /^[0-9]$/.test(keyName)
        ? `Digit${keyName}`
        : '';

    try {
      state.downKeys = keys.map(code);
      for (const k in state.mods) state.mods[k] = state.downKeys.indexOf(Number(k)) !== -1;
      for (const k in _modifier) (hotkeys as any)[k] = state.mods[_modifier[k]];

      Object.keys(state.handlers).forEach((key) => {
        const dataList = state.handlers[key].filter(
          (item) => item.scope === scope && (item.shortcut === shortcut || item.shortcut === '*')
        );
        dataList.forEach((data) => {
          if (data && typeof data.method === 'function') {
            let event: KeyboardEvent;
            try {
              event = doc.createEvent('KeyboardEvent');
            } catch {
              // SAFETY: initEvent and the keyboard fields below provide the legacy Event interface.
              event = doc.createEvent('Event') as KeyboardEvent;
            }
            if (event.initKeyboardEvent) {
              event.initKeyboardEvent(
                'keydown', false, true, state.win ?? null, keyName, 0,
                state.mods[17], state.mods[18], state.mods[16], state.mods[91]
              );
            } else {
              event.initEvent('keydown', false, true);
            }
            Object.defineProperties(event, {
              key: { value: keyName },
              code: { value: eventCode },
              keyCode: { value: keyCode },
              which: { value: keyCode },
              target: { value: data.element },
              ctrlKey: { value: state.mods[17] },
              altKey: { value: state.mods[18] },
              shiftKey: { value: state.mods[16] },
              metaKey: { value: state.mods[91] },
            });
            data.keys = state.downKeys.slice(0);
            data.method(event, data);
          }
        });
      });
    } finally {
      state.downKeys = previousKeys;
      for (const k in state.mods) state.mods[k] = previousMods[k];
      for (const k in _modifier) (hotkeys as any)[k] = previousModifiers[k];
    }
  }

  /** Clean up event listeners. After unbinding, check whether the element still has any hotkeys bound. If not, remove its event listeners. */
  function removeKeyEvent(element: HTMLElement | Document | null): void {
    const values = Object.values(state.handlers).flat();
    const findindex = values.findIndex(({ element: el }) => el === element);

    // Full teardown must see the map before the per-element delete. Removing the
    // last element first left this sweep with an empty map.
    if (values.length <= 0 || state.elementEventMap.size <= 0) {
      // Remove all event listeners from all elements
      const eventKeys = Array.from(state.elementEventMap.keys());
      eventKeys.forEach((el) => {
        const { keydownListener, keyupListenr, capture } =
          state.elementEventMap.get(el) || {};
        if (keydownListener && keyupListenr) {
          removeEvent(el, 'keyup', keyupListenr, capture);
          removeEvent(el, 'keydown', keydownListener, capture);
          state.elementEventMap.delete(el);
        }
      });
      // Clear the elementEventMap
      state.elementEventMap.clear();
      // Clear all handlers
      Object.keys(state.handlers).forEach((key) => delete state.handlers[key]);
      // Remove the window focus listeners owned by this instance
      if (state.focusListeners && state.win) {
        const { listener, capture } = state.focusListeners;
        removeEvent(state.win, 'focus', listener, capture);
        removeEvent(state.win, 'blur', listener, capture);
        state.focusListeners = null;
      }
      // Remove fullscreen change listeners owned by this instance
      if (state.fullscreenListeners && state.doc) {
        state.doc.removeEventListener('fullscreenchange', state.fullscreenListeners.fullscreen);
        state.doc.removeEventListener('webkitfullscreenchange', state.fullscreenListeners.webkit);
        state.fullscreenListeners = null;
      }
      // Remove the afterprint listener owned by this instance
      if (state.printListener && state.win) {
        removeEvent(state.win, 'afterprint', state.printListener);
        state.printListener = null;
      }
      return;
    }

    if (findindex < 0 && element) {
      const { keydownListener, keyupListenr, capture } =
        state.elementEventMap.get(element) || {};
      if (keydownListener && keyupListenr) {
        removeEvent(element, 'keyup', keyupListenr, capture);
        removeEvent(element, 'keydown', keydownListener, capture);
        state.elementEventMap.delete(element);
      }
    }
  }

  /** Release every listener owned by this instance and clear its queryable state. Idempotent. */
  function dispose(): void {
    if (state.disposed) return;
    state.disposed = true;
    // Drop all handler records first so removeKeyEvent(null) takes the full
    // teardown branch and removes every element/window listener this instance
    // registered (the per-element branch would otherwise no-op for null).
    Object.keys(state.handlers).forEach((key) => delete state.handlers[key]);
    removeKeyEvent(null);
    // Clear all transient/queryable state.
    state.downKeys = [];
    state.physicalKeyCodes.clear();
    state.resolvedEventKeys = new WeakMap<KeyboardEvent, number>();
    for (const k in state.mods) state.mods[Number(k)] = false;
    for (const k in _modifier) (hotkeys as any)[k] = false;
    state.scope = DEFAULT_SCOPE;
  }

  const _api: Omit<HotkeysAPI, 'noConflict' | 'createHotkeys'> = {
    getPressedKeyString,
    setScope,
    getScope,
    deleteScope,
    getPressedKeyCodes,
    getAllKeyCodes,
    isPressed,
    filter: defaultFilter,
    trigger,
    unbind,
    keyMap: _keyMap,
    modifier: _modifier,
    modifierMap,
  };

  for (const a in _api) {
    const key = a as keyof typeof _api;
    if (Object.prototype.hasOwnProperty.call(_api, key)) {
      (hotkeys as HotkeysInstance)[key] = _api[key] as never;
    }
  }

  // Every callable (default export and factory instances) exposes the factory.
  hotkeys.createHotkeys = createHotkeys;
  hotkeys.dispose = dispose;
  // Factory instances never touch global variables; noConflict only returns themselves.
  hotkeys.noConflict = (() => hotkeys) as NoConflict;

  return hotkeys;
}

/**
 * Create an independent hotkeys instance for a specific `Document`.
 *
 * The returned object is callable exactly like the default `hotkeys` and
 * provides the same binding/query/scope/filter/trigger/unbind API plus an
 * idempotent `dispose()`. All per-instance state is isolated, even when two
 * instances share the same Document. The given Document must have a
 * `defaultView` (its window); a Document without one is rejected at creation.
 */
export function createHotkeys(doc: Document): HotkeysInstance {
  if (
    !doc ||
    typeof doc !== 'object' ||
    typeof (doc as Document).addEventListener !== 'function' ||
    !(doc as Document).defaultView
  ) {
    throw new TypeError(
      'hotkeys-js: createHotkeys(document) requires a Document with a defaultView (its window). ' +
      'Documents without a defaultView are not supported and are rejected at creation.'
    );
  }
  return createInstance(doc, { strictDocument: true });
}

// The default export keeps the original module-level singleton behaviour,
// including assignment to window.hotkeys and the global-aware noConflict.
const hotkeys = createInstance(typeof document !== 'undefined' ? document : undefined);

if (typeof window !== 'undefined') {
  const _hotkeys = (window as any).hotkeys;
  (hotkeys as HotkeysInterface).noConflict = (deep?: boolean) => {
    if (deep && (window as any).hotkeys === hotkeys) {
      (window as any).hotkeys = _hotkeys;
    }
    return hotkeys as HotkeysInterface;
  };
  (window as any).hotkeys = hotkeys;
}

// Export for both ESM and CommonJS
export default hotkeys as HotkeysInterface;
export type { KeyHandler, HotkeysEvent, HotkeysInstance };
