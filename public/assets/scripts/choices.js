/*! choices.js v11.2.4 | (c) Josh Johnson | https://github.com/Choices-js/Choices#readme */
(function (global, factory) {
    typeof exports === 'object' && typeof module !== 'undefined' ? module.exports = factory() :
    typeof define === 'function' && define.amd ? define(factory) :
    (global = typeof globalThis !== 'undefined' ? globalThis : global || self, global.Choices = factory());
})(this, (function () {
    'use strict';
    var module = { exports: {} };
    var exports = module.exports;
var __defProp = Object.defineProperty;
var __getOwnPropDesc = Object.getOwnPropertyDescriptor;
var __getOwnPropNames = Object.getOwnPropertyNames;
var __hasOwnProp = Object.prototype.hasOwnProperty;
var __export = (target, all) => {
  for (var name in all)
    __defProp(target, name, { get: all[name], enumerable: true });
};
var __copyProps = (to, from, except, desc) => {
  if (from && typeof from === "object" || typeof from === "function") {
    for (let key of __getOwnPropNames(from))
      if (!__hasOwnProp.call(to, key) && key !== except)
        __defProp(to, key, { get: () => from[key], enumerable: !(desc = __getOwnPropDesc(from, key)) || desc.enumerable });
  }
  return to;
};
var __toCommonJS = (mod) => __copyProps(__defProp({}, "__esModule", { value: true }), mod);

// ../src/entry.js
var entry_exports = {};
__export(entry_exports, {
  default: () => entry_default3
});
module.exports = __toCommonJS(entry_exports);

// ../src/scripts/interfaces/action-type.ts
var ActionType = {
  ADD_CHOICE: "ADD_CHOICE",
  REMOVE_CHOICE: "REMOVE_CHOICE",
  FILTER_CHOICES: "FILTER_CHOICES",
  ACTIVATE_CHOICES: "ACTIVATE_CHOICES",
  CLEAR_CHOICES: "CLEAR_CHOICES",
  ADD_GROUP: "ADD_GROUP",
  ADD_ITEM: "ADD_ITEM",
  REMOVE_ITEM: "REMOVE_ITEM",
  HIGHLIGHT_ITEM: "HIGHLIGHT_ITEM"
};

// ../src/scripts/interfaces/event-type.ts
var EventType = {
  showDropdown: "showDropdown",
  hideDropdown: "hideDropdown",
  change: "change",
  choice: "choice",
  search: "search",
  addItem: "addItem",
  removeItem: "removeItem",
  highlightItem: "highlightItem",
  highlightChoice: "highlightChoice",
  unhighlightItem: "unhighlightItem"
};

// ../src/scripts/interfaces/keycode-map.ts
var KeyCodeMap = {
  TAB_KEY: 9,
  SHIFT_KEY: 16,
  BACK_KEY: 46,
  DELETE_KEY: 8,
  ENTER_KEY: 13,
  SPACE_KEY: 32,
  A_KEY: 65,
  ESC_KEY: 27,
  UP_KEY: 38,
  DOWN_KEY: 40,
  PAGE_UP_KEY: 33,
  PAGE_DOWN_KEY: 34,
  END_KEY: 35,
  HOME_KEY: 36
};

// ../src/scripts/interfaces/options.ts
var ObjectsInConfig = ["fuseOptions", "classNames"];

// ../src/scripts/interfaces/passed-element-type.ts
var PassedElementTypes = {
  Text: "text",
  SelectOne: "select-one",
  SelectMultiple: "select-multiple"
};

// ../src/scripts/actions/choices.ts
var addChoice = (choice) => ({
  type: ActionType.ADD_CHOICE,
  choice
});
var removeChoice = (choice) => ({
  type: ActionType.REMOVE_CHOICE,
  choice
});
var filterChoices = (results) => ({
  type: ActionType.FILTER_CHOICES,
  results
});
var activateChoices = (active = true) => ({
  type: ActionType.ACTIVATE_CHOICES,
  active
});

// ../src/scripts/actions/groups.ts
var addGroup = (group) => ({
  type: ActionType.ADD_GROUP,
  group
});

// ../src/scripts/actions/items.ts
var addItem = (item) => ({
  type: ActionType.ADD_ITEM,
  item
});
var removeItem = (item) => ({
  type: ActionType.REMOVE_ITEM,
  item
});
var highlightItem = (item, highlighted) => ({
  type: ActionType.HIGHLIGHT_ITEM,
  item,
  highlighted
});

// ../src/scripts/interfaces/build-flags.ts
var canUseDom = false ? false : !!(typeof document !== "undefined" && document.createElement);
var searchFuse = "full";
var searchKMP = false;

// ../src/scripts/lib/utils.ts
var getRandomNumber = (min, max) => Math.floor(Math.random() * (max - min) + min);
var generateChars = (length) => Array.from({ length }, () => getRandomNumber(0, 36).toString(36)).join("");
var generateId = (element, prefix) => {
  let id = element.id || element.name && `${element.name}-${generateChars(2)}` || generateChars(4);
  id = id.replace(/(:|\.|\[|\]|,)/g, "");
  id = `${prefix}-${id}`;
  return id;
};
var isScrolledIntoView = (element, parent, direction = 1) => {
  let isVisible;
  if (direction > 0) {
    isVisible = parent.scrollTop + parent.offsetHeight >= element.offsetTop + element.offsetHeight;
  } else {
    isVisible = element.offsetTop >= parent.scrollTop;
  }
  return isVisible;
};
var sanitise = (value) => {
  if (typeof value !== "string") {
    if (value === null || value === void 0) {
      return "";
    }
    if (typeof value === "object") {
      if ("raw" in value) {
        return sanitise(value.raw);
      }
      if ("trusted" in value) {
        return value.trusted;
      }
    }
    return value;
  }
  return value.replace(/&/g, "&amp;").replace(/>/g, "&gt;").replace(/</g, "&lt;").replace(/'/g, "&#039;").replace(/"/g, "&quot;");
};
var strToEl = (() => {
  if (!canUseDom) {
    return () => {
    };
  }
  const tmpEl = document.createElement("div");
  return (str) => {
    tmpEl.innerHTML = str.trim();
    const firstChild = tmpEl.children[0];
    while (tmpEl.firstChild) {
      tmpEl.removeChild(tmpEl.firstChild);
    }
    return firstChild;
  };
})();
var resolveStringFunction = (fn) => {
  return typeof fn === "function" ? fn() : fn;
};
var unwrapStringForRaw = (s) => {
  if (typeof s === "string") {
    return s;
  }
  if (typeof s === "object") {
    if ("trusted" in s) {
      return s.trusted;
    }
    if ("raw" in s) {
      return s.raw;
    }
  }
  return "";
};
var unwrapStringForEscaped = (s) => {
  if (typeof s === "string") {
    return s;
  }
  if (typeof s === "object") {
    if ("escaped" in s) {
      return s.escaped;
    }
    if ("trusted" in s) {
      return s.trusted;
    }
  }
  return "";
};
var getChoiceForOutput = (choice, keyCode) => {
  return {
    id: choice.id,
    highlighted: choice.highlighted,
    labelClass: choice.labelClass,
    labelDescription: unwrapStringForRaw(choice.labelDescription),
    customProperties: choice.customProperties,
    disabled: choice.disabled,
    active: choice.active,
    label: choice.label,
    placeholder: choice.placeholder,
    value: choice.value,
    groupValue: choice.group ? choice.group.label : void 0,
    element: choice.element,
    keyCode
  };
};
var resolveNoticeFunction = (fn, value, item) => {
  return typeof fn === "function" ? fn(sanitise(value), unwrapStringForRaw(value), item) : fn;
};
var escapeForTemplate = (allowHTML, s) => allowHTML ? unwrapStringForEscaped(s) : sanitise(s);
var setElementHtml = (el, allowHtml, html) => {
  el.innerHTML = escapeForTemplate(allowHtml, html);
};
var sortByAlpha = ({ value, label = value }, { value: value2, label: label2 = value2 }) => unwrapStringForRaw(label).localeCompare(unwrapStringForRaw(label2), [], {
  sensitivity: "base",
  ignorePunctuation: true,
  numeric: true
});
var sortByRank = (a, b) => {
  return a.rank - b.rank;
};
var dispatchEvent = (element, type, customArgs = null) => {
  const event = new CustomEvent(type, {
    detail: customArgs,
    bubbles: true,
    cancelable: true
  });
  return element.dispatchEvent(event);
};
var diff = (a, b) => {
  const aKeys = Object.keys(a).sort();
  const bKeys = Object.keys(b).sort();
  return aKeys.filter((i) => bKeys.indexOf(i) < 0);
};
var getClassNames = (ClassNames) => {
  return Array.isArray(ClassNames) ? ClassNames : [ClassNames];
};
var getClassNamesSelector = (option) => {
  if (option && Array.isArray(option)) {
    return option.map((item) => {
      return `.${item}`;
    }).join("");
  }
  return `.${option}`;
};
var addClassesToElement = (element, className) => {
  element.classList.add(...getClassNames(className));
};
var removeClassesFromElement = (element, className) => {
  element.classList.remove(...getClassNames(className));
};
var parseCustomProperties = (customProperties) => {
  if (typeof customProperties !== "undefined") {
    try {
      return JSON.parse(customProperties);
    } catch (e) {
      return customProperties;
    }
  }
  return {};
};
var updateClassList = (item, add, remove) => {
  const { itemEl } = item;
  if (itemEl) {
    removeClassesFromElement(itemEl, remove);
    addClassesToElement(itemEl, add);
  }
};

// ../src/scripts/components/dropdown.ts
var Dropdown = class {
  constructor({
    element,
    type,
    classNames
  }) {
    this.element = element;
    this.classNames = classNames;
    this.type = type;
    this.isActive = false;
  }
  /**
   * Show dropdown to user by adding active state class
   */
  show() {
    addClassesToElement(this.element, this.classNames.activeState);
    if (this.type !== PassedElementTypes.Text) {
      this.element.setAttribute("aria-expanded", "true");
    }
    this.isActive = true;
    return this;
  }
  /**
   * Hide dropdown from user
   */
  hide() {
    removeClassesFromElement(this.element, this.classNames.activeState);
    if (this.type !== PassedElementTypes.Text) {
      this.element.setAttribute("aria-expanded", "false");
    }
    this.isActive = false;
    return this;
  }
};

// ../src/scripts/components/container.ts
var Container = class {
  constructor({
    element,
    type,
    classNames,
    position
  }) {
    this.element = element;
    this.classNames = classNames;
    this.type = type;
    this.position = position;
    this.isOpen = false;
    this.isFlipped = false;
    this.isDisabled = false;
    this.isLoading = false;
  }
  /**
   * Determine whether container should be flipped based on passed
   * dropdown position
   */
  shouldFlip(dropdownPos, dropdownHeight) {
    let shouldFlip = false;
    if (this.position === "auto") {
      shouldFlip = this.element.getBoundingClientRect().top - dropdownHeight >= 0 && !window.matchMedia(`(min-height: ${dropdownPos + 1}px)`).matches;
    } else if (this.position === "top") {
      shouldFlip = true;
    }
    return shouldFlip;
  }
  setActiveDescendant(activeDescendantID) {
    this.element.setAttribute("aria-activedescendant", activeDescendantID);
  }
  removeActiveDescendant() {
    this.element.removeAttribute("aria-activedescendant");
  }
  open(dropdownPos, dropdownHeight) {
    addClassesToElement(this.element, this.classNames.openState);
    this.element.setAttribute("aria-expanded", "true");
    this.isOpen = true;
    if (this.shouldFlip(dropdownPos, dropdownHeight)) {
      addClassesToElement(this.element, this.classNames.flippedState);
      this.isFlipped = true;
    }
  }
  close() {
    removeClassesFromElement(this.element, this.classNames.openState);
    this.element.setAttribute("aria-expanded", "false");
    this.removeActiveDescendant();
    this.isOpen = false;
    if (this.isFlipped) {
      removeClassesFromElement(this.element, this.classNames.flippedState);
      this.isFlipped = false;
    }
  }
  addFocusState() {
    addClassesToElement(this.element, this.classNames.focusState);
  }
  removeFocusState() {
    removeClassesFromElement(this.element, this.classNames.focusState);
  }
  addInvalidState() {
    addClassesToElement(this.element, this.classNames.invalidState);
  }
  removeInvalidState() {
    removeClassesFromElement(this.element, this.classNames.invalidState);
  }
  enable() {
    removeClassesFromElement(this.element, this.classNames.disabledState);
    this.element.removeAttribute("aria-disabled");
    if (this.type === PassedElementTypes.SelectOne) {
      this.element.setAttribute("tabindex", "0");
    }
    this.isDisabled = false;
  }
  disable() {
    addClassesToElement(this.element, this.classNames.disabledState);
    this.element.setAttribute("aria-disabled", "true");
    if (this.type === PassedElementTypes.SelectOne) {
      this.element.setAttribute("tabindex", "-1");
    }
    this.isDisabled = true;
  }
  wrap(element) {
    const el = this.element;
    const { parentNode } = element;
    if (parentNode) {
      if (element.nextSibling) {
        parentNode.insertBefore(el, element.nextSibling);
      } else {
        parentNode.appendChild(el);
      }
    }
    el.appendChild(element);
  }
  unwrap(element) {
    const el = this.element;
    const { parentNode } = el;
    if (parentNode) {
      parentNode.insertBefore(element, el);
      parentNode.removeChild(el);
    }
  }
  addLoadingState() {
    addClassesToElement(this.element, this.classNames.loadingState);
    this.element.setAttribute("aria-busy", "true");
    this.isLoading = true;
  }
  removeLoadingState() {
    removeClassesFromElement(this.element, this.classNames.loadingState);
    this.element.removeAttribute("aria-busy");
    this.isLoading = false;
  }
};

// ../src/scripts/components/input.ts
var Input = class {
  constructor({
    element,
    type,
    classNames,
    preventPaste
  }) {
    this.element = element;
    this.type = type;
    this.classNames = classNames;
    this.preventPaste = preventPaste;
    this.isFocussed = this.element.isEqualNode(document.activeElement);
    this.isDisabled = element.disabled;
    this._onPaste = this._onPaste.bind(this);
    this._onInput = this._onInput.bind(this);
    this._onFocus = this._onFocus.bind(this);
    this._onBlur = this._onBlur.bind(this);
  }
  set placeholder(placeholder) {
    this.element.placeholder = placeholder;
  }
  get value() {
    return this.element.value;
  }
  set value(value) {
    this.element.value = value;
  }
  addEventListeners() {
    const el = this.element;
    el.addEventListener("paste", this._onPaste);
    el.addEventListener("input", this._onInput, {
      passive: true
    });
    el.addEventListener("focus", this._onFocus, {
      passive: true
    });
    el.addEventListener("blur", this._onBlur, {
      passive: true
    });
  }
  removeEventListeners() {
    const el = this.element;
    el.removeEventListener("input", this._onInput);
    el.removeEventListener("paste", this._onPaste);
    el.removeEventListener("focus", this._onFocus);
    el.removeEventListener("blur", this._onBlur);
  }
  enable() {
    const el = this.element;
    el.removeAttribute("disabled");
    this.isDisabled = false;
  }
  disable() {
    const el = this.element;
    el.setAttribute("disabled", "");
    this.isDisabled = true;
  }
  focus() {
    if (!this.isFocussed) {
      this.element.focus();
    }
  }
  blur() {
    if (this.isFocussed) {
      this.element.blur();
    }
  }
  clear(setWidth = true) {
    this.element.value = "";
    if (setWidth) {
      this.setWidth();
    }
    return this;
  }
  /**
   * Set the correct input width based on placeholder value or input value.
   * Renders text into a hidden off-screen span that inherits the input's
   * CSS classes and measures its pixel width, then converts to `ch` units.
   * This correctly handles CJK, Hangul, fullwidth forms, emoji, and any
   * font — no hard-coded code-point ranges required.
   */
  setWidth() {
    const { element } = this;
    const { value, placeholder } = element;
    let minWidth = 0;
    let width = 0;
    if (value || placeholder) {
      const e = document.createElement("span");
      e.style.position = "absolute";
      e.style.visibility = "hidden";
      e.style.whiteSpace = "pre";
      e.style.height = "auto";
      e.style.width = "auto";
      e.style.minWidth = "1ch";
      addClassesToElement(e, Array.from(element.classList));
      element.after(e);
      const chInPx = parseFloat(getComputedStyle(e).width);
      if (Number.isNaN(chInPx)) {
        minWidth = placeholder.length;
        width = value.length;
      } else {
        if (placeholder) {
          e.innerText = placeholder;
          minWidth = parseFloat(getComputedStyle(e).width) / chInPx;
        }
        if (value) {
          e.innerText = value;
          width = parseFloat(getComputedStyle(e).width) / chInPx;
        }
      }
      e.remove();
    }
    element.style.minWidth = `${Math.ceil(minWidth) + 1}ch`;
    element.style.width = `${Math.ceil(width) + 1}ch`;
  }
  setActiveDescendant(activeDescendantID) {
    this.element.setAttribute("aria-activedescendant", activeDescendantID);
  }
  removeActiveDescendant() {
    this.element.removeAttribute("aria-activedescendant");
  }
  _onInput() {
    if (this.type !== PassedElementTypes.SelectOne) {
      this.setWidth();
    }
  }
  _onPaste(event) {
    if (this.preventPaste) {
      event.preventDefault();
    }
  }
  _onFocus() {
    this.isFocussed = true;
  }
  _onBlur() {
    this.isFocussed = false;
  }
};

// ../src/scripts/constants.ts
var SCROLLING_SPEED = 4;

// ../src/scripts/components/list.ts
var List = class {
  constructor({ element }) {
    this.element = element;
    this.scrollPos = this.element.scrollTop;
    this.height = this.element.offsetHeight;
  }
  prepend(node) {
    const child = this.element.firstElementChild;
    if (child) {
      this.element.insertBefore(node, child);
    } else {
      this.element.append(node);
    }
  }
  scrollToTop() {
    this.element.scrollTop = 0;
  }
  scrollToChildElement(element, direction) {
    if (!element) {
      return;
    }
    const listHeight = this.element.offsetHeight;
    const listScrollPosition = this.element.scrollTop + listHeight;
    const elementHeight = element.offsetHeight;
    const elementPos = element.offsetTop + elementHeight;
    const destination = direction > 0 ? this.element.scrollTop + elementPos - listScrollPosition : element.offsetTop;
    requestAnimationFrame(() => {
      this._animateScroll(destination, direction);
    });
  }
  _scrollDown(scrollPos, strength, destination) {
    const easing = (destination - scrollPos) / strength;
    const distance = easing > 1 ? easing : 1;
    this.element.scrollTop = scrollPos + distance;
  }
  _scrollUp(scrollPos, strength, destination) {
    const easing = (scrollPos - destination) / strength;
    const distance = easing > 1 ? easing : 1;
    this.element.scrollTop = scrollPos - distance;
  }
  _animateScroll(destination, direction) {
    const strength = SCROLLING_SPEED;
    const choiceListScrollTop = this.element.scrollTop;
    let continueAnimation = false;
    if (direction > 0) {
      this._scrollDown(choiceListScrollTop, strength, destination);
      if (choiceListScrollTop < destination) {
        continueAnimation = true;
      }
    } else {
      this._scrollUp(choiceListScrollTop, strength, destination);
      if (choiceListScrollTop > destination) {
        continueAnimation = true;
      }
    }
    if (continueAnimation) {
      requestAnimationFrame(() => {
        this._animateScroll(destination, direction);
      });
    }
  }
};

// ../src/scripts/components/wrapped-element.ts
var WrappedElement = class {
  constructor({ element, classNames }) {
    this.element = element;
    this.classNames = classNames;
    this.isDisabled = false;
  }
  get isActive() {
    return this.element.dataset.choice === "active";
  }
  get dir() {
    return this.element.dir;
  }
  get value() {
    return this.element.value;
  }
  set value(value) {
    this.element.setAttribute("value", value);
    this.element.value = value;
  }
  conceal() {
    const el = this.element;
    addClassesToElement(el, this.classNames.input);
    el.hidden = true;
    el.tabIndex = -1;
    const origStyle = el.getAttribute("style");
    if (origStyle) {
      el.setAttribute("data-choice-orig-style", origStyle);
    }
    el.setAttribute("data-choice", "active");
  }
  reveal() {
    const el = this.element;
    removeClassesFromElement(el, this.classNames.input);
    el.hidden = false;
    el.removeAttribute("tabindex");
    const origStyle = el.getAttribute("data-choice-orig-style");
    if (origStyle) {
      el.removeAttribute("data-choice-orig-style");
      el.setAttribute("style", origStyle);
    } else {
      el.removeAttribute("style");
    }
    el.removeAttribute("data-choice");
  }
  enable() {
    this.element.removeAttribute("disabled");
    this.element.disabled = false;
    this.isDisabled = false;
  }
  disable() {
    this.element.setAttribute("disabled", "");
    this.element.disabled = true;
    this.isDisabled = true;
  }
  triggerEvent(eventType, data) {
    dispatchEvent(this.element, eventType, data || {});
  }
};

// ../src/scripts/components/wrapped-input.ts
var WrappedInput = class extends WrappedElement {
};

// ../src/scripts/lib/choice-input.ts
var coerceBool = (arg, defaultValue = true) => typeof arg === "undefined" ? defaultValue : !!arg;
var stringToHtmlClass = (input) => {
  if (typeof input === "string") {
    input = input.split(" ").filter((s) => s.length);
  }
  if (Array.isArray(input) && input.length) {
    return input;
  }
  return void 0;
};
var mapInputToChoice = (value, allowGroup, allowRawString = true) => {
  if (typeof value === "string") {
    const sanitisedValue = sanitise(value);
    const userValue = allowRawString || sanitisedValue === value ? value : { escaped: sanitisedValue, raw: value };
    const result2 = mapInputToChoice(
      {
        value,
        label: userValue,
        selected: true
      },
      false
    );
    return result2;
  }
  const groupOrChoice = value;
  if ("choices" in groupOrChoice) {
    if (!allowGroup) {
      throw new TypeError(`optGroup is not allowed`);
    }
    const group = groupOrChoice;
    const choices2 = group.choices.map((e) => mapInputToChoice(e, false));
    const result2 = {
      id: 0,
      // actual ID will be assigned during _addGroup
      label: unwrapStringForRaw(group.label) || group.value,
      active: !!choices2.length,
      disabled: !!group.disabled,
      groupKey: typeof group.groupKey === "string" && group.groupKey.length ? group.groupKey : void 0,
      choices: choices2
    };
    return result2;
  }
  const choice = groupOrChoice;
  const result = {
    id: 0,
    // actual ID will be assigned during _addChoice
    group: null,
    // actual group will be assigned during _addGroup but before _addChoice
    score: 0,
    // used in search
    rank: 0,
    // used in search, stable sort order
    value: choice.value,
    label: choice.label || choice.value,
    active: coerceBool(choice.active),
    selected: coerceBool(choice.selected, false),
    disabled: coerceBool(choice.disabled, false),
    placeholder: coerceBool(choice.placeholder, false),
    highlighted: false,
    labelClass: stringToHtmlClass(choice.labelClass),
    labelDescription: choice.labelDescription,
    customProperties: choice.customProperties
  };
  return result;
};

// ../src/scripts/lib/html-guard-statements.ts
var isHtmlInputElement = (e) => e.tagName === "INPUT";
var isHtmlSelectElement = (e) => e.tagName === "SELECT";
var isHtmlOption = (e) => e.tagName === "OPTION";
var isHtmlOptgroup = (e) => e.tagName === "OPTGROUP";

// ../src/scripts/components/wrapped-select.ts
var WrappedSelect = class extends WrappedElement {
  constructor({
    element,
    classNames,
    template,
    extractPlaceholder
  }) {
    super({ element, classNames });
    this.template = template;
    this.extractPlaceholder = extractPlaceholder;
  }
  get placeholderOption() {
    return this.element.querySelector('option[value=""]') || // Backward compatibility layer for the non-standard placeholder attribute supported in older versions.
    this.element.querySelector("option[placeholder]");
  }
  addOptions(choices2) {
    const fragment = document.createDocumentFragment();
    choices2.forEach((obj) => {
      const choice = obj;
      if (choice.element) {
        return;
      }
      const option = this.template(choice);
      fragment.appendChild(option);
      choice.element = option;
    });
    this.element.appendChild(fragment);
  }
  optionsAsChoices() {
    const choices2 = [];
    this.element.querySelectorAll(":scope > option, :scope > optgroup").forEach((e) => {
      if (isHtmlOption(e)) {
        choices2.push(this._optionToChoice(e));
      } else if (isHtmlOptgroup(e)) {
        choices2.push(this._optgroupToChoice(e));
      }
    });
    return choices2;
  }
  // eslint-disable-next-line class-methods-use-this
  _optionToChoice(option) {
    if (!option.hasAttribute("value") && option.hasAttribute("placeholder")) {
      option.setAttribute("value", "");
      option.value = "";
    }
    return {
      id: 0,
      group: null,
      score: 0,
      rank: 0,
      value: option.value,
      // https://developer.mozilla.org/en-US/docs/Web/HTML/Element/option
      // This attribute is text for the label indicating the meaning of the option. If the `label` attribute isn't defined, its value is that of the element text content (ie `innerText`).
      label: option.label,
      element: option,
      active: true,
      // this returns true if nothing is selected on initial load, which will break placeholder support
      selected: this.extractPlaceholder ? option.selected : option.hasAttribute("selected"),
      disabled: option.disabled,
      highlighted: false,
      placeholder: this.extractPlaceholder && (!option.value || option.hasAttribute("placeholder")),
      labelClass: typeof option.dataset.labelClass !== "undefined" ? stringToHtmlClass(option.dataset.labelClass) : void 0,
      labelDescription: typeof option.dataset.labelDescription !== "undefined" ? { trusted: option.dataset.labelDescription } : void 0,
      customProperties: parseCustomProperties(option.dataset.customProperties)
    };
  }
  _optgroupToChoice(optgroup) {
    const options = optgroup.querySelectorAll("option");
    const choices2 = Array.from(options).map((option) => this._optionToChoice(option));
    return {
      id: 0,
      label: optgroup.label || "",
      element: optgroup,
      active: !!choices2.length,
      disabled: optgroup.disabled,
      groupKey: optgroup.dataset.groupKey || void 0,
      choices: choices2
    };
  }
};

// ../src/scripts/defaults.ts
var DEFAULT_CLASSNAMES = {
  containerOuter: ["choices"],
  containerInner: ["choices__inner"],
  input: ["choices__input"],
  inputCloned: ["choices__input--cloned"],
  list: ["choices__list"],
  listItems: ["choices__list--multiple"],
  listSingle: ["choices__list--single"],
  listDropdown: ["choices__list--dropdown"],
  item: ["choices__item"],
  itemSelectable: ["choices__item--selectable"],
  itemDisabled: ["choices__item--disabled"],
  itemChoice: ["choices__item--choice"],
  description: ["choices__description"],
  placeholder: ["choices__placeholder"],
  group: ["choices__group"],
  groupHeading: ["choices__heading"],
  button: ["choices__button"],
  activeState: ["is-active"],
  focusState: ["is-focused"],
  openState: ["is-open"],
  disabledState: ["is-disabled"],
  highlightedState: ["is-highlighted"],
  selectedState: ["is-selected"],
  collapsedState: ["is-collapsed"],
  flippedState: ["is-flipped"],
  loadingState: ["is-loading"],
  invalidState: ["is-invalid"],
  notice: ["choices__notice"],
  addChoice: ["choices__item--selectable", "add-choice"],
  noResults: ["has-no-results"],
  noChoices: ["has-no-choices"]
};
var DEFAULT_CONFIG = {
  items: [],
  choices: [],
  silent: false,
  renderChoiceLimit: -1,
  maxItemCount: -1,
  closeDropdownOnSelect: "auto",
  singleModeForMultiSelect: false,
  addChoices: false,
  addItems: true,
  addItemFilter: (value) => !!value && value !== "",
  removeItems: true,
  removeItemButton: false,
  removeItemButtonAlignLeft: false,
  editItems: false,
  allowHTML: false,
  allowHtmlUserInput: false,
  duplicateItemsAllowed: true,
  delimiter: ",",
  paste: true,
  searchEnabled: true,
  searchChoices: true,
  searchDisabledChoices: false,
  searchFloor: 1,
  searchResultLimit: 4,
  searchFields: ["label", "value"],
  position: "auto",
  resetScrollPosition: true,
  shouldSort: true,
  shouldSortItems: false,
  sorter: sortByAlpha,
  shadowRoot: null,
  placeholder: true,
  placeholderValue: null,
  searchPlaceholderValue: null,
  prependValue: null,
  appendValue: null,
  renderSelectedChoices: "auto",
  searchRenderSelectedChoices: true,
  loadingText: "Loading...",
  noResultsText: "No results found",
  noChoicesText: "No choices to choose from",
  itemSelectText: "Press to select",
  uniqueItemText: "Only unique values can be added",
  customAddItemText: "Only values matching specific conditions can be added",
  addItemText: (value) => `Press Enter to add <b>"${value}"</b>`,
  removeItemIconText: () => `Remove item`,
  removeItemLabelText: (value, _valueRaw, i) => `Remove item: ${i ? sanitise(i.label) : value}`,
  maxItemText: (maxItemCount) => `Only ${maxItemCount} values can be added`,
  valueComparer: (value1, value2) => value1 === value2,
  fuseOptions: {
    includeScore: true
  },
  labelId: "",
  callbackOnInit: null,
  callbackOnCreateTemplates: null,
  classNames: DEFAULT_CLASSNAMES,
  appendGroupInSearch: false
};

// ../src/scripts/reducers/items.ts
var removeItem2 = (item) => {
  const { itemEl } = item;
  if (itemEl) {
    itemEl.remove();
    item.itemEl = void 0;
  }
};
function items(s, action, context) {
  let state = s;
  let update = true;
  switch (action.type) {
    case ActionType.ADD_ITEM: {
      action.item.selected = true;
      const el = action.item.element;
      if (el) {
        el.selected = true;
        el.setAttribute("selected", "");
      }
      state.push(action.item);
      break;
    }
    case ActionType.REMOVE_ITEM: {
      action.item.selected = false;
      const el = action.item.element;
      if (el) {
        el.selected = false;
        el.removeAttribute("selected");
        const select = el.parentElement;
        if (select && isHtmlSelectElement(select) && select.type === PassedElementTypes.SelectOne) {
          select.value = "";
        }
      }
      removeItem2(action.item);
      state = state.filter((choice) => choice.id !== action.item.id);
      break;
    }
    case ActionType.REMOVE_CHOICE: {
      removeItem2(action.choice);
      state = state.filter((item) => item.id !== action.choice.id);
      break;
    }
    case ActionType.HIGHLIGHT_ITEM: {
      const { highlighted } = action;
      const item = state.find((obj) => obj.id === action.item.id);
      if (item && item.highlighted !== highlighted) {
        item.highlighted = highlighted;
        if (context) {
          updateClassList(
            item,
            highlighted ? context.classNames.highlightedState : context.classNames.selectedState,
            highlighted ? context.classNames.selectedState : context.classNames.highlightedState
          );
        }
      }
      break;
    }
    default: {
      update = false;
      break;
    }
  }
  return { state, update };
}

// ../src/scripts/reducers/groups.ts
function groups(s, action) {
  let state = s;
  let update = true;
  switch (action.type) {
    case ActionType.ADD_GROUP: {
      state.push(action.group);
      break;
    }
    case ActionType.CLEAR_CHOICES: {
      state = [];
      break;
    }
    default: {
      update = false;
      break;
    }
  }
  return { state, update };
}

// ../src/scripts/reducers/choices.ts
function choices(s, action, context) {
  let state = s;
  let update = true;
  switch (action.type) {
    case ActionType.ADD_CHOICE: {
      state.push(action.choice);
      break;
    }
    case ActionType.REMOVE_CHOICE: {
      action.choice.choiceEl = void 0;
      if (action.choice.group) {
        action.choice.group.choices = action.choice.group.choices.filter((obj) => obj.id !== action.choice.id);
      }
      state = state.filter((obj) => obj.id !== action.choice.id);
      break;
    }
    case ActionType.ADD_ITEM:
    case ActionType.REMOVE_ITEM: {
      action.item.choiceEl = void 0;
      break;
    }
    case ActionType.FILTER_CHOICES: {
      const scoreLookup = [];
      action.results.forEach((result) => {
        scoreLookup[result.item.id] = result;
      });
      state.forEach((choice) => {
        const result = scoreLookup[choice.id];
        if (result !== void 0) {
          choice.score = result.score;
          choice.rank = result.rank;
          choice.active = true;
        } else {
          choice.score = 0;
          choice.rank = 0;
          choice.active = false;
        }
        if (context && context.appendGroupInSearch) {
          choice.choiceEl = void 0;
        }
      });
      break;
    }
    case ActionType.ACTIVATE_CHOICES: {
      state.forEach((choice) => {
        choice.active = action.active;
        if (context && context.appendGroupInSearch) {
          choice.choiceEl = void 0;
        }
      });
      break;
    }
    case ActionType.CLEAR_CHOICES: {
      state = [];
      break;
    }
    default: {
      update = false;
      break;
    }
  }
  return { state, update };
}

// ../src/scripts/store/store.ts
var reducers = {
  groups,
  items,
  choices
};
var Store = class {
  constructor(context) {
    this._state = this.defaultState;
    this._listeners = [];
    this._txn = 0;
    this._context = context;
  }
  // eslint-disable-next-line class-methods-use-this
  get defaultState() {
    return {
      groups: [],
      items: [],
      choices: []
    };
  }
  // eslint-disable-next-line class-methods-use-this
  changeSet(init) {
    return {
      groups: init,
      items: init,
      choices: init
    };
  }
  reset() {
    this._state = this.defaultState;
    const changes = this.changeSet(true);
    if (this._txn) {
      this._changeSet = changes;
    } else {
      this._listeners.forEach((l) => l(changes));
    }
  }
  subscribe(onChange) {
    this._listeners.push(onChange);
    return this;
  }
  dispatch(action) {
    const state = this._state;
    let hasChanges = false;
    const changes = this._changeSet || this.changeSet(false);
    Object.keys(reducers).forEach((key) => {
      const stateUpdate = reducers[key](state[key], action, this._context);
      if (stateUpdate.update) {
        hasChanges = true;
        changes[key] = true;
        state[key] = stateUpdate.state;
      }
    });
    if (hasChanges) {
      if (this._txn) {
        this._changeSet = changes;
      } else {
        this._listeners.forEach((l) => l(changes));
      }
    }
  }
  withTxn(func) {
    this._txn++;
    try {
      func();
    } finally {
      this._txn = Math.max(0, this._txn - 1);
      if (!this._txn) {
        const changeSet = this._changeSet;
        if (changeSet) {
          this._changeSet = void 0;
          this._listeners.forEach((l) => l(changeSet));
        }
      }
    }
  }
  /**
   * Get store object
   */
  get state() {
    return this._state;
  }
  /**
   * Get items from store
   */
  get items() {
    return this.state.items;
  }
  /**
   * Get highlighted items from store
   */
  get highlightedActiveItems() {
    return this.items.filter((item) => item.active && item.highlighted);
  }
  /**
   * Get choices from store
   */
  get choices() {
    return this.state.choices;
  }
  /**
   * Get active choices from store
   */
  get activeChoices() {
    return this.choices.filter((choice) => choice.active);
  }
  /**
   * Get choices that can be searched (excluding placeholders or disabled choices)
   */
  get searchableChoices() {
    const context = this._context;
    return this.choices.filter((choice) => !choice.placeholder && (context.searchDisabledChoices || !choice.disabled));
  }
  /**
   * Get groups from store
   */
  get groups() {
    return this.state.groups;
  }
  /**
   * Get active groups from store
   */
  get activeGroups() {
    return this.state.groups.filter((group) => {
      const isActive = group.active && !group.disabled;
      const hasActiveOptions = this.state.choices.some((choice) => choice.active && !choice.disabled);
      return isActive && hasActiveOptions;
    }, []);
  }
  inTxn() {
    return this._txn > 0;
  }
  /**
   * Get single choice by it's ID
   */
  getChoiceById(id) {
    return this.activeChoices.find((choice) => choice.id === id);
  }
  /**
   * Get group by group id
   */
  getGroupById(id) {
    return this.groups.find((group) => group.id === id);
  }
};

// ../src/scripts/interfaces/templates.ts
var NoticeTypes = {
  noChoices: "no-choices",
  noResults: "no-results",
  addChoice: "add-choice",
  generic: ""
};

// ../src/scripts/search/prefix-filter.ts
var SearchByPrefixFilter = class {
  constructor(config) {
    this._haystack = [];
    this._fields = config.searchFields;
  }
  index(data) {
    this._haystack = data;
  }
  reset() {
    this._haystack = [];
  }
  isEmptyIndex() {
    return !this._haystack.length;
  }
  search(_needle) {
    const fields = this._fields;
    if (!fields || !fields.length || !_needle) {
      return [];
    }
    const needle = _needle.toLowerCase();
    return this._haystack.filter((obj) => fields.some((field) => field in obj && obj[field].toLowerCase().startsWith(needle))).map((value, index) => {
      return {
        item: value,
        score: index,
        rank: index + 1
      };
    });
  }
};

// node_modules/fuse.js/dist/fuse.mjs
function isArray(value) {
  return !Array.isArray ? getTag(value) === "[object Array]" : Array.isArray(value);
}
function baseToString(value) {
  if (typeof value == "string") return value;
  if (typeof value === "bigint") return value.toString();
  const result = value + "";
  return result == "0" && 1 / value == -Infinity ? "-0" : result;
}
function toString(value) {
  return value == null ? "" : baseToString(value);
}
function isString(value) {
  return typeof value === "string";
}
function isNumber(value) {
  return typeof value === "number";
}
function isBoolean(value) {
  return value === true || value === false || isObjectLike(value) && getTag(value) == "[object Boolean]";
}
function isObject(value) {
  return typeof value === "object";
}
function isObjectLike(value) {
  return isObject(value) && value !== null;
}
function isDefined(value) {
  return value !== void 0 && value !== null;
}
function isBlank(value) {
  return !value.trim().length;
}
function getTag(value) {
  return value == null ? value === void 0 ? "[object Undefined]" : "[object Null]" : Object.prototype.toString.call(value);
}
var INCORRECT_INDEX_TYPE = "Incorrect 'index' type";
var INVALID_DOC_INDEX = "Invalid doc index: must be a non-negative integer within the bounds of the docs array";
var LOGICAL_SEARCH_INVALID_QUERY_FOR_KEY = (key) => `Invalid value for key ${key}`;
var PATTERN_LENGTH_TOO_LARGE = (max) => `Pattern length exceeds max of ${max}.`;
var MISSING_KEY_PROPERTY = (name) => `Missing ${name} property in key`;
var INVALID_KEY_WEIGHT_VALUE = (key) => `Property 'weight' in key '${key}' must be a positive integer`;
var FUSE_MATCH_TOKEN_SEARCH_UNSUPPORTED = "Fuse.match does not support useTokenSearch: token search requires corpus-level statistics (df, fieldCount) that a one-off string comparison does not have. Use new Fuse(...).search(...) instead.";
var hasOwn = Object.prototype.hasOwnProperty;
var KeyStore = class {
  constructor(keys) {
    this._keys = [];
    this._keyMap = {};
    let totalWeight = 0;
    keys.forEach((key) => {
      const obj = createKey(key);
      this._keys.push(obj);
      this._keyMap[obj.id] = obj;
      totalWeight += obj.weight;
    });
    this._keys.forEach((key) => {
      key.weight /= totalWeight;
    });
  }
  get(keyId) {
    return this._keyMap[keyId];
  }
  keys() {
    return this._keys;
  }
  toJSON() {
    return JSON.stringify(this._keys);
  }
};
function createKey(key) {
  let path = null;
  let id = null;
  let src = null;
  let weight = 1;
  let getFn = null;
  if (isString(key) || isArray(key)) {
    src = key;
    path = createKeyPath(key);
    id = createKeyId(key);
  } else {
    if (!hasOwn.call(key, "name")) throw new Error(MISSING_KEY_PROPERTY("name"));
    const name = key.name;
    src = name;
    if (hasOwn.call(key, "weight") && key.weight !== void 0) {
      weight = key.weight;
      if (weight <= 0) throw new Error(INVALID_KEY_WEIGHT_VALUE(createKeyId(name)));
    }
    path = createKeyPath(name);
    id = createKeyId(name);
    getFn = key.getFn ?? null;
  }
  return {
    path,
    id,
    weight,
    src,
    getFn
  };
}
function createKeyPath(key) {
  return isArray(key) ? key : key.split(".");
}
function createKeyId(key) {
  return isArray(key) ? key.join(".") : key;
}
function get(obj, path) {
  const list = [];
  let arr = false;
  const deepGet = (obj2, path2, index, arrayIndex) => {
    if (!isDefined(obj2)) return;
    if (!path2[index]) list.push(arrayIndex !== void 0 ? {
      v: obj2,
      i: arrayIndex
    } : obj2);
    else {
      const value = obj2[path2[index]];
      if (!isDefined(value)) return;
      if (index === path2.length - 1 && (isString(value) || isNumber(value) || isBoolean(value) || typeof value === "bigint")) list.push(arrayIndex !== void 0 ? {
        v: toString(value),
        i: arrayIndex
      } : toString(value));
      else if (isArray(value)) {
        arr = true;
        for (let i = 0, len = value.length; i < len; i += 1) deepGet(value[i], path2, index + 1, i);
      } else if (path2.length) deepGet(value, path2, index + 1, arrayIndex);
    }
  };
  deepGet(obj, isString(path) ? path.split(".") : path, 0);
  return arr ? list : list[0];
}
var MatchOptions = {
  includeMatches: false,
  findAllMatches: false,
  minMatchCharLength: 1
};
var BasicOptions = {
  isCaseSensitive: false,
  ignoreDiacritics: false,
  includeScore: false,
  keys: [],
  shouldSort: true,
  sortFn: (a, b) => a.score === b.score ? a.idx < b.idx ? -1 : 1 : a.score < b.score ? -1 : 1
};
var FuzzyOptions = {
  location: 0,
  threshold: 0.6,
  distance: 100
};
var AdvancedOptions = {
  useExtendedSearch: false,
  useTokenSearch: false,
  tokenize: void 0,
  tokenMatch: "any",
  getFn: get,
  ignoreLocation: false,
  ignoreFieldNorm: false,
  fieldNormWeight: 1
};
var Config = Object.freeze({
  ...BasicOptions,
  ...MatchOptions,
  ...FuzzyOptions,
  ...AdvancedOptions
});
function isWordSeparator(code) {
  return code >= 9 && code <= 13 || code === 32 || code === 160;
}
function norm(weight = 1, mantissa = 3) {
  const cache = /* @__PURE__ */ new Map();
  const m = Math.pow(10, mantissa);
  return {
    get(value) {
      let numTokens = 0;
      let inWord = false;
      for (let i = 0; i < value.length; i++) if (!isWordSeparator(value.charCodeAt(i))) {
        if (!inWord) {
          numTokens++;
          inWord = true;
        }
      } else inWord = false;
      if (numTokens === 0) numTokens = 1;
      if (cache.has(numTokens)) return cache.get(numTokens);
      const n = Math.round(m / Math.pow(numTokens, 0.5 * weight)) / m;
      cache.set(numTokens, n);
      return n;
    },
    clear() {
      cache.clear();
    }
  };
}
var FuseIndex = class {
  constructor({ getFn = Config.getFn, fieldNormWeight = Config.fieldNormWeight } = {}) {
    this.norm = norm(fieldNormWeight, 3);
    this.getFn = getFn;
    this.isCreated = false;
    this.docs = [];
    this.keys = [];
    this._keysMap = {};
    this.setIndexRecords();
  }
  setSources(docs = []) {
    this.docs = docs;
  }
  setIndexRecords(records = []) {
    this.records = records;
  }
  setKeys(keys = []) {
    this.keys = keys;
    this._keysMap = {};
    keys.forEach((key, idx) => {
      this._keysMap[key.id] = idx;
    });
  }
  create() {
    if (this.isCreated || !this.docs.length) return;
    this.isCreated = true;
    const len = this.docs.length;
    this.records = new Array(len);
    let recordCount = 0;
    if (isString(this.docs[0])) for (let i = 0; i < len; i++) {
      const record = this._createStringRecord(this.docs[i], i);
      if (record) this.records[recordCount++] = record;
    }
    else for (let i = 0; i < len; i++) this.records[recordCount++] = this._createObjectRecord(this.docs[i], i);
    this.records.length = recordCount;
    this.norm.clear();
  }
  add(doc, docIndex) {
    if (!Number.isInteger(docIndex) || docIndex < 0) throw new Error(INVALID_DOC_INDEX);
    if (isString(doc)) {
      const record2 = this._createStringRecord(doc, docIndex);
      if (record2) this.records.push(record2);
      return record2;
    }
    const record = this._createObjectRecord(doc, docIndex);
    this.records.push(record);
    return record;
  }
  removeAt(idx) {
    if (!Number.isInteger(idx) || idx < 0) throw new Error(INVALID_DOC_INDEX);
    for (let i = 0, len = this.records.length; i < len; i += 1) if (this.records[i].i === idx) {
      this.records.splice(i, 1);
      break;
    }
    for (let i = 0, len = this.records.length; i < len; i += 1) if (this.records[i].i > idx) this.records[i].i -= 1;
  }
  removeAll(indices) {
    const toRemove = /* @__PURE__ */ new Set();
    for (const v of indices) if (Number.isInteger(v) && v >= 0) toRemove.add(v);
    if (toRemove.size === 0) return;
    this.records = this.records.filter((r) => !toRemove.has(r.i));
    const sorted = Array.from(toRemove).sort((a, b) => a - b);
    for (const record of this.records) {
      let lo = 0;
      let hi = sorted.length;
      while (lo < hi) {
        const mid = lo + hi >>> 1;
        if (sorted[mid] < record.i) lo = mid + 1;
        else hi = mid;
      }
      record.i -= lo;
    }
  }
  getValueForItemAtKeyId(item, keyId) {
    return item[this._keysMap[keyId]];
  }
  size() {
    return this.records.length;
  }
  _createStringRecord(doc, docIndex) {
    if (!isDefined(doc) || isBlank(doc)) return null;
    return {
      v: doc,
      i: docIndex,
      n: this.norm.get(doc)
    };
  }
  _createObjectRecord(doc, docIndex) {
    const record = {
      i: docIndex,
      $: {}
    };
    for (let keyIndex = 0, keyLen = this.keys.length; keyIndex < keyLen; keyIndex++) {
      const key = this.keys[keyIndex];
      const value = key.getFn ? key.getFn(doc) : this.getFn(doc, key.path);
      if (!isDefined(value)) continue;
      if (isArray(value)) {
        const subRecords = [];
        for (let i = 0, len = value.length; i < len; i += 1) {
          const item = value[i];
          if (!isDefined(item)) continue;
          if (isString(item)) {
            if (!isBlank(item)) {
              const subRecord = {
                v: item,
                i,
                n: this.norm.get(item)
              };
              subRecords.push(subRecord);
            }
          } else if (isDefined(item.v)) {
            const text = isString(item.v) ? item.v : toString(item.v);
            if (!isBlank(text)) {
              const subRecord = {
                v: text,
                i: item.i,
                n: this.norm.get(text)
              };
              subRecords.push(subRecord);
            }
          }
        }
        record.$[keyIndex] = subRecords;
      } else if (isString(value) && !isBlank(value)) {
        const subRecord = {
          v: value,
          n: this.norm.get(value)
        };
        record.$[keyIndex] = subRecord;
      }
    }
    return record;
  }
  toJSON() {
    return {
      keys: this.keys.map(({ getFn, ...key }) => key),
      records: this.records
    };
  }
};
function createIndex(keys, docs, { getFn = Config.getFn, fieldNormWeight = Config.fieldNormWeight } = {}) {
  const myIndex = new FuseIndex({
    getFn,
    fieldNormWeight
  });
  myIndex.setKeys(keys.map(createKey));
  myIndex.setSources(docs);
  myIndex.create();
  return myIndex;
}
function parseIndex(data, { getFn = Config.getFn, fieldNormWeight = Config.fieldNormWeight } = {}) {
  const { keys, records } = data;
  const myIndex = new FuseIndex({
    getFn,
    fieldNormWeight
  });
  myIndex.setKeys(keys);
  myIndex.setIndexRecords(records);
  return myIndex;
}
function convertMaskToIndices(matchmask = [], minMatchCharLength = Config.minMatchCharLength) {
  const indices = [];
  let start = -1;
  let end = -1;
  let i = 0;
  for (let len = matchmask.length; i < len; i += 1) {
    const match = matchmask[i];
    if (match && start === -1) start = i;
    else if (!match && start !== -1) {
      end = i - 1;
      if (end - start + 1 >= minMatchCharLength) indices.push([start, end]);
      start = -1;
    }
  }
  if (matchmask[i - 1] && i - start >= minMatchCharLength) indices.push([start, i - 1]);
  return indices;
}
function search(text, pattern, patternAlphabet, { location = Config.location, distance = Config.distance, threshold = Config.threshold, findAllMatches = Config.findAllMatches, minMatchCharLength = Config.minMatchCharLength, includeMatches = Config.includeMatches, ignoreLocation = Config.ignoreLocation } = {}) {
  if (pattern.length > 32) throw new Error(PATTERN_LENGTH_TOO_LARGE(32));
  const patternLen = pattern.length;
  const textLen = text.length;
  const expectedLocation = Math.max(0, Math.min(location, textLen));
  let currentThreshold = threshold;
  let bestLocation = expectedLocation;
  const calcScore = (errors, currentLocation) => {
    const accuracy = errors / patternLen;
    if (ignoreLocation) return accuracy;
    const proximity = Math.abs(expectedLocation - currentLocation);
    if (!distance) return proximity ? 1 : accuracy;
    return accuracy + proximity / distance;
  };
  const computeMatches = minMatchCharLength > 1 || includeMatches;
  const matchMask = computeMatches ? Array(textLen) : [];
  let index;
  while ((index = text.indexOf(pattern, bestLocation)) > -1) {
    const score = calcScore(0, index);
    currentThreshold = Math.min(score, currentThreshold);
    bestLocation = index + patternLen;
    if (computeMatches) {
      let i = 0;
      while (i < patternLen) {
        matchMask[index + i] = 1;
        i += 1;
      }
    }
  }
  bestLocation = -1;
  let lastBitArr = [];
  let finalScore = 1;
  let bestErrors = 0;
  let binMax = patternLen + textLen;
  const mask = 1 << patternLen - 1;
  for (let i = 0; i < patternLen; i += 1) {
    let binMin = 0;
    let binMid = binMax;
    while (binMin < binMid) {
      if (calcScore(i, expectedLocation + binMid) <= currentThreshold) binMin = binMid;
      else binMax = binMid;
      binMid = Math.floor((binMax - binMin) / 2 + binMin);
    }
    binMax = binMid;
    let start = Math.max(1, expectedLocation - binMid + 1);
    const finish = findAllMatches ? textLen : Math.min(expectedLocation + binMid, textLen) + patternLen;
    const bitArr = Array(finish + 2);
    bitArr[finish + 1] = (1 << i) - 1;
    for (let j = finish; j >= start; j -= 1) {
      const currentLocation = j - 1;
      const charMatch = patternAlphabet[text[currentLocation]];
      bitArr[j] = (bitArr[j + 1] << 1 | 1) & charMatch;
      if (i) bitArr[j] |= (lastBitArr[j + 1] | lastBitArr[j]) << 1 | 1 | lastBitArr[j + 1];
      if (bitArr[j] & mask) {
        finalScore = calcScore(i, currentLocation);
        if (finalScore <= currentThreshold) {
          currentThreshold = finalScore;
          bestLocation = currentLocation;
          bestErrors = i;
          if (bestLocation <= expectedLocation) break;
          start = Math.max(1, 2 * expectedLocation - bestLocation);
        }
      }
    }
    if (calcScore(i + 1, expectedLocation) > currentThreshold) break;
    lastBitArr = bitArr;
  }
  if (computeMatches && bestLocation >= 0) {
    const matchEnd = Math.min(textLen - 1, bestLocation + patternLen - 1 + bestErrors);
    for (let k = bestLocation; k <= matchEnd; k += 1) if (patternAlphabet[text[k]]) matchMask[k] = 1;
  }
  const result = {
    isMatch: bestLocation >= 0,
    score: Math.max(1e-3, finalScore)
  };
  if (computeMatches) {
    const indices = convertMaskToIndices(matchMask, minMatchCharLength);
    if (!indices.length) result.isMatch = false;
    else if (includeMatches) result.indices = indices;
  }
  return result;
}
function createPatternAlphabet(pattern) {
  const mask = {};
  for (let i = 0, len = pattern.length; i < len; i += 1) {
    const char = pattern.charAt(i);
    mask[char] = (mask[char] || 0) | 1 << len - i - 1;
  }
  return mask;
}
function mergeIndices(indices) {
  if (indices.length <= 1) return indices;
  indices.sort((a, b) => a[0] - b[0] || a[1] - b[1]);
  const merged = [indices[0]];
  for (let i = 1, len = indices.length; i < len; i += 1) {
    const last = merged[merged.length - 1];
    const curr = indices[i];
    if (curr[0] <= last[1] + 1) last[1] = Math.max(last[1], curr[1]);
    else merged.push(curr);
  }
  return merged;
}
var NON_DECOMPOSABLE_MAP = {
  "\u0142": "l",
  "\u0141": "L",
  "\u0111": "d",
  "\u0110": "D",
  "\xF8": "o",
  "\xD8": "O",
  "\u0127": "h",
  "\u0126": "H",
  "\u0167": "t",
  "\u0166": "T",
  "\u0131": "i",
  "\xDF": "ss"
};
var NON_DECOMPOSABLE_RE = new RegExp("[" + Object.keys(NON_DECOMPOSABLE_MAP).join("") + "]", "g");
var stripDiacritics = typeof String.prototype.normalize === "function" ? (str) => str.normalize("NFD").replace(/[\u0300-\u036F\u0483-\u0489\u0591-\u05BD\u05BF\u05C1\u05C2\u05C4\u05C5\u05C7\u0610-\u061A\u064B-\u065F\u0670\u06D6-\u06DC\u06DF-\u06E4\u06E7\u06E8\u06EA-\u06ED\u0711\u0730-\u074A\u07A6-\u07B0\u07EB-\u07F3\u07FD\u0816-\u0819\u081B-\u0823\u0825-\u0827\u0829-\u082D\u0859-\u085B\u08D3-\u08E1\u08E3-\u0903\u093A-\u093C\u093E-\u094F\u0951-\u0957\u0962\u0963\u0981-\u0983\u09BC\u09BE-\u09C4\u09C7\u09C8\u09CB-\u09CD\u09D7\u09E2\u09E3\u09FE\u0A01-\u0A03\u0A3C\u0A3E-\u0A42\u0A47\u0A48\u0A4B-\u0A4D\u0A51\u0A70\u0A71\u0A75\u0A81-\u0A83\u0ABC\u0ABE-\u0AC5\u0AC7-\u0AC9\u0ACB-\u0ACD\u0AE2\u0AE3\u0AFA-\u0AFF\u0B01-\u0B03\u0B3C\u0B3E-\u0B44\u0B47\u0B48\u0B4B-\u0B4D\u0B56\u0B57\u0B62\u0B63\u0B82\u0BBE-\u0BC2\u0BC6-\u0BC8\u0BCA-\u0BCD\u0BD7\u0C00-\u0C04\u0C3E-\u0C44\u0C46-\u0C48\u0C4A-\u0C4D\u0C55\u0C56\u0C62\u0C63\u0C81-\u0C83\u0CBC\u0CBE-\u0CC4\u0CC6-\u0CC8\u0CCA-\u0CCD\u0CD5\u0CD6\u0CE2\u0CE3\u0D00-\u0D03\u0D3B\u0D3C\u0D3E-\u0D44\u0D46-\u0D48\u0D4A-\u0D4D\u0D57\u0D62\u0D63\u0D82\u0D83\u0DCA\u0DCF-\u0DD4\u0DD6\u0DD8-\u0DDF\u0DF2\u0DF3\u0E31\u0E34-\u0E3A\u0E47-\u0E4E\u0EB1\u0EB4-\u0EB9\u0EBB\u0EBC\u0EC8-\u0ECD\u0F18\u0F19\u0F35\u0F37\u0F39\u0F3E\u0F3F\u0F71-\u0F84\u0F86\u0F87\u0F8D-\u0F97\u0F99-\u0FBC\u0FC6\u102B-\u103E\u1056-\u1059\u105E-\u1060\u1062-\u1064\u1067-\u106D\u1071-\u1074\u1082-\u108D\u108F\u109A-\u109D\u135D-\u135F\u1712-\u1714\u1732-\u1734\u1752\u1753\u1772\u1773\u17B4-\u17D3\u17DD\u180B-\u180D\u1885\u1886\u18A9\u1920-\u192B\u1930-\u193B\u1A17-\u1A1B\u1A55-\u1A5E\u1A60-\u1A7C\u1A7F\u1AB0-\u1ABE\u1B00-\u1B04\u1B34-\u1B44\u1B6B-\u1B73\u1B80-\u1B82\u1BA1-\u1BAD\u1BE6-\u1BF3\u1C24-\u1C37\u1CD0-\u1CD2\u1CD4-\u1CE8\u1CED\u1CF2-\u1CF4\u1CF7-\u1CF9\u1DC0-\u1DF9\u1DFB-\u1DFF\u20D0-\u20F0\u2CEF-\u2CF1\u2D7F\u2DE0-\u2DFF\u302A-\u302F\u3099\u309A\uA66F-\uA672\uA674-\uA67D\uA69E\uA69F\uA6F0\uA6F1\uA802\uA806\uA80B\uA823-\uA827\uA880\uA881\uA8B4-\uA8C5\uA8E0-\uA8F1\uA8FF\uA926-\uA92D\uA947-\uA953\uA980-\uA983\uA9B3-\uA9C0\uA9E5\uAA29-\uAA36\uAA43\uAA4C\uAA4D\uAA7B-\uAA7D\uAAB0\uAAB2-\uAAB4\uAAB7\uAAB8\uAABE\uAABF\uAAC1\uAAEB-\uAAEF\uAAF5\uAAF6\uABE3-\uABEA\uABEC\uABED\uFB1E\uFE00-\uFE0F\uFE20-\uFE2F]/g, "").replace(NON_DECOMPOSABLE_RE, (ch) => NON_DECOMPOSABLE_MAP[ch]) : (str) => str;
var BitapSearch = class {
  constructor(pattern, { location = Config.location, threshold = Config.threshold, distance = Config.distance, includeMatches = Config.includeMatches, findAllMatches = Config.findAllMatches, minMatchCharLength = Config.minMatchCharLength, isCaseSensitive = Config.isCaseSensitive, ignoreDiacritics = Config.ignoreDiacritics, ignoreLocation = Config.ignoreLocation } = {}) {
    this.options = {
      location,
      threshold,
      distance,
      includeMatches,
      findAllMatches,
      minMatchCharLength,
      isCaseSensitive,
      ignoreDiacritics,
      ignoreLocation
    };
    pattern = isCaseSensitive ? pattern : pattern.toLowerCase();
    pattern = ignoreDiacritics ? stripDiacritics(pattern) : pattern;
    this.pattern = pattern;
    this.chunks = [];
    if (!this.pattern.length) return;
    const addChunk = (pattern2, startIndex) => {
      this.chunks.push({
        pattern: pattern2,
        alphabet: createPatternAlphabet(pattern2),
        startIndex
      });
    };
    const len = this.pattern.length;
    if (len > 32) {
      let i = 0;
      const remainder = len % 32;
      const end = len - remainder;
      while (i < end) {
        addChunk(this.pattern.substr(i, 32), i);
        i += 32;
      }
      if (remainder) {
        const startIndex = len - 32;
        addChunk(this.pattern.substr(startIndex), startIndex);
      }
    } else addChunk(this.pattern, 0);
  }
  searchIn(text) {
    const { isCaseSensitive, ignoreDiacritics, includeMatches } = this.options;
    text = isCaseSensitive ? text : text.toLowerCase();
    text = ignoreDiacritics ? stripDiacritics(text) : text;
    if (this.pattern === text) {
      if (text.length < this.options.minMatchCharLength) return {
        isMatch: false,
        score: 1
      };
      const result2 = {
        isMatch: true,
        score: 0
      };
      if (includeMatches) result2.indices = [[0, text.length - 1]];
      return result2;
    }
    const { location, distance, threshold, findAllMatches, minMatchCharLength, ignoreLocation } = this.options;
    const allIndices = [];
    let totalScore = 0;
    let hasMatches = false;
    this.chunks.forEach(({ pattern, alphabet, startIndex }) => {
      const { isMatch, score, indices } = search(text, pattern, alphabet, {
        location: location + startIndex,
        distance,
        threshold,
        findAllMatches,
        minMatchCharLength,
        includeMatches,
        ignoreLocation
      });
      if (isMatch) hasMatches = true;
      totalScore += score;
      if (isMatch && indices) allIndices.push(...indices);
    });
    const result = {
      isMatch: hasMatches,
      score: hasMatches ? totalScore / this.chunks.length : 1
    };
    if (hasMatches && includeMatches) result.indices = mergeIndices(allIndices);
    return result;
  }
};
var MULTI_MATCH_TYPES = /* @__PURE__ */ new Set(["fuzzy", "include"]);
function isInverse(type) {
  return type.startsWith("inverse");
}
var matchers = [
  {
    type: "exact",
    multiRegex: /^="(.*)"$/,
    singleRegex: /^=(.*)$/,
    create: (pattern) => ({
      type: "exact",
      search(text) {
        const isMatch = text === pattern;
        return {
          isMatch,
          score: isMatch ? 0 : 1,
          indices: [0, pattern.length - 1]
        };
      }
    })
  },
  {
    type: "include",
    multiRegex: /^'"(.*)"$/,
    singleRegex: /^'(.*)$/,
    create: (pattern) => ({
      type: "include",
      search(text) {
        let location = 0;
        let index;
        const indices = [];
        const patternLen = pattern.length;
        while ((index = text.indexOf(pattern, location)) > -1) {
          location = index + patternLen;
          indices.push([index, location - 1]);
        }
        const isMatch = !!indices.length;
        return {
          isMatch,
          score: isMatch ? 0 : 1,
          indices
        };
      }
    })
  },
  {
    type: "prefix-exact",
    multiRegex: /^\^"(.*)"$/,
    singleRegex: /^\^(.*)$/,
    create: (pattern) => ({
      type: "prefix-exact",
      search(text) {
        const isMatch = text.startsWith(pattern);
        return {
          isMatch,
          score: isMatch ? 0 : 1,
          indices: [0, pattern.length - 1]
        };
      }
    })
  },
  {
    type: "inverse-prefix-exact",
    multiRegex: /^!\^"(.*)"$/,
    singleRegex: /^!\^(.*)$/,
    create: (pattern) => ({
      type: "inverse-prefix-exact",
      search(text) {
        const isMatch = !text.startsWith(pattern);
        return {
          isMatch,
          score: isMatch ? 0 : 1,
          indices: [0, text.length - 1]
        };
      }
    })
  },
  {
    type: "inverse-suffix-exact",
    multiRegex: /^!"(.*)"\$$/,
    singleRegex: /^!(.*)\$$/,
    create: (pattern) => ({
      type: "inverse-suffix-exact",
      search(text) {
        const isMatch = !text.endsWith(pattern);
        return {
          isMatch,
          score: isMatch ? 0 : 1,
          indices: [0, text.length - 1]
        };
      }
    })
  },
  {
    type: "suffix-exact",
    multiRegex: /^"(.*)"\$$/,
    singleRegex: /^(.*)\$$/,
    create: (pattern) => ({
      type: "suffix-exact",
      search(text) {
        const isMatch = text.endsWith(pattern);
        return {
          isMatch,
          score: isMatch ? 0 : 1,
          indices: [text.length - pattern.length, text.length - 1]
        };
      }
    })
  },
  {
    type: "inverse-exact",
    multiRegex: /^!"(.*)"$/,
    singleRegex: /^!(.*)$/,
    create: (pattern) => ({
      type: "inverse-exact",
      search(text) {
        const isMatch = text.indexOf(pattern) === -1;
        return {
          isMatch,
          score: isMatch ? 0 : 1,
          indices: [0, text.length - 1]
        };
      }
    })
  },
  {
    type: "fuzzy",
    multiRegex: /^"(.*)"$/,
    singleRegex: /^(.*)$/,
    create: (pattern, options = {}) => {
      const bitap = new BitapSearch(pattern, {
        location: options.location ?? Config.location,
        threshold: options.threshold ?? Config.threshold,
        distance: options.distance ?? Config.distance,
        includeMatches: options.includeMatches ?? Config.includeMatches,
        findAllMatches: options.findAllMatches ?? Config.findAllMatches,
        minMatchCharLength: options.minMatchCharLength ?? Config.minMatchCharLength,
        isCaseSensitive: options.isCaseSensitive ?? Config.isCaseSensitive,
        ignoreDiacritics: options.ignoreDiacritics ?? Config.ignoreDiacritics,
        ignoreLocation: options.ignoreLocation ?? Config.ignoreLocation
      });
      return {
        type: "fuzzy",
        search(text) {
          return bitap.searchIn(text);
        }
      };
    }
  }
];
var matchersLen = matchers.length;
var ESCAPED_PIPE = "\0";
var OR_TOKEN = "|";
function tokenize(pattern) {
  const tokens = [];
  const len = pattern.length;
  let i = 0;
  while (i < len) {
    while (i < len && pattern[i] === " ") i++;
    if (i >= len) break;
    let j = i;
    while (j < len && pattern[j] !== " " && pattern[j] !== '"') j++;
    if (j < len && pattern[j] === '"') {
      j++;
      while (j < len) {
        if (pattern[j] === '"') {
          const next = j + 1;
          if (next >= len || pattern[next] === " ") {
            j++;
            break;
          }
          if (pattern[next] === "$" && (next + 1 >= len || pattern[next + 1] === " ")) {
            j += 2;
            break;
          }
        }
        j++;
      }
      tokens.push(pattern.substring(i, j));
      i = j;
    } else {
      while (j < len && pattern[j] !== " ") j++;
      tokens.push(pattern.substring(i, j));
      i = j;
    }
  }
  return tokens;
}
function getMatch(pattern, exp) {
  const matches = pattern.match(exp);
  return matches ? matches[1] : null;
}
function parseQuery(pattern, options = {}) {
  return pattern.replace(/\\\|/g, ESCAPED_PIPE).split(OR_TOKEN).map((item) => {
    const query = tokenize(item.replace(/\u0000/g, "|").trim()).filter((item2) => item2 && !!item2.trim());
    const results = [];
    for (let i = 0, len = query.length; i < len; i += 1) {
      const queryItem = query[i];
      let found = false;
      let idx = -1;
      while (!found && ++idx < matchersLen) {
        const def = matchers[idx];
        const token = getMatch(queryItem, def.multiRegex);
        if (token) {
          results.push(def.create(token, options));
          found = true;
        }
      }
      if (found) continue;
      idx = -1;
      while (++idx < matchersLen) {
        const def = matchers[idx];
        const token = getMatch(queryItem, def.singleRegex);
        if (token) {
          results.push(def.create(token, options));
          break;
        }
      }
    }
    return results;
  });
}
var ExtendedSearch = class {
  constructor(pattern, { isCaseSensitive = Config.isCaseSensitive, ignoreDiacritics = Config.ignoreDiacritics, includeMatches = Config.includeMatches, minMatchCharLength = Config.minMatchCharLength, ignoreLocation = Config.ignoreLocation, findAllMatches = Config.findAllMatches, location = Config.location, threshold = Config.threshold, distance = Config.distance } = {}) {
    this.query = null;
    this.options = {
      isCaseSensitive,
      ignoreDiacritics,
      includeMatches,
      minMatchCharLength,
      findAllMatches,
      ignoreLocation,
      location,
      threshold,
      distance
    };
    pattern = isCaseSensitive ? pattern : pattern.toLowerCase();
    pattern = ignoreDiacritics ? stripDiacritics(pattern) : pattern;
    this.pattern = pattern;
    this.query = parseQuery(this.pattern, this.options);
  }
  static condition(_, options) {
    return options.useExtendedSearch;
  }
  searchIn(text) {
    const query = this.query;
    if (!query) return {
      isMatch: false,
      score: 1
    };
    const { includeMatches, isCaseSensitive, ignoreDiacritics } = this.options;
    text = isCaseSensitive ? text : text.toLowerCase();
    text = ignoreDiacritics ? stripDiacritics(text) : text;
    let numMatches = 0;
    const allIndices = [];
    let totalScore = 0;
    let hasInverse = false;
    for (let i = 0, qLen = query.length; i < qLen; i += 1) {
      const searchers = query[i];
      allIndices.length = 0;
      numMatches = 0;
      hasInverse = false;
      for (let j = 0, pLen = searchers.length; j < pLen; j += 1) {
        const matcher = searchers[j];
        const { isMatch, indices, score } = matcher.search(text);
        if (isMatch) {
          numMatches += 1;
          totalScore += score;
          if (isInverse(matcher.type)) hasInverse = true;
          if (includeMatches) if (MULTI_MATCH_TYPES.has(matcher.type)) allIndices.push(...indices);
          else allIndices.push(indices);
        } else {
          totalScore = 0;
          numMatches = 0;
          allIndices.length = 0;
          hasInverse = false;
          break;
        }
      }
      if (numMatches) {
        const result = {
          isMatch: true,
          score: totalScore / numMatches
        };
        if (hasInverse) result.hasInverse = true;
        if (includeMatches) result.indices = mergeIndices(allIndices);
        return result;
      }
    }
    return {
      isMatch: false,
      score: 1
    };
  }
};
var registeredSearchers = [];
function register(...args) {
  registeredSearchers.push(...args);
}
function createSearcher(pattern, options) {
  for (let i = 0, len = registeredSearchers.length; i < len; i += 1) {
    const searcherClass = registeredSearchers[i];
    if (searcherClass.condition(pattern, options)) return new searcherClass(pattern, options);
  }
  return new BitapSearch(pattern, options);
}
var LogicalOperator = {
  AND: "$and",
  OR: "$or"
};
var KeyType = {
  PATH: "$path",
  PATTERN: "$val"
};
var isExpression = (query) => !!(query[LogicalOperator.AND] || query[LogicalOperator.OR]);
var isPath = (query) => !!query[KeyType.PATH];
var isLeaf = (query) => !isArray(query) && isObject(query) && !isExpression(query);
var convertToExplicit = (query) => ({ [LogicalOperator.AND]: Object.keys(query).map((key) => ({ [key]: query[key] })) });
function parse(query, options, { auto = true } = {}) {
  const next = (query2) => {
    if (isString(query2)) {
      const obj = {
        keyId: null,
        pattern: query2
      };
      if (auto) obj.searcher = createSearcher(query2, options);
      return obj;
    }
    const keys = Object.keys(query2);
    const isQueryPath = isPath(query2);
    if (!isQueryPath && keys.length > 1 && !isExpression(query2)) return next(convertToExplicit(query2));
    if (isLeaf(query2)) {
      const key = isQueryPath ? query2[KeyType.PATH] : keys[0];
      const pattern = isQueryPath ? query2[KeyType.PATTERN] : query2[key];
      if (!isString(pattern)) throw new Error(LOGICAL_SEARCH_INVALID_QUERY_FOR_KEY(key));
      const obj = {
        keyId: createKeyId(key),
        pattern
      };
      if (auto) obj.searcher = createSearcher(pattern, options);
      return obj;
    }
    const node = {
      children: [],
      operator: keys[0]
    };
    keys.forEach((key) => {
      const value = query2[key];
      if (isArray(value)) value.forEach((item) => {
        node.children.push(next(item));
      });
    });
    return node;
  };
  if (!isExpression(query)) query = convertToExplicit(query);
  return next(query);
}
function computeScoreSingle(matches, { ignoreFieldNorm = Config.ignoreFieldNorm }) {
  let totalScore = 1;
  matches.forEach(({ key, norm: norm3, score }) => {
    const weight = key ? key.weight : null;
    totalScore *= Math.pow(score === 0 && weight ? Number.EPSILON : score, (weight || 1) * (ignoreFieldNorm ? 1 : norm3));
  });
  return totalScore;
}
function computeScore(results, { ignoreFieldNorm = Config.ignoreFieldNorm }) {
  results.forEach((result) => {
    result.score = computeScoreSingle(result.matches, { ignoreFieldNorm });
  });
}
var MaxHeap = class {
  constructor(limit, comparator) {
    this.limit = limit;
    this.heap = [];
    this.comparator = comparator;
  }
  get size() {
    return this.heap.length;
  }
  insert(item) {
    if (this.size < this.limit) {
      this.heap.push(item);
      this._bubbleUp(this.size - 1);
    } else if (this.comparator(item, this.heap[0]) < 0) {
      this.heap[0] = item;
      this._sinkDown(0);
    }
  }
  extractSorted() {
    return this.heap.sort(this.comparator);
  }
  _bubbleUp(i) {
    const heap = this.heap;
    while (i > 0) {
      const parent = i - 1 >> 1;
      if (this.comparator(heap[i], heap[parent]) <= 0) break;
      const tmp = heap[i];
      heap[i] = heap[parent];
      heap[parent] = tmp;
      i = parent;
    }
  }
  _sinkDown(i) {
    const heap = this.heap;
    const len = heap.length;
    let largest = i;
    do {
      i = largest;
      const left = 2 * i + 1;
      const right = 2 * i + 2;
      if (left < len && this.comparator(heap[left], heap[largest]) > 0) largest = left;
      if (right < len && this.comparator(heap[right], heap[largest]) > 0) largest = right;
      if (largest !== i) {
        const tmp = heap[i];
        heap[i] = heap[largest];
        heap[largest] = tmp;
      }
    } while (largest !== i);
  }
};
function formatMatches(result) {
  const matches = [];
  result.matches.forEach((match) => {
    if (!isDefined(match.indices) || !match.indices.length) return;
    const obj = {
      indices: match.indices,
      value: match.value
    };
    if (match.key) obj.key = match.key.id;
    if (match.idx > -1) obj.refIndex = match.idx;
    matches.push(obj);
  });
  return matches;
}
function format(results, docs, { includeMatches = Config.includeMatches, includeScore = Config.includeScore } = {}) {
  return results.map((result) => {
    const { idx } = result;
    const data = {
      item: docs[idx],
      refIndex: idx
    };
    if (includeMatches) data.matches = formatMatches(result);
    if (includeScore) data.score = result.score;
    return data;
  });
}
var DEFAULT_TOKEN = /[\p{L}\p{M}\p{N}_]+/gu;
var warned = /* @__PURE__ */ new WeakSet();
function warnNonGlobal(regex) {
  if (!warned.has(regex)) {
    warned.add(regex);
    console.warn(`[Fuse] tokenize regex ${regex} lacks the global flag; only the first match per text will be returned. Add the 'g' flag.`);
  }
}
function resolveTokenize(tokenize2) {
  if (typeof tokenize2 === "function") {
    let validated = false;
    return (text) => {
      const result = tokenize2(text);
      if (!validated) {
        validated = true;
        if (!Array.isArray(result) || result.some((t) => typeof t !== "string")) throw new Error(`[Fuse] tokenize function must return string[]; received ${Array.isArray(result) ? "array containing non-strings" : typeof result}.`);
      }
      return result;
    };
  }
  if (tokenize2 instanceof RegExp) {
    if (!tokenize2.global) warnNonGlobal(tokenize2);
    return (text) => text.match(tokenize2) || [];
  }
  return (text) => text.match(DEFAULT_TOKEN) || [];
}
function createAnalyzer({ isCaseSensitive = false, ignoreDiacritics = false, tokenize: tokenize2 } = {}) {
  const tokenizeFn = resolveTokenize(tokenize2);
  return { tokenize(text) {
    if (!isCaseSensitive) text = text.toLowerCase();
    if (ignoreDiacritics) text = stripDiacritics(text);
    return tokenizeFn(text);
  } };
}
var TokenSearch = class {
  static condition(_, options) {
    return options.useTokenSearch;
  }
  constructor(pattern, options) {
    this.options = options;
    this.analyzer = createAnalyzer({
      isCaseSensitive: options.isCaseSensitive,
      ignoreDiacritics: options.ignoreDiacritics,
      tokenize: options.tokenize
    });
    const queryTerms = this.analyzer.tokenize(pattern);
    const { df, fieldCount } = options._invertedIndex;
    this.termSearchers = [];
    this.idfWeights = [];
    for (const term of queryTerms) {
      this.termSearchers.push(new BitapSearch(term, {
        location: options.location,
        threshold: options.threshold,
        distance: options.distance,
        includeMatches: options.includeMatches,
        findAllMatches: options.findAllMatches,
        minMatchCharLength: options.minMatchCharLength,
        isCaseSensitive: options.isCaseSensitive,
        ignoreDiacritics: options.ignoreDiacritics,
        ignoreLocation: true
      }));
      const docFreq = df.get(term) || 0;
      const idf = Math.log(1 + (fieldCount - docFreq + 0.5) / (docFreq + 0.5));
      this.idfWeights.push(idf);
    }
    this.combineAll = options.tokenMatch === "all";
    this.numTerms = this.termSearchers.length;
    this.useMask = this.numTerms <= 31;
  }
  searchIn(text) {
    if (!this.termSearchers.length) return {
      isMatch: false,
      score: 1
    };
    const allIndices = [];
    let weightedScore = 0;
    let maxPossibleScore = 0;
    let matchedCount = 0;
    let matchedMask = 0;
    const matchedTerms = this.combineAll && !this.useMask ? /* @__PURE__ */ new Set() : null;
    for (let i = 0; i < this.termSearchers.length; i++) {
      const result = this.termSearchers[i].searchIn(text);
      const idf = this.idfWeights[i];
      maxPossibleScore += idf;
      if (result.isMatch) {
        matchedCount++;
        weightedScore += idf * (1 - result.score);
        if (result.indices) allIndices.push(...result.indices);
        if (this.combineAll) if (this.useMask) matchedMask |= 1 << i;
        else matchedTerms.add(i);
      }
    }
    if (matchedCount === 0) return {
      isMatch: false,
      score: 1
    };
    const normalized = maxPossibleScore > 0 ? 1 - weightedScore / maxPossibleScore : 0;
    const searchResult = {
      isMatch: true,
      score: Math.max(1e-3, normalized)
    };
    if (this.options.includeMatches && allIndices.length) searchResult.indices = mergeIndices(allIndices);
    if (this.combineAll) {
      if (this.useMask) searchResult.matchedMask = matchedMask;
      else searchResult.matchedTerms = matchedTerms;
      searchResult.termCount = this.numTerms;
    }
    return searchResult;
  }
};
function addField(index, text, docIdx, analyzer) {
  const tokens = analyzer.tokenize(text);
  if (!tokens.length) return;
  index.fieldCount++;
  index.docFieldCount.set(docIdx, (index.docFieldCount.get(docIdx) || 0) + 1);
  const distinctTerms = new Set(tokens);
  let perDocTerms = index.docTermFieldHits.get(docIdx);
  if (!perDocTerms) {
    perDocTerms = /* @__PURE__ */ new Map();
    index.docTermFieldHits.set(docIdx, perDocTerms);
  }
  for (const term of distinctTerms) {
    perDocTerms.set(term, (perDocTerms.get(term) || 0) + 1);
    index.df.set(term, (index.df.get(term) || 0) + 1);
  }
}
function ingestRecord(index, record, keyCount, analyzer) {
  const { i: docIdx, v, $: fields } = record;
  if (v !== void 0) {
    addField(index, v, docIdx, analyzer);
    return;
  }
  if (!fields) return;
  for (let keyIdx = 0; keyIdx < keyCount; keyIdx++) {
    const value = fields[keyIdx];
    if (!value) continue;
    if (Array.isArray(value)) for (const sub of value) addField(index, sub.v, docIdx, analyzer);
    else addField(index, value.v, docIdx, analyzer);
  }
}
function buildInvertedIndex(records, keyCount, analyzer) {
  const index = {
    fieldCount: 0,
    df: /* @__PURE__ */ new Map(),
    docFieldCount: /* @__PURE__ */ new Map(),
    docTermFieldHits: /* @__PURE__ */ new Map()
  };
  for (const record of records) ingestRecord(index, record, keyCount, analyzer);
  return index;
}
function addToInvertedIndex(index, record, keyCount, analyzer) {
  ingestRecord(index, record, keyCount, analyzer);
}
function removeFromInvertedIndex(index, docIdx) {
  const fieldCount = index.docFieldCount.get(docIdx);
  if (fieldCount === void 0) return;
  index.fieldCount -= fieldCount;
  index.docFieldCount.delete(docIdx);
  const perDocTerms = index.docTermFieldHits.get(docIdx);
  if (!perDocTerms) return;
  for (const [term, hits] of perDocTerms) {
    const next = (index.df.get(term) || 0) - hits;
    if (next <= 0) index.df.delete(term);
    else index.df.set(term, next);
  }
  index.docTermFieldHits.delete(docIdx);
}
function removeAndShiftInvertedIndex(index, removedIndices) {
  if (removedIndices.length === 0) return;
  const sorted = Array.from(new Set(removedIndices)).sort((a, b) => a - b);
  for (const idx of sorted) removeFromInvertedIndex(index, idx);
  const shift = (oldIdx) => {
    let lo = 0;
    let hi = sorted.length;
    while (lo < hi) {
      const mid = lo + hi >>> 1;
      if (sorted[mid] < oldIdx) lo = mid + 1;
      else hi = mid;
    }
    return oldIdx - lo;
  };
  const firstRemoved = sorted[0];
  const shiftedDocFieldCount = /* @__PURE__ */ new Map();
  for (const [oldKey, count] of index.docFieldCount) shiftedDocFieldCount.set(oldKey > firstRemoved ? shift(oldKey) : oldKey, count);
  index.docFieldCount = shiftedDocFieldCount;
  const shiftedDocTermFieldHits = /* @__PURE__ */ new Map();
  for (const [oldKey, terms] of index.docTermFieldHits) shiftedDocTermFieldHits.set(oldKey > firstRemoved ? shift(oldKey) : oldKey, terms);
  index.docTermFieldHits = shiftedDocTermFieldHits;
}
var Fuse = class {
  constructor(docs, options, index) {
    this.options = {
      ...Config,
      ...options
    };
    if (this.options.useExtendedSearch && false) ;
    if (this.options.useTokenSearch && false) ;
    this._keyStore = new KeyStore(this.options.keys);
    this._docs = docs;
    this._myIndex = null;
    this._invertedIndex = null;
    this.setCollection(docs, index);
    this._lastQuery = null;
    this._lastSearcher = null;
  }
  _getSearcher(query) {
    if (this._lastQuery === query) return this._lastSearcher;
    const searcher = createSearcher(query, this._invertedIndex ? {
      ...this.options,
      _invertedIndex: this._invertedIndex
    } : this.options);
    this._lastQuery = query;
    this._lastSearcher = searcher;
    return searcher;
  }
  setCollection(docs, index) {
    this._docs = docs;
    if (index && !(index instanceof FuseIndex)) throw new Error(INCORRECT_INDEX_TYPE);
    this._myIndex = index || createIndex(this.options.keys, this._docs, {
      getFn: this.options.getFn,
      fieldNormWeight: this.options.fieldNormWeight
    });
    if (this.options.useTokenSearch) {
      const analyzer = createAnalyzer({
        isCaseSensitive: this.options.isCaseSensitive,
        ignoreDiacritics: this.options.ignoreDiacritics,
        tokenize: this.options.tokenize
      });
      this._invertedIndex = buildInvertedIndex(this._myIndex.records, this._myIndex.keys.length, analyzer);
    }
    this._invalidateSearcherCache();
  }
  add(doc) {
    if (!isDefined(doc)) return;
    this._docs.push(doc);
    const record = this._myIndex.add(doc, this._docs.length - 1);
    if (this._invertedIndex && record) {
      const analyzer = createAnalyzer({
        isCaseSensitive: this.options.isCaseSensitive,
        ignoreDiacritics: this.options.ignoreDiacritics,
        tokenize: this.options.tokenize
      });
      addToInvertedIndex(this._invertedIndex, record, this._myIndex.keys.length, analyzer);
    }
    this._invalidateSearcherCache();
  }
  remove(predicate = () => false) {
    const results = [];
    const indicesToRemove = [];
    for (let i = 0, len = this._docs.length; i < len; i += 1) if (predicate(this._docs[i], i)) {
      results.push(this._docs[i]);
      indicesToRemove.push(i);
    }
    if (indicesToRemove.length) {
      if (this._invertedIndex) removeAndShiftInvertedIndex(this._invertedIndex, indicesToRemove);
      const toRemove = new Set(indicesToRemove);
      this._docs = this._docs.filter((_, i) => !toRemove.has(i));
      this._myIndex.removeAll(indicesToRemove);
      this._invalidateSearcherCache();
    }
    return results;
  }
  removeAt(idx) {
    if (!Number.isInteger(idx) || idx < 0 || idx >= this._docs.length) throw new Error(INVALID_DOC_INDEX);
    if (this._invertedIndex) removeAndShiftInvertedIndex(this._invertedIndex, [idx]);
    const doc = this._docs.splice(idx, 1)[0];
    this._myIndex.removeAt(idx);
    this._invalidateSearcherCache();
    return doc;
  }
  _invalidateSearcherCache() {
    this._lastQuery = null;
    this._lastSearcher = null;
  }
  getIndex() {
    return this._myIndex;
  }
  _normalizedKeys() {
    return this._myIndex.keys.map((key) => this._keyStore.get(key.id) || key);
  }
  search(query, options) {
    const { limit = -1 } = options || {};
    const { includeMatches, includeScore, shouldSort, sortFn, ignoreFieldNorm } = this.options;
    if (isString(query) && !query.trim()) {
      let docs = this._docs.map((item, idx) => ({
        item,
        refIndex: idx
      }));
      if (isNumber(limit) && limit > -1) docs = docs.slice(0, limit);
      return docs;
    }
    const useHeap = shouldSort && isNumber(limit) && limit > 0 && isString(query);
    const comparator = sortFn;
    const stable = (a, b) => comparator(a, b) || a.idx - b.idx;
    let results;
    if (useHeap) {
      const heap = new MaxHeap(limit, stable);
      if (isString(this._docs[0])) this._searchStringList(query, {
        heap,
        ignoreFieldNorm
      });
      else this._searchObjectList(query, {
        heap,
        ignoreFieldNorm
      });
      results = heap.extractSorted();
    } else {
      results = isString(query) ? isString(this._docs[0]) ? this._searchStringList(query) : this._searchObjectList(query) : this._searchLogical(query);
      computeScore(results, { ignoreFieldNorm });
      if (shouldSort) results.sort(isString(query) ? stable : comparator);
      if (isNumber(limit) && limit > -1) results = results.slice(0, limit);
    }
    return format(results, this._docs, {
      includeMatches,
      includeScore
    });
  }
  _searchStringList(query, { heap, ignoreFieldNorm } = {}) {
    const searcher = this._getSearcher(query);
    const requireAllTokens = this.options.useTokenSearch && this.options.tokenMatch === "all";
    const { records } = this._myIndex;
    const results = heap ? null : [];
    records.forEach(({ v: text, i: idx, n: norm3 }) => {
      if (!isDefined(text)) return;
      const searchResult = searcher.searchIn(text);
      if (searchResult.isMatch) {
        const match = {
          score: searchResult.score,
          value: text,
          norm: norm3,
          indices: searchResult.indices
        };
        if (requireAllTokens) {
          match.matchedMask = searchResult.matchedMask;
          match.matchedTerms = searchResult.matchedTerms;
          match.termCount = searchResult.termCount;
        }
        const matches = [match];
        if (!requireAllTokens || this._coversAllTokens(matches)) {
          const result = {
            item: text,
            idx,
            matches
          };
          if (heap) {
            result.score = computeScoreSingle(result.matches, { ignoreFieldNorm });
            heap.insert(result);
          } else results.push(result);
        }
      }
    });
    return results;
  }
  _searchLogical(query) {
    const expression = parse(query, this.options);
    const keys = this._normalizedKeys();
    const evaluate = (node, item, idx) => {
      if (!("children" in node)) {
        const { keyId, searcher } = node;
        let matches;
        if (keyId === null) {
          matches = [];
          keys.forEach((key, keyIndex) => {
            matches.push(...this._findMatches({
              key,
              value: item[keyIndex],
              searcher
            }));
          });
        } else matches = this._findMatches({
          key: this._keyStore.get(keyId),
          value: this._myIndex.getValueForItemAtKeyId(item, keyId),
          searcher
        });
        if (matches && matches.length) return [{
          idx,
          item,
          matches
        }];
        return [];
      }
      const { children, operator } = node;
      const res = [];
      for (let i = 0, len = children.length; i < len; i += 1) {
        const child = children[i];
        const result = evaluate(child, item, idx);
        if (result.length) res.push(...result);
        else if (operator === LogicalOperator.AND) return [];
      }
      return res;
    };
    const records = this._myIndex.records;
    const resultMap = /* @__PURE__ */ new Map();
    const results = [];
    records.forEach(({ $: item, i: idx }) => {
      if (isDefined(item)) {
        const expResults = evaluate(expression, item, idx);
        if (expResults.length) {
          if (!resultMap.has(idx)) {
            resultMap.set(idx, {
              idx,
              item,
              matches: []
            });
            results.push(resultMap.get(idx));
          }
          expResults.forEach(({ matches }) => {
            resultMap.get(idx).matches.push(...matches);
          });
        }
      }
    });
    return results;
  }
  _searchObjectList(query, { heap, ignoreFieldNorm } = {}) {
    const searcher = this._getSearcher(query);
    const requireAllTokens = this.options.useTokenSearch && this.options.tokenMatch === "all";
    const { records } = this._myIndex;
    const keys = this._normalizedKeys();
    const results = heap ? null : [];
    records.forEach(({ $: item, i: idx }) => {
      if (!isDefined(item)) return;
      const matches = [];
      let anyKeyFailed = false;
      let hasInverse = false;
      keys.forEach((key, keyIndex) => {
        const keyMatches = this._findMatches({
          key,
          value: item[keyIndex],
          searcher
        });
        if (keyMatches.length) {
          matches.push(...keyMatches);
          if (keyMatches[0].hasInverse) hasInverse = true;
        } else anyKeyFailed = true;
      });
      if (hasInverse && anyKeyFailed) return;
      if (matches.length && (!requireAllTokens || this._coversAllTokens(matches))) {
        const result = {
          idx,
          item,
          matches
        };
        if (heap) {
          result.score = computeScoreSingle(result.matches, { ignoreFieldNorm });
          heap.insert(result);
        } else results.push(result);
      }
    });
    return results;
  }
  _findMatches({ key, value, searcher }) {
    if (!isDefined(value)) return [];
    const matches = [];
    if (isArray(value)) value.forEach(({ v: text, i: idx, n: norm3 }) => {
      if (!isDefined(text)) return;
      const searchResult = searcher.searchIn(text);
      if (searchResult.isMatch) {
        const match = {
          score: searchResult.score,
          key,
          value: text,
          idx,
          norm: norm3,
          indices: searchResult.indices,
          hasInverse: searchResult.hasInverse
        };
        if (searchResult.termCount !== void 0) {
          match.matchedMask = searchResult.matchedMask;
          match.matchedTerms = searchResult.matchedTerms;
          match.termCount = searchResult.termCount;
        }
        matches.push(match);
      }
    });
    else {
      const { v: text, n: norm3 } = value;
      const searchResult = searcher.searchIn(text);
      if (searchResult.isMatch) {
        const match = {
          score: searchResult.score,
          key,
          value: text,
          norm: norm3,
          indices: searchResult.indices,
          hasInverse: searchResult.hasInverse
        };
        if (searchResult.termCount !== void 0) {
          match.matchedMask = searchResult.matchedMask;
          match.matchedTerms = searchResult.matchedTerms;
          match.termCount = searchResult.termCount;
        }
        matches.push(match);
      }
    }
    return matches;
  }
  _coversAllTokens(matches) {
    const termCount = matches.length ? matches[0].termCount : void 0;
    if (termCount === void 0) return true;
    if (termCount <= 31) {
      let coverage2 = 0;
      for (let i = 0; i < matches.length; i++) coverage2 |= matches[i].matchedMask || 0;
      return coverage2 === 2 ** termCount - 1;
    }
    const coverage = /* @__PURE__ */ new Set();
    for (let i = 0; i < matches.length; i++) {
      const terms = matches[i].matchedTerms;
      if (terms) for (const t of terms) coverage.add(t);
    }
    return coverage.size === termCount;
  }
};
Fuse.version = "7.5.0";
Fuse.createIndex = createIndex;
Fuse.parseIndex = parseIndex;
Fuse.config = Config;
Fuse.match = function(pattern, text, options) {
  if (options && options.useTokenSearch) throw new Error(FUSE_MATCH_TOKEN_SEARCH_UNSUPPORTED);
  return createSearcher(pattern, {
    ...Config,
    ...options
  }).searchIn(text);
};
Fuse.parseQuery = parse;
register(ExtendedSearch);
register(TokenSearch);
Fuse.use = function(...plugins) {
  plugins.forEach((plugin) => register(plugin));
};
var entry_default = Fuse;

// node_modules/fuse.js/dist/fuse.basic.mjs
function isArray2(value) {
  return !Array.isArray ? getTag2(value) === "[object Array]" : Array.isArray(value);
}
function baseToString2(value) {
  if (typeof value == "string") return value;
  if (typeof value === "bigint") return value.toString();
  const result = value + "";
  return result == "0" && 1 / value == -Infinity ? "-0" : result;
}
function toString2(value) {
  return value == null ? "" : baseToString2(value);
}
function isString2(value) {
  return typeof value === "string";
}
function isNumber2(value) {
  return typeof value === "number";
}
function isBoolean2(value) {
  return value === true || value === false || isObjectLike2(value) && getTag2(value) == "[object Boolean]";
}
function isObject2(value) {
  return typeof value === "object";
}
function isObjectLike2(value) {
  return isObject2(value) && value !== null;
}
function isDefined2(value) {
  return value !== void 0 && value !== null;
}
function isBlank2(value) {
  return !value.trim().length;
}
function getTag2(value) {
  return value == null ? value === void 0 ? "[object Undefined]" : "[object Null]" : Object.prototype.toString.call(value);
}
var EXTENDED_SEARCH_UNAVAILABLE = "Extended search is not available";
var LOGICAL_SEARCH_UNAVAILABLE = "Logical search is not available";
var TOKEN_SEARCH_UNAVAILABLE = "Token search is not available";
var INCORRECT_INDEX_TYPE2 = "Incorrect 'index' type";
var INVALID_DOC_INDEX2 = "Invalid doc index: must be a non-negative integer within the bounds of the docs array";
var LOGICAL_SEARCH_INVALID_QUERY_FOR_KEY2 = (key) => `Invalid value for key ${key}`;
var PATTERN_LENGTH_TOO_LARGE2 = (max) => `Pattern length exceeds max of ${max}.`;
var MISSING_KEY_PROPERTY2 = (name) => `Missing ${name} property in key`;
var INVALID_KEY_WEIGHT_VALUE2 = (key) => `Property 'weight' in key '${key}' must be a positive integer`;
var FUSE_MATCH_TOKEN_SEARCH_UNSUPPORTED2 = "Fuse.match does not support useTokenSearch: token search requires corpus-level statistics (df, fieldCount) that a one-off string comparison does not have. Use new Fuse(...).search(...) instead.";
var hasOwn2 = Object.prototype.hasOwnProperty;
var KeyStore2 = class {
  constructor(keys) {
    this._keys = [];
    this._keyMap = {};
    let totalWeight = 0;
    keys.forEach((key) => {
      const obj = createKey2(key);
      this._keys.push(obj);
      this._keyMap[obj.id] = obj;
      totalWeight += obj.weight;
    });
    this._keys.forEach((key) => {
      key.weight /= totalWeight;
    });
  }
  get(keyId) {
    return this._keyMap[keyId];
  }
  keys() {
    return this._keys;
  }
  toJSON() {
    return JSON.stringify(this._keys);
  }
};
function createKey2(key) {
  let path = null;
  let id = null;
  let src = null;
  let weight = 1;
  let getFn = null;
  if (isString2(key) || isArray2(key)) {
    src = key;
    path = createKeyPath2(key);
    id = createKeyId2(key);
  } else {
    if (!hasOwn2.call(key, "name")) throw new Error(MISSING_KEY_PROPERTY2("name"));
    const name = key.name;
    src = name;
    if (hasOwn2.call(key, "weight") && key.weight !== void 0) {
      weight = key.weight;
      if (weight <= 0) throw new Error(INVALID_KEY_WEIGHT_VALUE2(createKeyId2(name)));
    }
    path = createKeyPath2(name);
    id = createKeyId2(name);
    getFn = key.getFn ?? null;
  }
  return {
    path,
    id,
    weight,
    src,
    getFn
  };
}
function createKeyPath2(key) {
  return isArray2(key) ? key : key.split(".");
}
function createKeyId2(key) {
  return isArray2(key) ? key.join(".") : key;
}
function get2(obj, path) {
  const list = [];
  let arr = false;
  const deepGet = (obj2, path2, index, arrayIndex) => {
    if (!isDefined2(obj2)) return;
    if (!path2[index]) list.push(arrayIndex !== void 0 ? {
      v: obj2,
      i: arrayIndex
    } : obj2);
    else {
      const value = obj2[path2[index]];
      if (!isDefined2(value)) return;
      if (index === path2.length - 1 && (isString2(value) || isNumber2(value) || isBoolean2(value) || typeof value === "bigint")) list.push(arrayIndex !== void 0 ? {
        v: toString2(value),
        i: arrayIndex
      } : toString2(value));
      else if (isArray2(value)) {
        arr = true;
        for (let i = 0, len = value.length; i < len; i += 1) deepGet(value[i], path2, index + 1, i);
      } else if (path2.length) deepGet(value, path2, index + 1, arrayIndex);
    }
  };
  deepGet(obj, isString2(path) ? path.split(".") : path, 0);
  return arr ? list : list[0];
}
var MatchOptions2 = {
  includeMatches: false,
  findAllMatches: false,
  minMatchCharLength: 1
};
var BasicOptions2 = {
  isCaseSensitive: false,
  ignoreDiacritics: false,
  includeScore: false,
  keys: [],
  shouldSort: true,
  sortFn: (a, b) => a.score === b.score ? a.idx < b.idx ? -1 : 1 : a.score < b.score ? -1 : 1
};
var FuzzyOptions2 = {
  location: 0,
  threshold: 0.6,
  distance: 100
};
var AdvancedOptions2 = {
  useExtendedSearch: false,
  useTokenSearch: false,
  tokenize: void 0,
  tokenMatch: "any",
  getFn: get2,
  ignoreLocation: false,
  ignoreFieldNorm: false,
  fieldNormWeight: 1
};
var Config2 = Object.freeze({
  ...BasicOptions2,
  ...MatchOptions2,
  ...FuzzyOptions2,
  ...AdvancedOptions2
});
function isWordSeparator2(code) {
  return code >= 9 && code <= 13 || code === 32 || code === 160;
}
function norm2(weight = 1, mantissa = 3) {
  const cache = /* @__PURE__ */ new Map();
  const m = Math.pow(10, mantissa);
  return {
    get(value) {
      let numTokens = 0;
      let inWord = false;
      for (let i = 0; i < value.length; i++) if (!isWordSeparator2(value.charCodeAt(i))) {
        if (!inWord) {
          numTokens++;
          inWord = true;
        }
      } else inWord = false;
      if (numTokens === 0) numTokens = 1;
      if (cache.has(numTokens)) return cache.get(numTokens);
      const n = Math.round(m / Math.pow(numTokens, 0.5 * weight)) / m;
      cache.set(numTokens, n);
      return n;
    },
    clear() {
      cache.clear();
    }
  };
}
var FuseIndex2 = class {
  constructor({ getFn = Config2.getFn, fieldNormWeight = Config2.fieldNormWeight } = {}) {
    this.norm = norm2(fieldNormWeight, 3);
    this.getFn = getFn;
    this.isCreated = false;
    this.docs = [];
    this.keys = [];
    this._keysMap = {};
    this.setIndexRecords();
  }
  setSources(docs = []) {
    this.docs = docs;
  }
  setIndexRecords(records = []) {
    this.records = records;
  }
  setKeys(keys = []) {
    this.keys = keys;
    this._keysMap = {};
    keys.forEach((key, idx) => {
      this._keysMap[key.id] = idx;
    });
  }
  create() {
    if (this.isCreated || !this.docs.length) return;
    this.isCreated = true;
    const len = this.docs.length;
    this.records = new Array(len);
    let recordCount = 0;
    if (isString2(this.docs[0])) for (let i = 0; i < len; i++) {
      const record = this._createStringRecord(this.docs[i], i);
      if (record) this.records[recordCount++] = record;
    }
    else for (let i = 0; i < len; i++) this.records[recordCount++] = this._createObjectRecord(this.docs[i], i);
    this.records.length = recordCount;
    this.norm.clear();
  }
  add(doc, docIndex) {
    if (!Number.isInteger(docIndex) || docIndex < 0) throw new Error(INVALID_DOC_INDEX2);
    if (isString2(doc)) {
      const record2 = this._createStringRecord(doc, docIndex);
      if (record2) this.records.push(record2);
      return record2;
    }
    const record = this._createObjectRecord(doc, docIndex);
    this.records.push(record);
    return record;
  }
  removeAt(idx) {
    if (!Number.isInteger(idx) || idx < 0) throw new Error(INVALID_DOC_INDEX2);
    for (let i = 0, len = this.records.length; i < len; i += 1) if (this.records[i].i === idx) {
      this.records.splice(i, 1);
      break;
    }
    for (let i = 0, len = this.records.length; i < len; i += 1) if (this.records[i].i > idx) this.records[i].i -= 1;
  }
  removeAll(indices) {
    const toRemove = /* @__PURE__ */ new Set();
    for (const v of indices) if (Number.isInteger(v) && v >= 0) toRemove.add(v);
    if (toRemove.size === 0) return;
    this.records = this.records.filter((r) => !toRemove.has(r.i));
    const sorted = Array.from(toRemove).sort((a, b) => a - b);
    for (const record of this.records) {
      let lo = 0;
      let hi = sorted.length;
      while (lo < hi) {
        const mid = lo + hi >>> 1;
        if (sorted[mid] < record.i) lo = mid + 1;
        else hi = mid;
      }
      record.i -= lo;
    }
  }
  getValueForItemAtKeyId(item, keyId) {
    return item[this._keysMap[keyId]];
  }
  size() {
    return this.records.length;
  }
  _createStringRecord(doc, docIndex) {
    if (!isDefined2(doc) || isBlank2(doc)) return null;
    return {
      v: doc,
      i: docIndex,
      n: this.norm.get(doc)
    };
  }
  _createObjectRecord(doc, docIndex) {
    const record = {
      i: docIndex,
      $: {}
    };
    for (let keyIndex = 0, keyLen = this.keys.length; keyIndex < keyLen; keyIndex++) {
      const key = this.keys[keyIndex];
      const value = key.getFn ? key.getFn(doc) : this.getFn(doc, key.path);
      if (!isDefined2(value)) continue;
      if (isArray2(value)) {
        const subRecords = [];
        for (let i = 0, len = value.length; i < len; i += 1) {
          const item = value[i];
          if (!isDefined2(item)) continue;
          if (isString2(item)) {
            if (!isBlank2(item)) {
              const subRecord = {
                v: item,
                i,
                n: this.norm.get(item)
              };
              subRecords.push(subRecord);
            }
          } else if (isDefined2(item.v)) {
            const text = isString2(item.v) ? item.v : toString2(item.v);
            if (!isBlank2(text)) {
              const subRecord = {
                v: text,
                i: item.i,
                n: this.norm.get(text)
              };
              subRecords.push(subRecord);
            }
          }
        }
        record.$[keyIndex] = subRecords;
      } else if (isString2(value) && !isBlank2(value)) {
        const subRecord = {
          v: value,
          n: this.norm.get(value)
        };
        record.$[keyIndex] = subRecord;
      }
    }
    return record;
  }
  toJSON() {
    return {
      keys: this.keys.map(({ getFn, ...key }) => key),
      records: this.records
    };
  }
};
function createIndex2(keys, docs, { getFn = Config2.getFn, fieldNormWeight = Config2.fieldNormWeight } = {}) {
  const myIndex = new FuseIndex2({
    getFn,
    fieldNormWeight
  });
  myIndex.setKeys(keys.map(createKey2));
  myIndex.setSources(docs);
  myIndex.create();
  return myIndex;
}
function parseIndex2(data, { getFn = Config2.getFn, fieldNormWeight = Config2.fieldNormWeight } = {}) {
  const { keys, records } = data;
  const myIndex = new FuseIndex2({
    getFn,
    fieldNormWeight
  });
  myIndex.setKeys(keys);
  myIndex.setIndexRecords(records);
  return myIndex;
}
function convertMaskToIndices2(matchmask = [], minMatchCharLength = Config2.minMatchCharLength) {
  const indices = [];
  let start = -1;
  let end = -1;
  let i = 0;
  for (let len = matchmask.length; i < len; i += 1) {
    const match = matchmask[i];
    if (match && start === -1) start = i;
    else if (!match && start !== -1) {
      end = i - 1;
      if (end - start + 1 >= minMatchCharLength) indices.push([start, end]);
      start = -1;
    }
  }
  if (matchmask[i - 1] && i - start >= minMatchCharLength) indices.push([start, i - 1]);
  return indices;
}
function search2(text, pattern, patternAlphabet, { location = Config2.location, distance = Config2.distance, threshold = Config2.threshold, findAllMatches = Config2.findAllMatches, minMatchCharLength = Config2.minMatchCharLength, includeMatches = Config2.includeMatches, ignoreLocation = Config2.ignoreLocation } = {}) {
  if (pattern.length > 32) throw new Error(PATTERN_LENGTH_TOO_LARGE2(32));
  const patternLen = pattern.length;
  const textLen = text.length;
  const expectedLocation = Math.max(0, Math.min(location, textLen));
  let currentThreshold = threshold;
  let bestLocation = expectedLocation;
  const calcScore = (errors, currentLocation) => {
    const accuracy = errors / patternLen;
    if (ignoreLocation) return accuracy;
    const proximity = Math.abs(expectedLocation - currentLocation);
    if (!distance) return proximity ? 1 : accuracy;
    return accuracy + proximity / distance;
  };
  const computeMatches = minMatchCharLength > 1 || includeMatches;
  const matchMask = computeMatches ? Array(textLen) : [];
  let index;
  while ((index = text.indexOf(pattern, bestLocation)) > -1) {
    const score = calcScore(0, index);
    currentThreshold = Math.min(score, currentThreshold);
    bestLocation = index + patternLen;
    if (computeMatches) {
      let i = 0;
      while (i < patternLen) {
        matchMask[index + i] = 1;
        i += 1;
      }
    }
  }
  bestLocation = -1;
  let lastBitArr = [];
  let finalScore = 1;
  let bestErrors = 0;
  let binMax = patternLen + textLen;
  const mask = 1 << patternLen - 1;
  for (let i = 0; i < patternLen; i += 1) {
    let binMin = 0;
    let binMid = binMax;
    while (binMin < binMid) {
      if (calcScore(i, expectedLocation + binMid) <= currentThreshold) binMin = binMid;
      else binMax = binMid;
      binMid = Math.floor((binMax - binMin) / 2 + binMin);
    }
    binMax = binMid;
    let start = Math.max(1, expectedLocation - binMid + 1);
    const finish = findAllMatches ? textLen : Math.min(expectedLocation + binMid, textLen) + patternLen;
    const bitArr = Array(finish + 2);
    bitArr[finish + 1] = (1 << i) - 1;
    for (let j = finish; j >= start; j -= 1) {
      const currentLocation = j - 1;
      const charMatch = patternAlphabet[text[currentLocation]];
      bitArr[j] = (bitArr[j + 1] << 1 | 1) & charMatch;
      if (i) bitArr[j] |= (lastBitArr[j + 1] | lastBitArr[j]) << 1 | 1 | lastBitArr[j + 1];
      if (bitArr[j] & mask) {
        finalScore = calcScore(i, currentLocation);
        if (finalScore <= currentThreshold) {
          currentThreshold = finalScore;
          bestLocation = currentLocation;
          bestErrors = i;
          if (bestLocation <= expectedLocation) break;
          start = Math.max(1, 2 * expectedLocation - bestLocation);
        }
      }
    }
    if (calcScore(i + 1, expectedLocation) > currentThreshold) break;
    lastBitArr = bitArr;
  }
  if (computeMatches && bestLocation >= 0) {
    const matchEnd = Math.min(textLen - 1, bestLocation + patternLen - 1 + bestErrors);
    for (let k = bestLocation; k <= matchEnd; k += 1) if (patternAlphabet[text[k]]) matchMask[k] = 1;
  }
  const result = {
    isMatch: bestLocation >= 0,
    score: Math.max(1e-3, finalScore)
  };
  if (computeMatches) {
    const indices = convertMaskToIndices2(matchMask, minMatchCharLength);
    if (!indices.length) result.isMatch = false;
    else if (includeMatches) result.indices = indices;
  }
  return result;
}
function createPatternAlphabet2(pattern) {
  const mask = {};
  for (let i = 0, len = pattern.length; i < len; i += 1) {
    const char = pattern.charAt(i);
    mask[char] = (mask[char] || 0) | 1 << len - i - 1;
  }
  return mask;
}
function mergeIndices2(indices) {
  if (indices.length <= 1) return indices;
  indices.sort((a, b) => a[0] - b[0] || a[1] - b[1]);
  const merged = [indices[0]];
  for (let i = 1, len = indices.length; i < len; i += 1) {
    const last = merged[merged.length - 1];
    const curr = indices[i];
    if (curr[0] <= last[1] + 1) last[1] = Math.max(last[1], curr[1]);
    else merged.push(curr);
  }
  return merged;
}
var NON_DECOMPOSABLE_MAP2 = {
  "\u0142": "l",
  "\u0141": "L",
  "\u0111": "d",
  "\u0110": "D",
  "\xF8": "o",
  "\xD8": "O",
  "\u0127": "h",
  "\u0126": "H",
  "\u0167": "t",
  "\u0166": "T",
  "\u0131": "i",
  "\xDF": "ss"
};
var NON_DECOMPOSABLE_RE2 = new RegExp("[" + Object.keys(NON_DECOMPOSABLE_MAP2).join("") + "]", "g");
var stripDiacritics2 = typeof String.prototype.normalize === "function" ? (str) => str.normalize("NFD").replace(/[\u0300-\u036F\u0483-\u0489\u0591-\u05BD\u05BF\u05C1\u05C2\u05C4\u05C5\u05C7\u0610-\u061A\u064B-\u065F\u0670\u06D6-\u06DC\u06DF-\u06E4\u06E7\u06E8\u06EA-\u06ED\u0711\u0730-\u074A\u07A6-\u07B0\u07EB-\u07F3\u07FD\u0816-\u0819\u081B-\u0823\u0825-\u0827\u0829-\u082D\u0859-\u085B\u08D3-\u08E1\u08E3-\u0903\u093A-\u093C\u093E-\u094F\u0951-\u0957\u0962\u0963\u0981-\u0983\u09BC\u09BE-\u09C4\u09C7\u09C8\u09CB-\u09CD\u09D7\u09E2\u09E3\u09FE\u0A01-\u0A03\u0A3C\u0A3E-\u0A42\u0A47\u0A48\u0A4B-\u0A4D\u0A51\u0A70\u0A71\u0A75\u0A81-\u0A83\u0ABC\u0ABE-\u0AC5\u0AC7-\u0AC9\u0ACB-\u0ACD\u0AE2\u0AE3\u0AFA-\u0AFF\u0B01-\u0B03\u0B3C\u0B3E-\u0B44\u0B47\u0B48\u0B4B-\u0B4D\u0B56\u0B57\u0B62\u0B63\u0B82\u0BBE-\u0BC2\u0BC6-\u0BC8\u0BCA-\u0BCD\u0BD7\u0C00-\u0C04\u0C3E-\u0C44\u0C46-\u0C48\u0C4A-\u0C4D\u0C55\u0C56\u0C62\u0C63\u0C81-\u0C83\u0CBC\u0CBE-\u0CC4\u0CC6-\u0CC8\u0CCA-\u0CCD\u0CD5\u0CD6\u0CE2\u0CE3\u0D00-\u0D03\u0D3B\u0D3C\u0D3E-\u0D44\u0D46-\u0D48\u0D4A-\u0D4D\u0D57\u0D62\u0D63\u0D82\u0D83\u0DCA\u0DCF-\u0DD4\u0DD6\u0DD8-\u0DDF\u0DF2\u0DF3\u0E31\u0E34-\u0E3A\u0E47-\u0E4E\u0EB1\u0EB4-\u0EB9\u0EBB\u0EBC\u0EC8-\u0ECD\u0F18\u0F19\u0F35\u0F37\u0F39\u0F3E\u0F3F\u0F71-\u0F84\u0F86\u0F87\u0F8D-\u0F97\u0F99-\u0FBC\u0FC6\u102B-\u103E\u1056-\u1059\u105E-\u1060\u1062-\u1064\u1067-\u106D\u1071-\u1074\u1082-\u108D\u108F\u109A-\u109D\u135D-\u135F\u1712-\u1714\u1732-\u1734\u1752\u1753\u1772\u1773\u17B4-\u17D3\u17DD\u180B-\u180D\u1885\u1886\u18A9\u1920-\u192B\u1930-\u193B\u1A17-\u1A1B\u1A55-\u1A5E\u1A60-\u1A7C\u1A7F\u1AB0-\u1ABE\u1B00-\u1B04\u1B34-\u1B44\u1B6B-\u1B73\u1B80-\u1B82\u1BA1-\u1BAD\u1BE6-\u1BF3\u1C24-\u1C37\u1CD0-\u1CD2\u1CD4-\u1CE8\u1CED\u1CF2-\u1CF4\u1CF7-\u1CF9\u1DC0-\u1DF9\u1DFB-\u1DFF\u20D0-\u20F0\u2CEF-\u2CF1\u2D7F\u2DE0-\u2DFF\u302A-\u302F\u3099\u309A\uA66F-\uA672\uA674-\uA67D\uA69E\uA69F\uA6F0\uA6F1\uA802\uA806\uA80B\uA823-\uA827\uA880\uA881\uA8B4-\uA8C5\uA8E0-\uA8F1\uA8FF\uA926-\uA92D\uA947-\uA953\uA980-\uA983\uA9B3-\uA9C0\uA9E5\uAA29-\uAA36\uAA43\uAA4C\uAA4D\uAA7B-\uAA7D\uAAB0\uAAB2-\uAAB4\uAAB7\uAAB8\uAABE\uAABF\uAAC1\uAAEB-\uAAEF\uAAF5\uAAF6\uABE3-\uABEA\uABEC\uABED\uFB1E\uFE00-\uFE0F\uFE20-\uFE2F]/g, "").replace(NON_DECOMPOSABLE_RE2, (ch) => NON_DECOMPOSABLE_MAP2[ch]) : (str) => str;
var BitapSearch2 = class {
  constructor(pattern, { location = Config2.location, threshold = Config2.threshold, distance = Config2.distance, includeMatches = Config2.includeMatches, findAllMatches = Config2.findAllMatches, minMatchCharLength = Config2.minMatchCharLength, isCaseSensitive = Config2.isCaseSensitive, ignoreDiacritics = Config2.ignoreDiacritics, ignoreLocation = Config2.ignoreLocation } = {}) {
    this.options = {
      location,
      threshold,
      distance,
      includeMatches,
      findAllMatches,
      minMatchCharLength,
      isCaseSensitive,
      ignoreDiacritics,
      ignoreLocation
    };
    pattern = isCaseSensitive ? pattern : pattern.toLowerCase();
    pattern = ignoreDiacritics ? stripDiacritics2(pattern) : pattern;
    this.pattern = pattern;
    this.chunks = [];
    if (!this.pattern.length) return;
    const addChunk = (pattern2, startIndex) => {
      this.chunks.push({
        pattern: pattern2,
        alphabet: createPatternAlphabet2(pattern2),
        startIndex
      });
    };
    const len = this.pattern.length;
    if (len > 32) {
      let i = 0;
      const remainder = len % 32;
      const end = len - remainder;
      while (i < end) {
        addChunk(this.pattern.substr(i, 32), i);
        i += 32;
      }
      if (remainder) {
        const startIndex = len - 32;
        addChunk(this.pattern.substr(startIndex), startIndex);
      }
    } else addChunk(this.pattern, 0);
  }
  searchIn(text) {
    const { isCaseSensitive, ignoreDiacritics, includeMatches } = this.options;
    text = isCaseSensitive ? text : text.toLowerCase();
    text = ignoreDiacritics ? stripDiacritics2(text) : text;
    if (this.pattern === text) {
      if (text.length < this.options.minMatchCharLength) return {
        isMatch: false,
        score: 1
      };
      const result2 = {
        isMatch: true,
        score: 0
      };
      if (includeMatches) result2.indices = [[0, text.length - 1]];
      return result2;
    }
    const { location, distance, threshold, findAllMatches, minMatchCharLength, ignoreLocation } = this.options;
    const allIndices = [];
    let totalScore = 0;
    let hasMatches = false;
    this.chunks.forEach(({ pattern, alphabet, startIndex }) => {
      const { isMatch, score, indices } = search2(text, pattern, alphabet, {
        location: location + startIndex,
        distance,
        threshold,
        findAllMatches,
        minMatchCharLength,
        includeMatches,
        ignoreLocation
      });
      if (isMatch) hasMatches = true;
      totalScore += score;
      if (isMatch && indices) allIndices.push(...indices);
    });
    const result = {
      isMatch: hasMatches,
      score: hasMatches ? totalScore / this.chunks.length : 1
    };
    if (hasMatches && includeMatches) result.indices = mergeIndices2(allIndices);
    return result;
  }
};
var registeredSearchers2 = [];
function register2(...args) {
  registeredSearchers2.push(...args);
}
function createSearcher2(pattern, options) {
  for (let i = 0, len = registeredSearchers2.length; i < len; i += 1) {
    const searcherClass = registeredSearchers2[i];
    if (searcherClass.condition(pattern, options)) return new searcherClass(pattern, options);
  }
  return new BitapSearch2(pattern, options);
}
var LogicalOperator2 = {
  AND: "$and",
  OR: "$or"
};
var KeyType2 = {
  PATH: "$path",
  PATTERN: "$val"
};
var isExpression2 = (query) => !!(query[LogicalOperator2.AND] || query[LogicalOperator2.OR]);
var isPath2 = (query) => !!query[KeyType2.PATH];
var isLeaf2 = (query) => !isArray2(query) && isObject2(query) && !isExpression2(query);
var convertToExplicit2 = (query) => ({ [LogicalOperator2.AND]: Object.keys(query).map((key) => ({ [key]: query[key] })) });
function parse2(query, options, { auto = true } = {}) {
  const next = (query2) => {
    if (isString2(query2)) {
      const obj = {
        keyId: null,
        pattern: query2
      };
      if (auto) obj.searcher = createSearcher2(query2, options);
      return obj;
    }
    const keys = Object.keys(query2);
    const isQueryPath = isPath2(query2);
    if (!isQueryPath && keys.length > 1 && !isExpression2(query2)) return next(convertToExplicit2(query2));
    if (isLeaf2(query2)) {
      const key = isQueryPath ? query2[KeyType2.PATH] : keys[0];
      const pattern = isQueryPath ? query2[KeyType2.PATTERN] : query2[key];
      if (!isString2(pattern)) throw new Error(LOGICAL_SEARCH_INVALID_QUERY_FOR_KEY2(key));
      const obj = {
        keyId: createKeyId2(key),
        pattern
      };
      if (auto) obj.searcher = createSearcher2(pattern, options);
      return obj;
    }
    const node = {
      children: [],
      operator: keys[0]
    };
    keys.forEach((key) => {
      const value = query2[key];
      if (isArray2(value)) value.forEach((item) => {
        node.children.push(next(item));
      });
    });
    return node;
  };
  if (!isExpression2(query)) query = convertToExplicit2(query);
  return next(query);
}
function computeScoreSingle2(matches, { ignoreFieldNorm = Config2.ignoreFieldNorm }) {
  let totalScore = 1;
  matches.forEach(({ key, norm: norm3, score }) => {
    const weight = key ? key.weight : null;
    totalScore *= Math.pow(score === 0 && weight ? Number.EPSILON : score, (weight || 1) * (ignoreFieldNorm ? 1 : norm3));
  });
  return totalScore;
}
function computeScore2(results, { ignoreFieldNorm = Config2.ignoreFieldNorm }) {
  results.forEach((result) => {
    result.score = computeScoreSingle2(result.matches, { ignoreFieldNorm });
  });
}
var MaxHeap2 = class {
  constructor(limit, comparator) {
    this.limit = limit;
    this.heap = [];
    this.comparator = comparator;
  }
  get size() {
    return this.heap.length;
  }
  insert(item) {
    if (this.size < this.limit) {
      this.heap.push(item);
      this._bubbleUp(this.size - 1);
    } else if (this.comparator(item, this.heap[0]) < 0) {
      this.heap[0] = item;
      this._sinkDown(0);
    }
  }
  extractSorted() {
    return this.heap.sort(this.comparator);
  }
  _bubbleUp(i) {
    const heap = this.heap;
    while (i > 0) {
      const parent = i - 1 >> 1;
      if (this.comparator(heap[i], heap[parent]) <= 0) break;
      const tmp = heap[i];
      heap[i] = heap[parent];
      heap[parent] = tmp;
      i = parent;
    }
  }
  _sinkDown(i) {
    const heap = this.heap;
    const len = heap.length;
    let largest = i;
    do {
      i = largest;
      const left = 2 * i + 1;
      const right = 2 * i + 2;
      if (left < len && this.comparator(heap[left], heap[largest]) > 0) largest = left;
      if (right < len && this.comparator(heap[right], heap[largest]) > 0) largest = right;
      if (largest !== i) {
        const tmp = heap[i];
        heap[i] = heap[largest];
        heap[largest] = tmp;
      }
    } while (largest !== i);
  }
};
function formatMatches2(result) {
  const matches = [];
  result.matches.forEach((match) => {
    if (!isDefined2(match.indices) || !match.indices.length) return;
    const obj = {
      indices: match.indices,
      value: match.value
    };
    if (match.key) obj.key = match.key.id;
    if (match.idx > -1) obj.refIndex = match.idx;
    matches.push(obj);
  });
  return matches;
}
function format2(results, docs, { includeMatches = Config2.includeMatches, includeScore = Config2.includeScore } = {}) {
  return results.map((result) => {
    const { idx } = result;
    const data = {
      item: docs[idx],
      refIndex: idx
    };
    if (includeMatches) data.matches = formatMatches2(result);
    if (includeScore) data.score = result.score;
    return data;
  });
}
var DEFAULT_TOKEN2 = /[\p{L}\p{M}\p{N}_]+/gu;
var warned2 = /* @__PURE__ */ new WeakSet();
function warnNonGlobal2(regex) {
  if (!warned2.has(regex)) {
    warned2.add(regex);
    console.warn(`[Fuse] tokenize regex ${regex} lacks the global flag; only the first match per text will be returned. Add the 'g' flag.`);
  }
}
function resolveTokenize2(tokenize2) {
  if (typeof tokenize2 === "function") {
    let validated = false;
    return (text) => {
      const result = tokenize2(text);
      if (!validated) {
        validated = true;
        if (!Array.isArray(result) || result.some((t) => typeof t !== "string")) throw new Error(`[Fuse] tokenize function must return string[]; received ${Array.isArray(result) ? "array containing non-strings" : typeof result}.`);
      }
      return result;
    };
  }
  if (tokenize2 instanceof RegExp) {
    if (!tokenize2.global) warnNonGlobal2(tokenize2);
    return (text) => text.match(tokenize2) || [];
  }
  return (text) => text.match(DEFAULT_TOKEN2) || [];
}
function createAnalyzer2({ isCaseSensitive = false, ignoreDiacritics = false, tokenize: tokenize2 } = {}) {
  const tokenizeFn = resolveTokenize2(tokenize2);
  return { tokenize(text) {
    if (!isCaseSensitive) text = text.toLowerCase();
    if (ignoreDiacritics) text = stripDiacritics2(text);
    return tokenizeFn(text);
  } };
}
function addField2(index, text, docIdx, analyzer) {
  const tokens = analyzer.tokenize(text);
  if (!tokens.length) return;
  index.fieldCount++;
  index.docFieldCount.set(docIdx, (index.docFieldCount.get(docIdx) || 0) + 1);
  const distinctTerms = new Set(tokens);
  let perDocTerms = index.docTermFieldHits.get(docIdx);
  if (!perDocTerms) {
    perDocTerms = /* @__PURE__ */ new Map();
    index.docTermFieldHits.set(docIdx, perDocTerms);
  }
  for (const term of distinctTerms) {
    perDocTerms.set(term, (perDocTerms.get(term) || 0) + 1);
    index.df.set(term, (index.df.get(term) || 0) + 1);
  }
}
function ingestRecord2(index, record, keyCount, analyzer) {
  const { i: docIdx, v, $: fields } = record;
  if (v !== void 0) {
    addField2(index, v, docIdx, analyzer);
    return;
  }
  if (!fields) return;
  for (let keyIdx = 0; keyIdx < keyCount; keyIdx++) {
    const value = fields[keyIdx];
    if (!value) continue;
    if (Array.isArray(value)) for (const sub of value) addField2(index, sub.v, docIdx, analyzer);
    else addField2(index, value.v, docIdx, analyzer);
  }
}
function buildInvertedIndex2(records, keyCount, analyzer) {
  const index = {
    fieldCount: 0,
    df: /* @__PURE__ */ new Map(),
    docFieldCount: /* @__PURE__ */ new Map(),
    docTermFieldHits: /* @__PURE__ */ new Map()
  };
  for (const record of records) ingestRecord2(index, record, keyCount, analyzer);
  return index;
}
function addToInvertedIndex2(index, record, keyCount, analyzer) {
  ingestRecord2(index, record, keyCount, analyzer);
}
function removeFromInvertedIndex2(index, docIdx) {
  const fieldCount = index.docFieldCount.get(docIdx);
  if (fieldCount === void 0) return;
  index.fieldCount -= fieldCount;
  index.docFieldCount.delete(docIdx);
  const perDocTerms = index.docTermFieldHits.get(docIdx);
  if (!perDocTerms) return;
  for (const [term, hits] of perDocTerms) {
    const next = (index.df.get(term) || 0) - hits;
    if (next <= 0) index.df.delete(term);
    else index.df.set(term, next);
  }
  index.docTermFieldHits.delete(docIdx);
}
function removeAndShiftInvertedIndex2(index, removedIndices) {
  if (removedIndices.length === 0) return;
  const sorted = Array.from(new Set(removedIndices)).sort((a, b) => a - b);
  for (const idx of sorted) removeFromInvertedIndex2(index, idx);
  const shift = (oldIdx) => {
    let lo = 0;
    let hi = sorted.length;
    while (lo < hi) {
      const mid = lo + hi >>> 1;
      if (sorted[mid] < oldIdx) lo = mid + 1;
      else hi = mid;
    }
    return oldIdx - lo;
  };
  const firstRemoved = sorted[0];
  const shiftedDocFieldCount = /* @__PURE__ */ new Map();
  for (const [oldKey, count] of index.docFieldCount) shiftedDocFieldCount.set(oldKey > firstRemoved ? shift(oldKey) : oldKey, count);
  index.docFieldCount = shiftedDocFieldCount;
  const shiftedDocTermFieldHits = /* @__PURE__ */ new Map();
  for (const [oldKey, terms] of index.docTermFieldHits) shiftedDocTermFieldHits.set(oldKey > firstRemoved ? shift(oldKey) : oldKey, terms);
  index.docTermFieldHits = shiftedDocTermFieldHits;
}
var Fuse2 = class {
  constructor(docs, options, index) {
    this.options = {
      ...Config2,
      ...options
    };
    if (this.options.useExtendedSearch && true) throw new Error(EXTENDED_SEARCH_UNAVAILABLE);
    if (this.options.useTokenSearch && true) throw new Error(TOKEN_SEARCH_UNAVAILABLE);
    this._keyStore = new KeyStore2(this.options.keys);
    this._docs = docs;
    this._myIndex = null;
    this._invertedIndex = null;
    this.setCollection(docs, index);
    this._lastQuery = null;
    this._lastSearcher = null;
  }
  _getSearcher(query) {
    if (this._lastQuery === query) return this._lastSearcher;
    const searcher = createSearcher2(query, this._invertedIndex ? {
      ...this.options,
      _invertedIndex: this._invertedIndex
    } : this.options);
    this._lastQuery = query;
    this._lastSearcher = searcher;
    return searcher;
  }
  setCollection(docs, index) {
    this._docs = docs;
    if (index && !(index instanceof FuseIndex2)) throw new Error(INCORRECT_INDEX_TYPE2);
    this._myIndex = index || createIndex2(this.options.keys, this._docs, {
      getFn: this.options.getFn,
      fieldNormWeight: this.options.fieldNormWeight
    });
    if (this.options.useTokenSearch) {
      const analyzer = createAnalyzer2({
        isCaseSensitive: this.options.isCaseSensitive,
        ignoreDiacritics: this.options.ignoreDiacritics,
        tokenize: this.options.tokenize
      });
      this._invertedIndex = buildInvertedIndex2(this._myIndex.records, this._myIndex.keys.length, analyzer);
    }
    this._invalidateSearcherCache();
  }
  add(doc) {
    if (!isDefined2(doc)) return;
    this._docs.push(doc);
    const record = this._myIndex.add(doc, this._docs.length - 1);
    if (this._invertedIndex && record) {
      const analyzer = createAnalyzer2({
        isCaseSensitive: this.options.isCaseSensitive,
        ignoreDiacritics: this.options.ignoreDiacritics,
        tokenize: this.options.tokenize
      });
      addToInvertedIndex2(this._invertedIndex, record, this._myIndex.keys.length, analyzer);
    }
    this._invalidateSearcherCache();
  }
  remove(predicate = () => false) {
    const results = [];
    const indicesToRemove = [];
    for (let i = 0, len = this._docs.length; i < len; i += 1) if (predicate(this._docs[i], i)) {
      results.push(this._docs[i]);
      indicesToRemove.push(i);
    }
    if (indicesToRemove.length) {
      if (this._invertedIndex) removeAndShiftInvertedIndex2(this._invertedIndex, indicesToRemove);
      const toRemove = new Set(indicesToRemove);
      this._docs = this._docs.filter((_, i) => !toRemove.has(i));
      this._myIndex.removeAll(indicesToRemove);
      this._invalidateSearcherCache();
    }
    return results;
  }
  removeAt(idx) {
    if (!Number.isInteger(idx) || idx < 0 || idx >= this._docs.length) throw new Error(INVALID_DOC_INDEX2);
    if (this._invertedIndex) removeAndShiftInvertedIndex2(this._invertedIndex, [idx]);
    const doc = this._docs.splice(idx, 1)[0];
    this._myIndex.removeAt(idx);
    this._invalidateSearcherCache();
    return doc;
  }
  _invalidateSearcherCache() {
    this._lastQuery = null;
    this._lastSearcher = null;
  }
  getIndex() {
    return this._myIndex;
  }
  _normalizedKeys() {
    return this._myIndex.keys.map((key) => this._keyStore.get(key.id) || key);
  }
  search(query, options) {
    const { limit = -1 } = options || {};
    const { includeMatches, includeScore, shouldSort, sortFn, ignoreFieldNorm } = this.options;
    if (isString2(query) && !query.trim()) {
      let docs = this._docs.map((item, idx) => ({
        item,
        refIndex: idx
      }));
      if (isNumber2(limit) && limit > -1) docs = docs.slice(0, limit);
      return docs;
    }
    const useHeap = shouldSort && isNumber2(limit) && limit > 0 && isString2(query);
    const comparator = sortFn;
    const stable = (a, b) => comparator(a, b) || a.idx - b.idx;
    let results;
    if (useHeap) {
      const heap = new MaxHeap2(limit, stable);
      if (isString2(this._docs[0])) this._searchStringList(query, {
        heap,
        ignoreFieldNorm
      });
      else this._searchObjectList(query, {
        heap,
        ignoreFieldNorm
      });
      results = heap.extractSorted();
    } else {
      results = isString2(query) ? isString2(this._docs[0]) ? this._searchStringList(query) : this._searchObjectList(query) : this._searchLogical(query);
      computeScore2(results, { ignoreFieldNorm });
      if (shouldSort) results.sort(isString2(query) ? stable : comparator);
      if (isNumber2(limit) && limit > -1) results = results.slice(0, limit);
    }
    return format2(results, this._docs, {
      includeMatches,
      includeScore
    });
  }
  _searchStringList(query, { heap, ignoreFieldNorm } = {}) {
    const searcher = this._getSearcher(query);
    const requireAllTokens = this.options.useTokenSearch && this.options.tokenMatch === "all";
    const { records } = this._myIndex;
    const results = heap ? null : [];
    records.forEach(({ v: text, i: idx, n: norm3 }) => {
      if (!isDefined2(text)) return;
      const searchResult = searcher.searchIn(text);
      if (searchResult.isMatch) {
        const match = {
          score: searchResult.score,
          value: text,
          norm: norm3,
          indices: searchResult.indices
        };
        if (requireAllTokens) {
          match.matchedMask = searchResult.matchedMask;
          match.matchedTerms = searchResult.matchedTerms;
          match.termCount = searchResult.termCount;
        }
        const matches = [match];
        if (!requireAllTokens || this._coversAllTokens(matches)) {
          const result = {
            item: text,
            idx,
            matches
          };
          if (heap) {
            result.score = computeScoreSingle2(result.matches, { ignoreFieldNorm });
            heap.insert(result);
          } else results.push(result);
        }
      }
    });
    return results;
  }
  _searchLogical(query) {
    throw new Error(LOGICAL_SEARCH_UNAVAILABLE);
  }
  _searchObjectList(query, { heap, ignoreFieldNorm } = {}) {
    const searcher = this._getSearcher(query);
    const requireAllTokens = this.options.useTokenSearch && this.options.tokenMatch === "all";
    const { records } = this._myIndex;
    const keys = this._normalizedKeys();
    const results = heap ? null : [];
    records.forEach(({ $: item, i: idx }) => {
      if (!isDefined2(item)) return;
      const matches = [];
      let anyKeyFailed = false;
      let hasInverse = false;
      keys.forEach((key, keyIndex) => {
        const keyMatches = this._findMatches({
          key,
          value: item[keyIndex],
          searcher
        });
        if (keyMatches.length) {
          matches.push(...keyMatches);
          if (keyMatches[0].hasInverse) hasInverse = true;
        } else anyKeyFailed = true;
      });
      if (hasInverse && anyKeyFailed) return;
      if (matches.length && (!requireAllTokens || this._coversAllTokens(matches))) {
        const result = {
          idx,
          item,
          matches
        };
        if (heap) {
          result.score = computeScoreSingle2(result.matches, { ignoreFieldNorm });
          heap.insert(result);
        } else results.push(result);
      }
    });
    return results;
  }
  _findMatches({ key, value, searcher }) {
    if (!isDefined2(value)) return [];
    const matches = [];
    if (isArray2(value)) value.forEach(({ v: text, i: idx, n: norm3 }) => {
      if (!isDefined2(text)) return;
      const searchResult = searcher.searchIn(text);
      if (searchResult.isMatch) {
        const match = {
          score: searchResult.score,
          key,
          value: text,
          idx,
          norm: norm3,
          indices: searchResult.indices,
          hasInverse: searchResult.hasInverse
        };
        if (searchResult.termCount !== void 0) {
          match.matchedMask = searchResult.matchedMask;
          match.matchedTerms = searchResult.matchedTerms;
          match.termCount = searchResult.termCount;
        }
        matches.push(match);
      }
    });
    else {
      const { v: text, n: norm3 } = value;
      const searchResult = searcher.searchIn(text);
      if (searchResult.isMatch) {
        const match = {
          score: searchResult.score,
          key,
          value: text,
          norm: norm3,
          indices: searchResult.indices,
          hasInverse: searchResult.hasInverse
        };
        if (searchResult.termCount !== void 0) {
          match.matchedMask = searchResult.matchedMask;
          match.matchedTerms = searchResult.matchedTerms;
          match.termCount = searchResult.termCount;
        }
        matches.push(match);
      }
    }
    return matches;
  }
  _coversAllTokens(matches) {
    const termCount = matches.length ? matches[0].termCount : void 0;
    if (termCount === void 0) return true;
    if (termCount <= 31) {
      let coverage2 = 0;
      for (let i = 0; i < matches.length; i++) coverage2 |= matches[i].matchedMask || 0;
      return coverage2 === 2 ** termCount - 1;
    }
    const coverage = /* @__PURE__ */ new Set();
    for (let i = 0; i < matches.length; i++) {
      const terms = matches[i].matchedTerms;
      if (terms) for (const t of terms) coverage.add(t);
    }
    return coverage.size === termCount;
  }
};
Fuse2.version = "7.5.0";
Fuse2.createIndex = createIndex2;
Fuse2.parseIndex = parseIndex2;
Fuse2.config = Config2;
Fuse2.match = function(pattern, text, options) {
  if (options && options.useTokenSearch) throw new Error(FUSE_MATCH_TOKEN_SEARCH_UNSUPPORTED2);
  return createSearcher2(pattern, {
    ...Config2,
    ...options
  }).searchIn(text);
};
Fuse2.parseQuery = parse2;
Fuse2.use = function(...plugins) {
  plugins.forEach((plugin) => register2(plugin));
};
var entry_default2 = Fuse2;

// ../src/scripts/search/fuse.ts
var SearchByFuse = class {
  constructor(config) {
    this._haystack = [];
    this._fuseOptions = {
      ...config.fuseOptions,
      keys: [...config.searchFields],
      includeMatches: true
    };
  }
  index(data) {
    this._haystack = data;
    if (this._fuse) {
      this._fuse.setCollection(data);
    }
  }
  reset() {
    this._haystack = [];
    this._fuse = void 0;
  }
  isEmptyIndex() {
    return !this._haystack.length;
  }
  search(needle) {
    if (!this._fuse) {
      if (searchFuse === "full") {
        this._fuse = new entry_default(this._haystack, this._fuseOptions);
      } else {
        this._fuse = new entry_default2(this._haystack, this._fuseOptions);
      }
    }
    const results = this._fuse.search(needle);
    return results.map((value, i) => {
      return {
        item: value.item,
        score: value.score || 0,
        rank: i + 1
        // If value.score is used for sorting, this can create non-stable sorts!
      };
    });
  }
};

// ../src/scripts/search/kmp.ts
function kmpSearch(pattern, text) {
  if (pattern.length === 0) {
    return 0;
  }
  const lsp = [0];
  for (let i = 1; i < pattern.length; i++) {
    let j2 = lsp[i - 1];
    while (j2 > 0 && pattern.charAt(i) !== pattern.charAt(j2)) {
      j2 = lsp[j2 - 1];
    }
    if (pattern.charAt(i) === pattern.charAt(j2)) {
      j2++;
    }
    lsp.push(j2);
  }
  let j = 0;
  for (let i = 0; i < text.length; i++) {
    while (j > 0 && text.charAt(i) !== pattern.charAt(j)) {
      j = lsp[j - 1];
    }
    if (text.charAt(i) === pattern.charAt(j)) {
      j++;
      if (j === pattern.length) {
        return i - (j - 1);
      }
    }
  }
  return -1;
}
var SearchByKMP = class {
  constructor(config) {
    this._haystack = [];
    this._fields = config.searchFields;
  }
  index(data) {
    this._haystack = data;
  }
  reset() {
    this._haystack = [];
  }
  isEmptyIndex() {
    return !this._haystack.length;
  }
  search(_needle) {
    const fields = this._fields;
    if (!fields || !fields.length || !_needle) {
      return [];
    }
    const needle = _needle.toLowerCase();
    const results = [];
    let count = 0;
    for (let i = 0, j = this._haystack.length; i < j; i++) {
      const obj = this._haystack[i];
      for (let k = 0, l = this._fields.length; k < l; k++) {
        const field = this._fields[k];
        if (field in obj && kmpSearch(needle, obj[field].toLowerCase()) !== -1) {
          results.push({
            item: obj,
            score: count,
            rank: count + 1
          });
          count++;
          break;
        }
      }
    }
    return results;
  }
};

// ../src/scripts/search/index.ts
function getSearcher(config) {
  if (searchFuse && !searchKMP) {
    return new SearchByFuse(config);
  }
  if (searchKMP) {
    return new SearchByKMP(config);
  }
  return new SearchByPrefixFilter(config);
}

// ../src/scripts/templates.ts
var isEmptyObject = (obj) => {
  for (const prop in obj) {
    if (Object.prototype.hasOwnProperty.call(obj, prop)) {
      return false;
    }
  }
  return true;
};
var assignCustomProperties = (el, choice, withCustomProperties) => {
  const { dataset } = el;
  const { customProperties, labelClass, labelDescription } = choice;
  if (labelClass) {
    dataset.labelClass = getClassNames(labelClass).join(" ");
  }
  if (labelDescription) {
    dataset.labelDescription = unwrapStringForRaw(labelDescription);
  }
  if (withCustomProperties && customProperties) {
    if (typeof customProperties === "string") {
      dataset.customProperties = customProperties;
    } else if (typeof customProperties === "object" && !isEmptyObject(customProperties)) {
      dataset.customProperties = JSON.stringify(customProperties);
    }
  }
};
var addAriaLabel = (docRoot, id, element) => {
  const label = id && docRoot.querySelector(`label[for='${id}']`);
  const text = label && label.innerText;
  if (text) {
    element.setAttribute("aria-label", text);
  }
};
var templates = {
  containerOuter({ classNames: { containerOuter } }, dir, isSelectElement, isSelectOneElement, searchEnabled, passedElementType, labelId) {
    const div = document.createElement("div");
    addClassesToElement(div, containerOuter);
    div.dataset.type = passedElementType;
    if (dir) {
      div.dir = dir;
    }
    if (isSelectOneElement) {
      div.tabIndex = 0;
    }
    if (isSelectElement) {
      div.setAttribute("role", searchEnabled ? "combobox" : "listbox");
      if (searchEnabled) {
        div.setAttribute("aria-autocomplete", "list");
      } else if (!labelId) {
        addAriaLabel(this._docRoot, this.passedElement.element.id, div);
      }
      div.setAttribute("aria-haspopup", "true");
      div.setAttribute("aria-expanded", "false");
    }
    if (labelId) {
      div.setAttribute("aria-labelledby", labelId);
    }
    return div;
  },
  containerInner({ classNames: { containerInner } }) {
    const div = document.createElement("div");
    addClassesToElement(div, containerInner);
    return div;
  },
  itemList({ searchEnabled, classNames: { list, listSingle, listItems } }, isSelectOneElement) {
    const div = document.createElement("div");
    addClassesToElement(div, list);
    addClassesToElement(div, isSelectOneElement ? listSingle : listItems);
    if (this._isSelectElement && searchEnabled) {
      div.setAttribute("role", "listbox");
    }
    return div;
  },
  placeholder({ allowHTML, classNames: { placeholder } }, value) {
    const div = document.createElement("div");
    addClassesToElement(div, placeholder);
    setElementHtml(div, allowHTML, value);
    return div;
  },
  item({
    allowHTML,
    removeItemButtonAlignLeft,
    removeItemIconText,
    removeItemLabelText,
    classNames: { item, button, highlightedState, itemSelectable, placeholder }
  }, choice, removeItemButton) {
    const rawValue = unwrapStringForRaw(choice.value);
    const div = document.createElement("div");
    addClassesToElement(div, item);
    if (choice.labelClass) {
      const spanLabel = document.createElement("span");
      setElementHtml(spanLabel, allowHTML, choice.label);
      addClassesToElement(spanLabel, choice.labelClass);
      div.appendChild(spanLabel);
    } else {
      setElementHtml(div, allowHTML, choice.label);
    }
    div.dataset.item = "";
    div.dataset.id = choice.id;
    div.dataset.value = rawValue;
    assignCustomProperties(div, choice, true);
    if (choice.disabled || this.containerOuter.isDisabled) {
      div.setAttribute("aria-disabled", "true");
    }
    if (this._isSelectElement) {
      div.setAttribute("aria-selected", "true");
      div.setAttribute("role", "option");
    }
    if (choice.placeholder) {
      addClassesToElement(div, placeholder);
      div.dataset.placeholder = "";
    }
    addClassesToElement(div, choice.highlighted ? highlightedState : itemSelectable);
    if (removeItemButton) {
      if (choice.disabled) {
        removeClassesFromElement(div, itemSelectable);
      }
      div.dataset.deletable = "";
      const removeButton = document.createElement("button");
      removeButton.type = "button";
      addClassesToElement(removeButton, button);
      const eventChoice = getChoiceForOutput(choice);
      setElementHtml(removeButton, true, resolveNoticeFunction(removeItemIconText, choice.value, eventChoice));
      const REMOVE_ITEM_LABEL = resolveNoticeFunction(removeItemLabelText, choice.value, eventChoice);
      if (REMOVE_ITEM_LABEL) {
        removeButton.setAttribute("aria-label", REMOVE_ITEM_LABEL);
      }
      removeButton.dataset.button = "";
      if (removeItemButtonAlignLeft) {
        div.insertAdjacentElement("afterbegin", removeButton);
      } else {
        div.appendChild(removeButton);
      }
    }
    return div;
  },
  choiceList({ classNames: { list } }, isSelectOneElement) {
    const div = document.createElement("div");
    addClassesToElement(div, list);
    if (!isSelectOneElement) {
      div.setAttribute("aria-multiselectable", "true");
    }
    div.setAttribute("role", "listbox");
    return div;
  },
  choiceGroup({ allowHTML, classNames: { group, groupHeading, itemDisabled } }, { id, label, disabled, groupKey }) {
    const rawLabel = unwrapStringForRaw(label);
    const div = document.createElement("div");
    addClassesToElement(div, group);
    if (disabled) {
      addClassesToElement(div, itemDisabled);
    }
    div.setAttribute("role", "group");
    div.dataset.group = "";
    div.dataset.id = id;
    div.dataset.value = rawLabel;
    if (groupKey) {
      div.dataset.groupKey = groupKey;
    }
    if (disabled) {
      div.setAttribute("aria-disabled", "true");
    }
    const heading = document.createElement("div");
    addClassesToElement(heading, groupHeading);
    setElementHtml(heading, allowHTML, label || "");
    if (groupKey) {
      heading.dataset.groupToggle = "";
      heading.dataset.groupKey = groupKey;
      heading.setAttribute("role", "button");
      heading.setAttribute("aria-expanded", "true");
      if (!disabled) {
        heading.tabIndex = 0;
      }
    }
    div.appendChild(heading);
    return div;
  },
  choice({
    allowHTML,
    classNames: { item, itemChoice, itemSelectable, selectedState, itemDisabled, description, placeholder }
  }, choice, selectText, groupName) {
    let label = choice.label;
    const rawValue = unwrapStringForRaw(choice.value);
    const div = document.createElement("div");
    div.id = choice.elementId;
    addClassesToElement(div, item);
    addClassesToElement(div, itemChoice);
    if (groupName && typeof label === "string") {
      label = escapeForTemplate(allowHTML, label);
      label += ` (${groupName})`;
      label = { trusted: label };
    }
    let describedBy = div;
    if (choice.labelClass) {
      const spanLabel = document.createElement("span");
      setElementHtml(spanLabel, allowHTML, label);
      addClassesToElement(spanLabel, choice.labelClass);
      describedBy = spanLabel;
      div.appendChild(spanLabel);
    } else {
      setElementHtml(div, allowHTML, label);
    }
    if (choice.labelDescription) {
      const descId = `${choice.elementId}-description`;
      describedBy.setAttribute("aria-describedby", descId);
      const spanDesc = document.createElement("span");
      setElementHtml(spanDesc, allowHTML, choice.labelDescription);
      spanDesc.id = descId;
      addClassesToElement(spanDesc, description);
      div.appendChild(spanDesc);
    }
    if (choice.selected) {
      addClassesToElement(div, selectedState);
    }
    if (choice.placeholder) {
      addClassesToElement(div, placeholder);
    }
    div.setAttribute("role", choice.group ? "treeitem" : "option");
    div.dataset.choice = "";
    div.dataset.id = choice.id;
    div.dataset.value = rawValue;
    if (selectText) {
      div.dataset.selectText = selectText;
    }
    if (choice.group) {
      div.dataset.groupId = `${choice.group.id}`;
    }
    assignCustomProperties(div, choice, false);
    if (choice.disabled) {
      addClassesToElement(div, itemDisabled);
      div.dataset.choiceDisabled = "";
      div.setAttribute("aria-disabled", "true");
    } else {
      addClassesToElement(div, itemSelectable);
      div.dataset.choiceSelectable = "";
      div.setAttribute("aria-selected", choice.selected ? "true" : "false");
    }
    return div;
  },
  input({ classNames: { input, inputCloned }, labelId }, placeholderValue) {
    const inp = document.createElement("input");
    inp.type = "search";
    addClassesToElement(inp, input);
    addClassesToElement(inp, inputCloned);
    inp.autocomplete = "off";
    inp.autocapitalize = "off";
    inp.spellcheck = false;
    inp.setAttribute("aria-autocomplete", "list");
    if (placeholderValue) {
      inp.setAttribute("aria-label", placeholderValue);
    } else if (!labelId) {
      addAriaLabel(this._docRoot, this.passedElement.element.id, inp);
    }
    return inp;
  },
  dropdown({ classNames: { list, listDropdown } }, passedElementType) {
    const div = document.createElement("div");
    addClassesToElement(div, list);
    addClassesToElement(div, listDropdown);
    if (passedElementType !== PassedElementTypes.Text) {
      div.setAttribute("aria-expanded", "false");
    }
    return div;
  },
  notice({ classNames: { item, itemChoice, addChoice: addChoice2, noResults, noChoices, notice: noticeItem } }, innerHTML, type = NoticeTypes.generic) {
    const notice = document.createElement("div");
    setElementHtml(notice, true, innerHTML);
    addClassesToElement(notice, item);
    addClassesToElement(notice, itemChoice);
    addClassesToElement(notice, noticeItem);
    switch (type) {
      case NoticeTypes.addChoice:
        addClassesToElement(notice, addChoice2);
        break;
      case NoticeTypes.noResults:
        addClassesToElement(notice, noResults);
        break;
      case NoticeTypes.noChoices:
        addClassesToElement(notice, noChoices);
        break;
    }
    if (type === NoticeTypes.addChoice) {
      notice.dataset.choiceSelectable = "";
      notice.dataset.choice = "";
    }
    return notice;
  },
  option(choice) {
    const labelValue = unwrapStringForRaw(choice.label);
    const opt = new Option(labelValue, choice.value, false, choice.selected);
    assignCustomProperties(opt, choice, true);
    opt.disabled = choice.disabled;
    if (choice.selected) {
      opt.setAttribute("selected", "");
    }
    return opt;
  }
};
var templates_default = templates;

// ../src/scripts/choices.ts
var IS_IE11 = canUseDom && "-ms-scroll-limit" in document.documentElement.style && "-ms-ime-align" in document.documentElement.style;
var USER_DEFAULTS = {};
var parseDataSetId = (element) => {
  if (!element) {
    return void 0;
  }
  return element.dataset.id ? parseInt(element.dataset.id, 10) : void 0;
};
var selectableChoiceIdentifier = "[data-choice-selectable]";
var _Choices = class _Choices {
  constructor(element = "[data-choice]", userConfig = {}) {
    this.initialisedOK = void 0;
    this._hasNonChoicePlaceholder = false;
    this._lastAddedChoiceId = 0;
    this._lastAddedGroupId = 0;
    /**
     * Collapse preferences keyed by the stable GroupFull#groupKey supplied by
     * the consumer (data-group-key on native <optgroup>, groupKey on setChoices
     * groups). Keeping this outside the store means grouping can be changed
     * without touching selected items, the underlying choice list, or the
     * native select's value.
     */
    this._collapsedGroupKeys = {};
    const { defaults } = _Choices;
    this.config = {
      ...defaults.allOptions,
      ...defaults.options,
      ...userConfig
    };
    ObjectsInConfig.forEach((key) => {
      this.config[key] = {
        ...defaults.allOptions[key],
        ...defaults.options[key],
        ...userConfig[key]
      };
    });
    const { config } = this;
    if (!config.silent) {
      this._validateConfig();
    }
    const docRoot = config.shadowRoot || document.documentElement;
    this._docRoot = docRoot;
    const passedElement = typeof element === "string" ? docRoot.querySelector(element) : element;
    if (!passedElement || typeof passedElement !== "object" || !(isHtmlInputElement(passedElement) || isHtmlSelectElement(passedElement))) {
      if (!passedElement && typeof element === "string") {
        throw TypeError(`Selector ${element} failed to find an element`);
      }
      throw TypeError(`Expected one of the following types text|select-one|select-multiple`);
    }
    let elementType = passedElement.type;
    const isText = elementType === PassedElementTypes.Text;
    if (isText || config.maxItemCount !== 1) {
      config.singleModeForMultiSelect = false;
    }
    if (config.singleModeForMultiSelect) {
      elementType = PassedElementTypes.SelectMultiple;
    }
    const isSelectOne = elementType === PassedElementTypes.SelectOne;
    const isSelectMultiple = elementType === PassedElementTypes.SelectMultiple;
    const isSelect = isSelectOne || isSelectMultiple;
    this._elementType = elementType;
    this._isTextElement = isText;
    this._isSelectOneElement = isSelectOne;
    this._isSelectMultipleElement = isSelectMultiple;
    this._isSelectElement = isSelectOne || isSelectMultiple;
    this._canAddUserChoices = isText && config.addItems || isSelect && config.addChoices;
    if (typeof config.renderSelectedChoices !== "boolean") {
      config.renderSelectedChoices = config.renderSelectedChoices === "always" || isSelectOne;
    }
    if (config.closeDropdownOnSelect === "auto") {
      config.closeDropdownOnSelect = isText || isSelectOne || config.singleModeForMultiSelect;
    } else {
      config.closeDropdownOnSelect = coerceBool(config.closeDropdownOnSelect);
    }
    if (config.placeholder) {
      if (config.placeholderValue) {
        this._hasNonChoicePlaceholder = true;
      } else if (passedElement.dataset.placeholder) {
        this._hasNonChoicePlaceholder = true;
        config.placeholderValue = passedElement.dataset.placeholder;
      }
    }
    if (userConfig.addItemFilter && typeof userConfig.addItemFilter !== "function") {
      const re = userConfig.addItemFilter instanceof RegExp ? userConfig.addItemFilter : new RegExp(userConfig.addItemFilter);
      config.addItemFilter = re.test.bind(re);
    }
    if (this._isTextElement) {
      this.passedElement = new WrappedInput({
        element: passedElement,
        classNames: config.classNames
      });
    } else {
      const selectEl = passedElement;
      this.passedElement = new WrappedSelect({
        element: selectEl,
        classNames: config.classNames,
        template: (data) => this._templates.option(data),
        extractPlaceholder: config.placeholder && !this._hasNonChoicePlaceholder
      });
    }
    this.initialised = false;
    this._store = new Store(config);
    this._currentValue = "";
    config.searchEnabled = !isText && config.searchEnabled;
    this._canSearch = config.searchEnabled;
    this._isScrollingOnIe = false;
    this._highlightPosition = 0;
    this._wasTap = true;
    this._placeholderValue = this._generatePlaceholderValue();
    this._baseId = generateId(passedElement, "choices-");
    this._direction = passedElement.dir;
    if (canUseDom && !this._direction) {
      const { direction: elementDirection } = window.getComputedStyle(passedElement);
      const { direction: documentDirection } = window.getComputedStyle(document.documentElement);
      if (elementDirection !== documentDirection) {
        this._direction = elementDirection;
      }
    }
    this._idNames = {
      itemChoice: "item-choice"
    };
    this._templates = defaults.templates;
    this._render = this._render.bind(this);
    this._onFocus = this._onFocus.bind(this);
    this._onBlur = this._onBlur.bind(this);
    this._onKeyUp = this._onKeyUp.bind(this);
    this._onKeyDown = this._onKeyDown.bind(this);
    this._onInput = this._onInput.bind(this);
    this._onClick = this._onClick.bind(this);
    this._onTouchMove = this._onTouchMove.bind(this);
    this._onTouchEnd = this._onTouchEnd.bind(this);
    this._onMouseDown = this._onMouseDown.bind(this);
    this._onMouseOver = this._onMouseOver.bind(this);
    this._onFormReset = this._onFormReset.bind(this);
    this._onSelectKey = this._onSelectKey.bind(this);
    this._onEnterKey = this._onEnterKey.bind(this);
    this._onEscapeKey = this._onEscapeKey.bind(this);
    this._onDirectionKey = this._onDirectionKey.bind(this);
    this._onDeleteKey = this._onDeleteKey.bind(this);
    this._onChange = this._onChange.bind(this);
    this._onInvalid = this._onInvalid.bind(this);
    if (this.passedElement.isActive) {
      if (!config.silent) {
        console.warn("Trying to initialise Choices on element already initialised", { element });
      }
      this.initialised = true;
      this.initialisedOK = false;
      return;
    }
    this.init();
    this._initialItems = this._store.items.map((choice) => choice.value);
  }
  static get defaults() {
    return Object.preventExtensions({
      get options() {
        return USER_DEFAULTS;
      },
      get allOptions() {
        return DEFAULT_CONFIG;
      },
      get templates() {
        return templates_default;
      }
    });
  }
  init() {
    if (this.initialised || this.initialisedOK !== void 0) {
      return;
    }
    this._searcher = getSearcher(this.config);
    this._loadChoices();
    this._createTemplates();
    this._createElements();
    this._createStructure();
    if (this._isTextElement && !this.config.addItems || this.passedElement.element.hasAttribute("disabled") || !!this.passedElement.element.closest("fieldset:disabled")) {
      this.disable();
    } else {
      this.enable();
      this._addEventListeners();
    }
    this._initStore();
    this.initialised = true;
    this.initialisedOK = true;
    const { callbackOnInit } = this.config;
    if (typeof callbackOnInit === "function") {
      callbackOnInit.call(this);
    }
  }
  destroy() {
    if (!this.initialised) {
      return;
    }
    this._removeEventListeners();
    this.passedElement.reveal();
    this.containerOuter.unwrap(this.passedElement.element);
    this._store._listeners = [];
    this.clearStore(false);
    this._stopSearch();
    this._templates = _Choices.defaults.templates;
    this.initialised = false;
    this.initialisedOK = void 0;
  }
  enable() {
    if (this.passedElement.isDisabled) {
      this.passedElement.enable();
    }
    if (this.containerOuter.isDisabled) {
      this._addEventListeners();
      this.input.enable();
      this.containerOuter.enable();
    }
    return this;
  }
  disable() {
    if (!this.passedElement.isDisabled) {
      this.passedElement.disable();
    }
    if (!this.containerOuter.isDisabled) {
      this._removeEventListeners();
      this.input.disable();
      this.containerOuter.disable();
    }
    return this;
  }
  highlightItem(item, runEvent = true) {
    if (!item || !item.id) {
      return this;
    }
    const choice = this._store.items.find((c) => c.id === item.id);
    if (!choice || choice.highlighted) {
      return this;
    }
    this._store.dispatch(highlightItem(choice, true));
    if (runEvent) {
      this.passedElement.triggerEvent(EventType.highlightItem, getChoiceForOutput(choice));
    }
    return this;
  }
  unhighlightItem(item, runEvent = true) {
    if (!item || !item.id) {
      return this;
    }
    const choice = this._store.items.find((c) => c.id === item.id);
    if (!choice || !choice.highlighted) {
      return this;
    }
    this._store.dispatch(highlightItem(choice, false));
    if (runEvent) {
      this.passedElement.triggerEvent(EventType.unhighlightItem, getChoiceForOutput(choice));
    }
    return this;
  }
  highlightAll() {
    this._store.withTxn(() => {
      this._store.items.forEach((item) => {
        if (!item.highlighted) {
          this._store.dispatch(highlightItem(item, true));
          this.passedElement.triggerEvent(EventType.highlightItem, getChoiceForOutput(item));
        }
      });
    });
    return this;
  }
  unhighlightAll() {
    this._store.withTxn(() => {
      this._store.items.forEach((item) => {
        if (item.highlighted) {
          this._store.dispatch(highlightItem(item, false));
          this.passedElement.triggerEvent(EventType.highlightItem, getChoiceForOutput(item));
        }
      });
    });
    return this;
  }
  removeActiveItemsByValue(value) {
    this._store.withTxn(() => {
      this._store.items.filter((item) => item.value === value).forEach((item) => this._removeItem(item));
    });
    return this;
  }
  removeActiveItems(excludedId) {
    this._store.withTxn(() => {
      this._store.items.filter(({ id }) => id !== excludedId).forEach((item) => this._removeItem(item));
    });
    return this;
  }
  removeHighlightedItems(runEvent = false) {
    this._store.withTxn(() => {
      this._store.highlightedActiveItems.forEach((item) => {
        this._removeItem(item);
        if (runEvent) {
          this._triggerChange(item.value);
        }
      });
    });
    return this;
  }
  showDropdown(preventInputFocus) {
    if (this.dropdown.isActive) {
      return this;
    }
    if (preventInputFocus === void 0) {
      preventInputFocus = !this._canSearch;
    }
    this.dropdown.show();
    const rect = this.dropdown.element.getBoundingClientRect();
    this.containerOuter.open(rect.bottom, rect.height);
    if (!preventInputFocus) {
      this.input.focus();
    }
    requestAnimationFrame(() => {
      this.passedElement.triggerEvent(EventType.showDropdown);
      const activeElement = this.choiceList.element.querySelector(
        getClassNamesSelector(this.config.classNames.selectedState)
      );
      if (activeElement !== null && !isScrolledIntoView(activeElement, this.choiceList.element)) {
        this.choiceList.element.scrollTop = activeElement.offsetTop;
      }
    });
    return this;
  }
  hideDropdown(preventInputBlur) {
    if (!this.dropdown.isActive) {
      return this;
    }
    this._removeHighlightedChoices();
    requestAnimationFrame(() => {
      this.dropdown.hide();
      this.containerOuter.close();
      if (!preventInputBlur && this._canSearch) {
        this.input.removeActiveDescendant();
        this.input.blur();
      }
      this.passedElement.triggerEvent(EventType.hideDropdown);
    });
    return this;
  }
  getValue(valueOnly) {
    const values = this._store.items.map((item) => {
      return valueOnly ? item.value : getChoiceForOutput(item);
    });
    return this._isSelectOneElement || this.config.singleModeForMultiSelect ? values[0] : values;
  }
  setValue(items2) {
    if (!this.initialisedOK) {
      this._warnChoicesInitFailed("setValue");
      return this;
    }
    this._store.withTxn(() => {
      items2.forEach((value) => {
        if (value) {
          this._addChoice(mapInputToChoice(value, false));
        }
      });
    });
    this._searcher.reset();
    return this;
  }
  setChoiceByValue(value) {
    if (!this.initialisedOK) {
      this._warnChoicesInitFailed("setChoiceByValue");
      return this;
    }
    if (this._isTextElement) {
      return this;
    }
    this._store.withTxn(() => {
      const choiceValue = Array.isArray(value) ? value : [value];
      choiceValue.forEach((val) => this._findAndSelectChoiceByValue(val));
      this.unhighlightAll();
    });
    this._searcher.reset();
    return this;
  }
  /**
   * Set choices of select input via an array of objects (or function that returns array of object or promise of it),
   * a value field name and a label field name.
   * This behaves the same as passing items via the choices option but can be called after initialising Choices.
   * This can also be used to add groups of choices (see example 2); Optionally pass a true `replaceChoices` value to remove any existing choices.
   * Optionally pass a `customProperties` object to add additional data to your choices (useful when searching/filtering etc).
   *
   * **Input types affected:** select-one, select-multiple
   *
   * @example
   * ```js
   * const example = new Choices(element);
   *
   * example.setChoices([
   *   {value: 'One', label: 'Label One', disabled: true},
   *   {value: 'Two', label: 'Label Two', selected: true},
   *   {value: 'Three', label: 'Label Three'},
   * ], 'value', 'label', false);
   * ```
   *
   * @example
   * ```js
   * const example = new Choices(element);
   *
   * example.setChoices(async () => {
   *   try {
   *      const items = await fetch('/items');
   *      return items.json()
   *   } catch(err) {
   *      console.error(err)
   *   }
   * });
   * ```
   *
   * @example
   * ```js
   * const example = new Choices(element);
   *
   * example.setChoices([{
   *   label: 'Group one',
   *   id: 1,
   *   disabled: false,
   *   choices: [
   *     {value: 'Child One', label: 'Child One', selected: true},
   *     {value: 'Child Two', label: 'Child Two',  disabled: true},
   *     {value: 'Child Three', label: 'Child Three'},
   *   ]
   * },
   * {
   *   label: 'Group two',
   *   id: 2,
   *   disabled: false,
   *   choices: [
   *     {value: 'Child Four', label: 'Child Four', disabled: true},
   *     {value: 'Child Five', label: 'Child Five'},
   *     {value: 'Child Six', label: 'Child Six', customProperties: {
   *       description: 'Custom description about child six',
   *       random: 'Another random custom property'
   *     }},
   *   ]
   * }], 'value', 'label', false);
   * ```
   */
  setChoices(choicesArrayOrFetcher, value = "value", label = "label", replaceChoices = false, clearSearchFlag = true, replaceItems = false) {
    if (!this.initialisedOK) {
      this._warnChoicesInitFailed("setChoices");
      return this;
    }
    if (!this._isSelectElement) {
      throw new TypeError(`setChoices can't be used with INPUT based Choices`);
    }
    if (typeof value !== "string" || !value) {
      throw new TypeError(`value parameter must be a name of 'value' field in passed objects`);
    }
    if (typeof choicesArrayOrFetcher === "function") {
      const fetcher = choicesArrayOrFetcher(this);
      if (typeof Promise === "function" && fetcher instanceof Promise) {
        return new Promise((resolve) => requestAnimationFrame(resolve)).then(() => this._handleLoadingState(true)).then(() => fetcher).then(
          (data) => this.setChoices(data, value, label, replaceChoices, clearSearchFlag, replaceItems)
        ).catch((err) => {
          if (!this.config.silent) {
            console.error(err);
          }
        }).then(() => this._handleLoadingState(false)).then(() => this);
      }
      if (!Array.isArray(fetcher)) {
        throw new TypeError(
          `.setChoices first argument function must return either array of choices or Promise, got: ${typeof fetcher}`
        );
      }
      choicesArrayOrFetcher = fetcher;
    }
    if (!Array.isArray(choicesArrayOrFetcher)) {
      throw new TypeError(
        `.setChoices must be called either with array of choices with a function resulting into Promise of array of choices`
      );
    }
    this.containerOuter.removeLoadingState();
    this._store.withTxn(() => {
      if (clearSearchFlag) {
        this._isSearching = false;
      }
      if (replaceChoices) {
        this.clearChoices(true, replaceItems);
      }
      const isDefaultValue = value === "value";
      const isDefaultLabel = label === "label";
      choicesArrayOrFetcher.forEach((groupOrChoice) => {
        if ("choices" in groupOrChoice) {
          let group = groupOrChoice;
          if (!isDefaultLabel) {
            group = {
              ...group,
              label: group[label]
            };
          }
          this._addGroup(mapInputToChoice(group, true));
        } else {
          let choice = groupOrChoice;
          if (!isDefaultLabel || !isDefaultValue) {
            choice = {
              ...choice,
              value: choice[value],
              label: choice[label]
            };
          }
          const choiceFull = mapInputToChoice(choice, false);
          this._addChoice(choiceFull);
          if (choiceFull.placeholder && !this._hasNonChoicePlaceholder) {
            this._placeholderValue = unwrapStringForEscaped(choiceFull.label);
          }
        }
      });
      this.unhighlightAll();
    });
    if (this.dropdown.isActive && this._canAddUserChoices) {
      this._canCreateItem(this.input.value);
    }
    this._searcher.reset();
    return this;
  }
  refresh(withEvents = false, selectFirstOption = false, deselectAll = false) {
    if (!this._isSelectElement) {
      if (!this.config.silent) {
        console.warn("refresh method can only be used on choices backed by a <select> element");
      }
      return this;
    }
    this._store.withTxn(() => {
      const choicesFromOptions = this.passedElement.optionsAsChoices();
      const existingItems = {};
      if (!deselectAll) {
        this._store.items.forEach((choice) => {
          if (choice.id && choice.active && choice.selected) {
            existingItems[choice.value] = true;
          }
        });
      }
      this.clearStore(false);
      const updateChoice = (choice) => {
        if (deselectAll) {
          this._store.dispatch(removeItem(choice));
        } else if (existingItems[choice.value]) {
          choice.selected = true;
        }
      };
      choicesFromOptions.forEach((groupOrChoice) => {
        if ("choices" in groupOrChoice) {
          groupOrChoice.choices.forEach(updateChoice);
          return;
        }
        updateChoice(groupOrChoice);
      });
      this._addPredefinedChoices(choicesFromOptions, selectFirstOption, withEvents);
      if (this._isSearching) {
        this._searchChoices(this.input.value);
      }
    });
    return this;
  }
  removeChoice(value) {
    const choice = this._store.choices.find((c) => c.value === value);
    if (!choice) {
      return this;
    }
    this._clearNotice();
    this._store.dispatch(removeChoice(choice));
    this._searcher.reset();
    if (choice.selected) {
      this.passedElement.triggerEvent(EventType.removeItem, getChoiceForOutput(choice));
    }
    return this;
  }
  clearChoices(clearOptions = true, clearItems = false) {
    if (clearOptions) {
      if (clearItems) {
        this.passedElement.element.replaceChildren("");
      } else {
        this.passedElement.element.querySelectorAll(":not([selected])").forEach((el) => {
          el.remove();
        });
      }
    }
    this.itemList.element.replaceChildren("");
    this.choiceList.element.replaceChildren("");
    this._clearNotice();
    this._store.withTxn(() => {
      const items2 = clearItems ? [] : this._store.items;
      this._store.reset();
      items2.forEach((item) => {
        this._store.dispatch(addChoice(item));
        this._store.dispatch(addItem(item));
      });
    });
    this._searcher.reset();
    return this;
  }
  clearStore(clearOptions = true) {
    this.clearChoices(clearOptions, true);
    this._stopSearch();
    this._lastAddedChoiceId = 0;
    this._lastAddedGroupId = 0;
    return this;
  }
  clearInput() {
    const shouldSetInputWidth = !this._isSelectOneElement;
    this.input.clear(shouldSetInputWidth);
    this._stopSearch();
    return this;
  }
  _validateConfig() {
    const { config } = this;
    const invalidConfigOptions = diff(config, DEFAULT_CONFIG);
    if (invalidConfigOptions.length) {
      console.warn("Unknown config option(s) passed", invalidConfigOptions.join(", "));
    }
    if (config.allowHTML && config.allowHtmlUserInput) {
      if (config.addItems) {
        console.warn(
          "Warning: allowHTML/allowHtmlUserInput/addItems all being true is strongly not recommended and may lead to XSS attacks"
        );
      }
      if (config.addChoices) {
        console.warn(
          "Warning: allowHTML/allowHtmlUserInput/addChoices all being true is strongly not recommended and may lead to XSS attacks"
        );
      }
    }
  }
  _render(changes = { choices: true, groups: true, items: true }) {
    if (this._store.inTxn()) {
      return;
    }
    if (this._isSelectElement) {
      if (changes.choices || changes.groups) {
        this._renderChoices();
      }
    }
    if (changes.items) {
      this._renderItems();
    }
  }
  _renderChoices() {
    if (!this._canAddItems()) {
      return;
    }
    const { config, _isSearching: isSearching } = this;
    const { activeGroups, activeChoices } = this._store;
    const renderLimit = isSearching ? config.searchResultLimit : config.renderChoiceLimit;
    if (this._isSelectElement) {
      const backingOptions = activeChoices.filter((choice) => !choice.element);
      if (backingOptions.length) {
        this.passedElement.addOptions(backingOptions);
      }
    }
    const fragment = document.createDocumentFragment();
    const renderableChoices = (choices2) => choices2.filter(
      (choice) => !choice.placeholder && (isSearching ? (config.searchRenderSelectedChoices || !choice.selected) && !!choice.rank : config.renderSelectedChoices || !choice.selected)
    );
    const showLabel = config.appendGroupInSearch && isSearching;
    let selectableChoices = false;
    let hasCollapsedGroupHeading = false;
    let highlightedEl = null;
    const highlightedChoiceId = this._getHighlightedChoiceId();
    const previousVisibleChoices = this._getSelectableChoiceElements();
    const renderChoices = (choices2, withinGroup) => {
      if (isSearching) {
        choices2.sort(sortByRank);
      } else if (config.shouldSort) {
        choices2.sort(config.sorter);
      }
      let choiceLimit = choices2.length;
      choiceLimit = !withinGroup && renderLimit > 0 && choiceLimit > renderLimit ? renderLimit : choiceLimit;
      choiceLimit--;
      choices2.every((choice, index) => {
        const dropdownItem = choice.choiceEl || this._templates.choice(
          config,
          choice,
          config.itemSelectText,
          showLabel && choice.group ? choice.group.label : void 0
        );
        choice.choiceEl = dropdownItem;
        removeClassesFromElement(dropdownItem, config.classNames.highlightedState);
        fragment.appendChild(dropdownItem);
        if (isSearching || !choice.selected) {
          selectableChoices = true;
        } else if (!highlightedEl && !choice.disabled) {
          highlightedEl = dropdownItem;
        }
        return index < choiceLimit;
      });
    };
    if (activeChoices.length) {
      if (config.resetScrollPosition) {
        requestAnimationFrame(() => this.choiceList.scrollToTop());
      }
      if (!this._hasNonChoicePlaceholder && !isSearching && this._isSelectOneElement) {
        renderChoices(
          activeChoices.filter((choice) => choice.placeholder && !choice.group),
          false
        );
      }
      if (activeGroups.length && !isSearching) {
        if (config.shouldSort) {
          activeGroups.sort(config.sorter);
        }
        renderChoices(
          activeChoices.filter((choice) => !choice.placeholder && !choice.group),
          false
        );
        activeGroups.forEach((group) => {
          const groupChoices = renderableChoices(group.choices);
          if (groupChoices.length) {
            if (group.label) {
              const dropdownGroup = this._getGroupElement(group);
              dropdownGroup.remove();
              fragment.appendChild(dropdownGroup);
              hasCollapsedGroupHeading || (hasCollapsedGroupHeading = this.isGroupCollapsed(group));
            }
            if (!this.isGroupCollapsed(group)) {
              renderChoices(groupChoices, true);
            }
          }
        });
      } else {
        renderChoices(renderableChoices(activeChoices), false);
      }
    }
    if (!selectableChoices) {
      if (hasCollapsedGroupHeading) {
        if (this._notice && this._notice.type === NoticeTypes.noChoices) {
          this._clearNotice();
        }
      } else if (isSearching || !fragment.children.length || !config.renderSelectedChoices) {
        if (!this._notice) {
          this._notice = {
            text: resolveStringFunction(isSearching ? config.noResultsText : config.noChoicesText),
            type: isSearching ? NoticeTypes.noResults : NoticeTypes.noChoices
          };
        }
        fragment.replaceChildren("");
      }
    }
    this._renderNotice(fragment);
    this.choiceList.element.replaceChildren(fragment);
    this._restoreHighlightAfterRender(highlightedChoiceId, previousVisibleChoices, highlightedEl);
  }
  _renderItems() {
    const items2 = this._store.items || [];
    const itemList = this.itemList.element;
    const { config } = this;
    const fragment = document.createDocumentFragment();
    const itemFromList = (item) => itemList.querySelector(`[data-item][data-id="${item.id}"]`);
    const addItemToFragment = (item) => {
      let el = item.itemEl;
      if (el && el.parentElement) {
        return;
      }
      el = itemFromList(item) || this._templates.item(config, item, config.removeItemButton);
      item.itemEl = el;
      fragment.appendChild(el);
    };
    items2.forEach(addItemToFragment);
    let addedItems = !!fragment.childNodes.length;
    if (this._isSelectOneElement) {
      const existingItems = itemList.children.length;
      if (addedItems || existingItems > 1) {
        const placeholder = itemList.querySelector(getClassNamesSelector(config.classNames.placeholder));
        if (placeholder) {
          placeholder.remove();
        }
      } else if (!addedItems && !existingItems && this._placeholderValue) {
        addedItems = true;
        addItemToFragment(
          mapInputToChoice(
            {
              selected: true,
              value: "",
              label: this._placeholderValue,
              placeholder: true
            },
            false
          )
        );
      }
    }
    if (addedItems) {
      itemList.append(fragment);
      if (config.shouldSortItems && !this._isSelectOneElement) {
        items2.sort(config.sorter);
        items2.forEach((item) => {
          const el = itemFromList(item);
          if (el) {
            el.remove();
            fragment.append(el);
          }
        });
        itemList.append(fragment);
      }
    }
    if (this._isTextElement) {
      this.passedElement.value = items2.map(({ value }) => value).join(config.delimiter);
    }
  }
  _displayNotice(text, type, openDropdown = true) {
    const oldNotice = this._notice;
    if (oldNotice && (oldNotice.type === type && oldNotice.text === text || oldNotice.type === NoticeTypes.addChoice && (type === NoticeTypes.noResults || type === NoticeTypes.noChoices))) {
      if (openDropdown) {
        this.showDropdown(true);
      }
      return;
    }
    this._clearNotice();
    this._notice = text ? {
      text,
      type
    } : void 0;
    this._renderNotice();
    if (openDropdown && text) {
      this.showDropdown(true);
    }
  }
  _clearNotice() {
    if (!this._notice) {
      return;
    }
    const noticeElement = this.choiceList.element.querySelector(
      getClassNamesSelector(this.config.classNames.notice)
    );
    if (noticeElement) {
      noticeElement.remove();
    }
    this._notice = void 0;
  }
  _renderNotice(fragment) {
    const noticeConf = this._notice;
    if (noticeConf) {
      const notice = this._templates.notice(this.config, noticeConf.text, noticeConf.type);
      if (fragment) {
        fragment.append(notice);
      } else {
        this.choiceList.prepend(notice);
      }
    }
  }
  /**
   * @deprecated Use utils.getChoiceForOutput
   */
  // eslint-disable-next-line class-methods-use-this
  _getChoiceForOutput(choice, keyCode) {
    return getChoiceForOutput(choice, keyCode);
  }
  _triggerChange(value) {
    if (value === void 0 || value === null) {
      return;
    }
    this.passedElement.triggerEvent(EventType.change, {
      value
    });
  }
  _handleButtonAction(element) {
    const { items: items2 } = this._store;
    if (!items2.length || !this.config.removeItems || !this.config.removeItemButton) {
      return;
    }
    const id = element && parseDataSetId(element.closest("[data-id]"));
    const itemToRemove = id && items2.find((item) => item.id === id);
    if (!itemToRemove) {
      return;
    }
    this._store.withTxn(() => {
      this._removeItem(itemToRemove);
      this._triggerChange(itemToRemove.value);
      if (this._isSelectOneElement && !this._hasNonChoicePlaceholder) {
        const placeholderChoice = (this.config.shouldSort ? this._store.choices.reverse() : this._store.choices).find(
          (choice) => choice.placeholder
        );
        if (placeholderChoice) {
          this._addItem(placeholderChoice);
          this.unhighlightAll();
          if (placeholderChoice.value) {
            this._triggerChange(placeholderChoice.value);
          }
        }
      }
    });
  }
  _handleItemAction(element, hasShiftKey = false) {
    const { items: items2 } = this._store;
    if (!items2.length || !this.config.removeItems || this._isSelectOneElement) {
      return;
    }
    const id = parseDataSetId(element);
    if (!id) {
      return;
    }
    items2.forEach((item) => {
      if (item.id === id && !item.highlighted) {
        this.highlightItem(item);
      } else if (!hasShiftKey && item.highlighted) {
        this.unhighlightItem(item);
      }
    });
    this.input.focus();
  }
  _handleChoiceAction(element) {
    const id = parseDataSetId(element);
    const choice = id && this._store.getChoiceById(id);
    if (!choice || choice.disabled) {
      return false;
    }
    const hasActiveDropdown = this.dropdown.isActive;
    if (!choice.selected) {
      if (!this._canAddItems()) {
        return true;
      }
      this._store.withTxn(() => {
        this._addItem(choice, true, true);
        this.clearInput();
        this.unhighlightAll();
      });
      this._triggerChange(choice.value);
    }
    if (hasActiveDropdown && this.config.closeDropdownOnSelect) {
      this.hideDropdown(true);
      this.containerOuter.element.focus();
    }
    return true;
  }
  _handleBackspace(items2) {
    const { config } = this;
    if (!config.removeItems || !items2.length) {
      return;
    }
    const lastItem = items2[items2.length - 1];
    const hasHighlightedItems = items2.some((item) => item.highlighted);
    if (config.editItems && !hasHighlightedItems && lastItem) {
      this.input.value = lastItem.value;
      this.input.setWidth();
      this._removeItem(lastItem);
      this._triggerChange(lastItem.value);
    } else {
      if (!hasHighlightedItems) {
        this.highlightItem(lastItem, false);
      }
      this.removeHighlightedItems(true);
    }
  }
  _loadChoices() {
    const { config } = this;
    if (this._isTextElement) {
      this._presetChoices = config.items.map((e) => mapInputToChoice(e, false));
      if (this.passedElement.value) {
        const elementItems = this.passedElement.value.split(config.delimiter).map((e) => mapInputToChoice(e, false, this.config.allowHtmlUserInput));
        this._presetChoices = this._presetChoices.concat(elementItems);
      }
      this._presetChoices.forEach((choice) => {
        choice.selected = true;
      });
    } else if (this._isSelectElement) {
      this._presetChoices = config.choices.map((e) => mapInputToChoice(e, true));
      const choicesFromOptions = this.passedElement.optionsAsChoices();
      if (choicesFromOptions) {
        this._presetChoices.push(...choicesFromOptions);
      }
    }
  }
  _handleLoadingState(setLoading = true) {
    const el = this.itemList.element;
    if (setLoading) {
      this.disable();
      this.containerOuter.addLoadingState();
      if (this._isSelectOneElement) {
        el.replaceChildren(this._templates.placeholder(this.config, this.config.loadingText));
      } else {
        this.input.placeholder = this.config.loadingText;
      }
    } else {
      this.enable();
      this.containerOuter.removeLoadingState();
      if (this._isSelectOneElement) {
        el.replaceChildren("");
        this._render();
      } else {
        this.input.placeholder = this._placeholderValue || "";
      }
    }
  }
  _handleSearch(value) {
    if (!this.input.isFocussed) {
      return;
    }
    if (value !== null && typeof value !== "undefined" && value.length >= this.config.searchFloor) {
      const resultCount = this.config.searchChoices ? this._searchChoices(value) : 0;
      if (resultCount !== null) {
        this.passedElement.triggerEvent(EventType.search, {
          value,
          resultCount
        });
      }
    } else if (this._store.choices.some((option) => !option.active)) {
      this._stopSearch();
    }
  }
  _canAddItems() {
    const { config } = this;
    const { maxItemCount, maxItemText } = config;
    if (!config.singleModeForMultiSelect && maxItemCount > 0 && maxItemCount <= this._store.items.length) {
      this.choiceList.element.replaceChildren("");
      this._notice = void 0;
      this._displayNotice(
        typeof maxItemText === "function" ? maxItemText(maxItemCount) : maxItemText,
        NoticeTypes.addChoice,
        false
      );
      return false;
    }
    if (this._notice && this._notice.type === NoticeTypes.addChoice) {
      this._clearNotice();
    }
    return true;
  }
  _canCreateItem(value) {
    const { config } = this;
    let canAddItem = true;
    let notice = "";
    if (canAddItem) {
      const foundChoice = this._store.choices.find((choice) => config.valueComparer(choice.value, value));
      if (foundChoice) {
        if (this._isSelectElement) {
          this._displayNotice("", NoticeTypes.addChoice);
          return false;
        }
        if (!config.duplicateItemsAllowed) {
          canAddItem = false;
          notice = resolveNoticeFunction(config.uniqueItemText, value, void 0);
        }
      }
    }
    if (canAddItem && typeof config.addItemFilter === "function" && !config.addItemFilter(value)) {
      canAddItem = false;
      notice = resolveNoticeFunction(config.customAddItemText, value, void 0);
    }
    if (canAddItem) {
      notice = resolveNoticeFunction(config.addItemText, value, void 0);
    }
    if (notice) {
      this._displayNotice(notice, NoticeTypes.addChoice);
    }
    return canAddItem;
  }
  _searchChoices(value) {
    const newValue = value.trim().replace(/\s{2,}/, " ");
    if (!newValue.length || newValue === this._currentValue) {
      return null;
    }
    const searcher = this._searcher;
    if (searcher.isEmptyIndex()) {
      searcher.index(this._store.searchableChoices);
    }
    const results = searcher.search(newValue);
    this._currentValue = newValue;
    this._highlightPosition = 0;
    this._isSearching = true;
    const notice = this._notice;
    const noticeType = notice && notice.type;
    if (noticeType !== NoticeTypes.addChoice) {
      if (!results.length) {
        this._displayNotice(resolveStringFunction(this.config.noResultsText), NoticeTypes.noResults);
      } else {
        this._clearNotice();
      }
    }
    this._store.dispatch(filterChoices(results));
    const { searchResultLimit, searchRenderSelectedChoices } = this.config;
    const selectableResults = results.filter(
      ({ item, rank }) => !!rank && !item.disabled && (searchRenderSelectedChoices || !item.selected)
    );
    return searchResultLimit > 0 ? Math.min(selectableResults.length, searchResultLimit) : selectableResults.length;
  }
  _stopSearch() {
    if (this._isSearching) {
      this._currentValue = "";
      this._isSearching = false;
      this._clearNotice();
      this._store.dispatch(activateChoices(true));
      this.passedElement.triggerEvent(EventType.search, {
        value: "",
        resultCount: 0
      });
    }
  }
  _addEventListeners() {
    const documentElement = this._docRoot;
    const outerElement = this.containerOuter.element;
    const inputElement = this.input.element;
    const passedElement = this.passedElement.element;
    documentElement.addEventListener("touchend", this._onTouchEnd, true);
    outerElement.addEventListener("keydown", this._onKeyDown, true);
    outerElement.addEventListener("mousedown", this._onMouseDown, true);
    documentElement.addEventListener("click", this._onClick, { passive: true });
    documentElement.addEventListener("touchmove", this._onTouchMove, {
      passive: true
    });
    this.dropdown.element.addEventListener("mouseover", this._onMouseOver, {
      passive: true
    });
    if (this._isSelectOneElement) {
      outerElement.addEventListener("focus", this._onFocus, {
        passive: true
      });
      outerElement.addEventListener("blur", this._onBlur, {
        passive: true
      });
    }
    inputElement.addEventListener("keyup", this._onKeyUp, {
      passive: true
    });
    inputElement.addEventListener("input", this._onInput, {
      passive: true
    });
    inputElement.addEventListener("focus", this._onFocus, {
      passive: true
    });
    inputElement.addEventListener("blur", this._onBlur, {
      passive: true
    });
    if (inputElement.form) {
      inputElement.form.addEventListener("reset", this._onFormReset, {
        passive: true
      });
    }
    if (passedElement.hasAttribute("required")) {
      passedElement.addEventListener("change", this._onChange, {
        passive: true
      });
      passedElement.addEventListener("invalid", this._onInvalid, {
        passive: true
      });
    }
    this.input.addEventListeners();
  }
  _removeEventListeners() {
    const documentElement = this._docRoot;
    const outerElement = this.containerOuter.element;
    const inputElement = this.input.element;
    const passedElement = this.passedElement.element;
    documentElement.removeEventListener("touchend", this._onTouchEnd, true);
    outerElement.removeEventListener("keydown", this._onKeyDown, true);
    outerElement.removeEventListener("mousedown", this._onMouseDown, true);
    documentElement.removeEventListener("click", this._onClick);
    documentElement.removeEventListener("touchmove", this._onTouchMove);
    this.dropdown.element.removeEventListener("mouseover", this._onMouseOver);
    if (this._isSelectOneElement) {
      outerElement.removeEventListener("focus", this._onFocus);
      outerElement.removeEventListener("blur", this._onBlur);
    }
    inputElement.removeEventListener("keyup", this._onKeyUp);
    inputElement.removeEventListener("input", this._onInput);
    inputElement.removeEventListener("focus", this._onFocus);
    inputElement.removeEventListener("blur", this._onBlur);
    if (inputElement.form) {
      inputElement.form.removeEventListener("reset", this._onFormReset);
    }
    if (passedElement.hasAttribute("required")) {
      passedElement.removeEventListener("change", this._onChange);
      passedElement.removeEventListener("invalid", this._onInvalid);
    }
    this.input.removeEventListeners();
  }
  _onKeyDown(event) {
    const { keyCode } = event;
    const hasActiveDropdown = this.dropdown.isActive;
    const wasPrintableChar = event.key.length === 1 || event.key.length === 2 && event.key.charCodeAt(0) >= 55296 || event.key === "Unidentified";
    if (!this._isTextElement && !hasActiveDropdown && keyCode !== KeyCodeMap.ESC_KEY && keyCode !== KeyCodeMap.TAB_KEY && keyCode !== KeyCodeMap.SHIFT_KEY) {
      this.showDropdown();
      if (!this.input.isFocussed && wasPrintableChar && !this._isGroupHeadingTarget(event)) {
        this.input.value += event.key;
        if (event.key === " ") {
          event.preventDefault();
        }
      }
    }
    switch (keyCode) {
      case KeyCodeMap.A_KEY:
        return this._onSelectKey(event, this.itemList.element.hasChildNodes());
      case KeyCodeMap.ENTER_KEY:
        if (this._onGroupHeadingKey(event)) {
          return;
        }
        return this._onEnterKey(event, hasActiveDropdown);
      case KeyCodeMap.SPACE_KEY:
        this._onGroupHeadingKey(event);
        return;
      case KeyCodeMap.HOME_KEY:
      case KeyCodeMap.END_KEY:
        return this._onHomeEndKey(event, keyCode);
      case KeyCodeMap.ESC_KEY:
        return this._onEscapeKey(event, hasActiveDropdown);
      case KeyCodeMap.UP_KEY:
      case KeyCodeMap.PAGE_UP_KEY:
      case KeyCodeMap.DOWN_KEY:
      case KeyCodeMap.PAGE_DOWN_KEY:
        return this._onDirectionKey(event, hasActiveDropdown);
      case KeyCodeMap.DELETE_KEY:
      case KeyCodeMap.BACK_KEY:
        return this._onDeleteKey(event, this._store.items, this.input.isFocussed);
      default:
    }
  }
  _isGroupHeadingTarget(event) {
    const target = event.target instanceof Element ? event.target : null;
    return !!target && !!target.closest("[data-group-toggle]");
  }
  /**
   * Enter or Space on a group heading toggles that group and must take
   * priority over choosing the highlighted option.
   */
  _onGroupHeadingKey(event) {
    const target = event.target instanceof Element ? event.target : null;
    const heading = target && target.closest("[data-group-toggle]");
    if (!heading) {
      return false;
    }
    const groupKey = heading.dataset.groupKey;
    if (!groupKey) {
      return false;
    }
    event.preventDefault();
    event.stopPropagation();
    this.toggleGroup(groupKey);
    return true;
  }
  _onHomeEndKey(event, keyCode) {
    if (!this.dropdown.isActive) {
      return;
    }
    const choices2 = this._getSelectableChoiceElements();
    event.preventDefault();
    this._canSearch = false;
    if (!choices2.length) {
      this._clearHighlight();
      return;
    }
    if (keyCode === KeyCodeMap.HOME_KEY) {
      this._highlightChoiceByIndex(0);
    } else {
      this._highlightChoiceByIndex(choices2.length - 1);
    }
  }
  _onKeyUp() {
    this._canSearch = this.config.searchEnabled;
  }
  _onInput() {
    const { value } = this.input;
    if (!value) {
      if (this._isTextElement) {
        this.hideDropdown(true);
      } else {
        this._stopSearch();
      }
      return;
    }
    if (!this._canAddItems()) {
      return;
    }
    if (this._canSearch) {
      this._handleSearch(value);
    }
    if (!this._canAddUserChoices) {
      return;
    }
    this._canCreateItem(value);
    if (this._isSelectElement) {
      this._highlightPosition = 0;
      this._highlightChoice();
    }
  }
  _onSelectKey(event, hasItems) {
    if ((event.ctrlKey || event.metaKey) && hasItems) {
      this._canSearch = false;
      const shouldHightlightAll = this.config.removeItems && !this.input.value && this.input.element === document.activeElement;
      if (shouldHightlightAll) {
        this.highlightAll();
      }
    }
  }
  _onEnterKey(event, hasActiveDropdown) {
    const { value } = this.input;
    const target = event.target;
    event.preventDefault();
    if (target && target.hasAttribute("data-button")) {
      this._handleButtonAction(target);
      return;
    }
    if (!hasActiveDropdown) {
      if (this._isSelectElement || this._notice) {
        this.showDropdown();
      }
      return;
    }
    const highlightedState = getClassNames(this.config.classNames.highlightedState);
    const highlightedChoice = this._getSelectableChoiceElements().find(
      (element) => highlightedState.some((className) => element.classList.contains(className))
    );
    if (highlightedChoice && this._handleChoiceAction(highlightedChoice)) {
      return;
    }
    if (!target || !value) {
      this.hideDropdown(true);
      return;
    }
    if (!this._canAddItems()) {
      return;
    }
    let addedItem = false;
    this._store.withTxn(() => {
      addedItem = this._findAndSelectChoiceByValue(value, true);
      if (!addedItem) {
        if (!this._canAddUserChoices) {
          return;
        }
        if (!this._canCreateItem(value)) {
          return;
        }
        this._addChoice(mapInputToChoice(value, false, this.config.allowHtmlUserInput), true, true);
        addedItem = true;
      }
      this.clearInput();
      this.unhighlightAll();
    });
    if (!addedItem) {
      return;
    }
    this._triggerChange(value);
    if (this.config.closeDropdownOnSelect) {
      this.hideDropdown(true);
    }
  }
  _onEscapeKey(event, hasActiveDropdown) {
    if (hasActiveDropdown) {
      event.stopPropagation();
      this.hideDropdown(true);
      this._stopSearch();
      this.containerOuter.element.focus();
    }
  }
  _onDirectionKey(event, hasActiveDropdown) {
    const { keyCode } = event;
    if (hasActiveDropdown || this._isSelectOneElement) {
      this.showDropdown();
      this._canSearch = false;
      const directionInt = keyCode === KeyCodeMap.DOWN_KEY || keyCode === KeyCodeMap.PAGE_DOWN_KEY ? 1 : -1;
      const skipKey = event.metaKey || keyCode === KeyCodeMap.PAGE_DOWN_KEY || keyCode === KeyCodeMap.PAGE_UP_KEY;
      const choices2 = this._getSelectableChoiceElements();
      let nextEl = null;
      if (!choices2.length) {
        this._clearHighlight();
      } else if (skipKey) {
        nextEl = directionInt > 0 ? choices2[choices2.length - 1] : choices2[0];
      } else {
        const currentEl = this.dropdown.element.querySelector(getClassNamesSelector(this.config.classNames.highlightedState)) || this.dropdown.element.querySelector(getClassNamesSelector(this.config.classNames.selectedState));
        if (currentEl && choices2.includes(currentEl)) {
          const currentIndex = choices2.indexOf(currentEl);
          const targetIndex = currentIndex + directionInt;
          if (targetIndex >= 0 && targetIndex < choices2.length) {
            nextEl = choices2[targetIndex];
          }
        } else {
          nextEl = directionInt > 0 ? choices2[0] : choices2[choices2.length - 1];
        }
      }
      if (nextEl) {
        if (!isScrolledIntoView(nextEl, this.choiceList.element, directionInt)) {
          this.choiceList.scrollToChildElement(nextEl, directionInt);
        }
        this._highlightChoice(nextEl);
      }
      event.preventDefault();
    }
  }
  _onDeleteKey(event, items2, hasFocusedInput) {
    if (!this._isSelectOneElement && !event.target.value && hasFocusedInput) {
      this._handleBackspace(items2);
      event.preventDefault();
    }
  }
  _onTouchMove() {
    if (this._wasTap) {
      this._wasTap = false;
    }
  }
  _onTouchEnd(event) {
    const { target } = event || event.touches[0];
    const touchWasWithinContainer = this._wasTap && this.containerOuter.element.contains(target);
    if (touchWasWithinContainer) {
      const containerWasExactTarget = target === this.containerOuter.element || target === this.containerInner.element;
      if (containerWasExactTarget) {
        if (this._isTextElement) {
          this.input.focus();
        } else if (this._isSelectMultipleElement) {
          this.showDropdown();
        }
      }
      event.stopPropagation();
    }
    this._wasTap = true;
  }
  /**
   * Handles mousedown event in capture mode for containetOuter.element
   */
  _onMouseDown(event) {
    const { target } = event;
    if (!(target instanceof Element)) {
      return;
    }
    if (IS_IE11 && this.choiceList.element.contains(target)) {
      const firstChoice = this.choiceList.element.firstElementChild;
      this._isScrollingOnIe = this._direction === "ltr" ? event.offsetX >= firstChoice.offsetWidth : event.offsetX < firstChoice.offsetLeft;
    }
    if (target === this.input.element) {
      return;
    }
    const groupHeading = target.closest("[data-group-toggle]");
    if (groupHeading instanceof HTMLElement) {
      const { groupKey } = groupHeading.dataset;
      if (groupKey) {
        this.toggleGroup(groupKey);
      }
      event.preventDefault();
      return;
    }
    const item = target.closest("[data-button],[data-item],[data-choice]");
    if (item instanceof HTMLElement) {
      if ("button" in item.dataset) {
        this._handleButtonAction(item);
      } else if ("item" in item.dataset) {
        this._handleItemAction(item, event.shiftKey);
      } else if ("choice" in item.dataset) {
        this._handleChoiceAction(item);
      }
    }
    event.preventDefault();
  }
  /**
   * Handles mouseover event over this.dropdown
   * @param {MouseEvent} event
   */
  _onMouseOver({ target }) {
    if (target instanceof HTMLElement && "choice" in target.dataset && target.getAttribute("aria-disabled") !== "true") {
      this._highlightChoice(target);
    }
  }
  _onClick({ target }) {
    const { containerOuter } = this;
    const clickWasWithinContainer = containerOuter.element.contains(target);
    if (clickWasWithinContainer) {
      if (!this.dropdown.isActive && !containerOuter.isDisabled) {
        if (this._isTextElement) {
          if (document.activeElement !== this.input.element) {
            this.input.focus();
          }
        } else {
          containerOuter.element.focus();
          this.showDropdown();
        }
      } else if (this._isSelectOneElement && target !== this.input.element && !this.dropdown.element.contains(target)) {
        this.hideDropdown();
      }
    } else {
      containerOuter.removeFocusState();
      this.hideDropdown(true);
      this.unhighlightAll();
    }
  }
  _onFocus({ target }) {
    const { containerOuter } = this;
    const focusWasWithinContainer = target && containerOuter.element.contains(target);
    if (!focusWasWithinContainer) {
      return;
    }
    const targetIsInput = target === this.input.element;
    if (this._isTextElement) {
      if (targetIsInput) {
        containerOuter.addFocusState();
      }
    } else if (this._isSelectMultipleElement) {
      if (targetIsInput) {
        this.showDropdown(true);
        containerOuter.addFocusState();
      }
    } else {
      containerOuter.addFocusState();
      if (targetIsInput) {
        this.showDropdown(true);
      }
    }
  }
  _onBlur({ target }) {
    const { containerOuter } = this;
    const blurWasWithinContainer = target && containerOuter.element.contains(target);
    if (blurWasWithinContainer && !this._isScrollingOnIe) {
      if (target === this.input.element) {
        const activeRoot = this._docRoot;
        const nextTarget = activeRoot.activeElement || null;
        const focusMovedToGroupToggle = nextTarget instanceof Element && !!nextTarget.closest("[data-group-toggle]");
        if (focusMovedToGroupToggle) {
          return;
        }
        containerOuter.removeFocusState();
        this.hideDropdown(true);
        if (this._isTextElement || this._isSelectMultipleElement) {
          this.unhighlightAll();
        }
      } else if (target === this.containerOuter.element) {
        containerOuter.removeFocusState();
        if (!this.config.searchEnabled) {
          this.hideDropdown(true);
        }
      }
    } else {
      this._isScrollingOnIe = false;
      this.input.element.focus();
    }
  }
  _onFormReset() {
    this._store.withTxn(() => {
      this.clearInput();
      this.hideDropdown();
      this.refresh(false, false, true);
      if (this._initialItems.length) {
        this.setChoiceByValue(this._initialItems);
      }
    });
  }
  _onChange(event) {
    if (!event.target.checkValidity()) {
      return;
    }
    this.containerOuter.removeInvalidState();
  }
  _onInvalid() {
    this.containerOuter.addInvalidState();
  }
  /**
   * Removes any highlighted choice options
   */
  _removeHighlightedChoices() {
    const { highlightedState } = this.config.classNames;
    const highlightedChoices = Array.from(
      this.dropdown.element.querySelectorAll(getClassNamesSelector(highlightedState))
    );
    highlightedChoices.forEach((choice) => {
      removeClassesFromElement(choice, highlightedState);
      choice.setAttribute("aria-selected", "false");
    });
  }
  _highlightChoice(el = null) {
    const choices2 = this._getSelectableChoiceElements();
    if (!choices2.length) {
      this._clearHighlight();
      return;
    }
    let passedEl = el;
    const { highlightedState } = this.config.classNames;
    this._removeHighlightedChoices();
    if (passedEl && choices2.includes(passedEl)) {
      this._highlightPosition = choices2.indexOf(passedEl);
    } else {
      passedEl = null;
    }
    if (!passedEl) {
      if (choices2.length > this._highlightPosition) {
        passedEl = choices2[this._highlightPosition];
      } else {
        passedEl = choices2[choices2.length - 1];
      }
      if (!passedEl) {
        passedEl = choices2[0];
      }
      this._highlightPosition = choices2.indexOf(passedEl);
    }
    addClassesToElement(passedEl, highlightedState);
    passedEl.setAttribute("aria-selected", "true");
    this.passedElement.triggerEvent(EventType.highlightChoice, {
      el: passedEl
    });
    if (this.dropdown.isActive) {
      this.input.setActiveDescendant(passedEl.id);
      this.containerOuter.setActiveDescendant(passedEl.id);
    }
  }
  _addItem(item, withEvents = true, userTriggered = false) {
    if (!item.id) {
      throw new TypeError("item.id must be set before _addItem is called for a choice/item");
    }
    if (this.config.singleModeForMultiSelect || this._isSelectOneElement) {
      this.removeActiveItems(item.id);
    }
    this._store.dispatch(addItem(item));
    if (withEvents) {
      const eventChoice = getChoiceForOutput(item);
      this.passedElement.triggerEvent(EventType.addItem, eventChoice);
      if (userTriggered) {
        this.passedElement.triggerEvent(EventType.choice, eventChoice);
      }
    }
  }
  _removeItem(item) {
    if (!item.id) {
      return;
    }
    this._store.dispatch(removeItem(item));
    const notice = this._notice;
    if (notice && notice.type === NoticeTypes.noChoices) {
      this._clearNotice();
    }
    this.passedElement.triggerEvent(EventType.removeItem, getChoiceForOutput(item));
  }
  _addChoice(choice, withEvents = true, userTriggered = false) {
    if (choice.id) {
      throw new TypeError("Can not re-add a choice which has already been added");
    }
    const { config } = this;
    if (!config.duplicateItemsAllowed && this._store.choices.find((c) => config.valueComparer(c.value, choice.value))) {
      return;
    }
    this._lastAddedChoiceId++;
    choice.id = this._lastAddedChoiceId;
    choice.elementId = `${this._baseId}-${this._idNames.itemChoice}-${choice.id}`;
    const { prependValue, appendValue } = config;
    if (prependValue) {
      choice.value = prependValue + choice.value;
    }
    if (appendValue) {
      choice.value += appendValue.toString();
    }
    if ((prependValue || appendValue) && choice.element) {
      choice.element.value = choice.value;
    }
    this._clearNotice();
    this._store.dispatch(addChoice(choice));
    if (choice.selected) {
      this._addItem(choice, withEvents, userTriggered);
    }
  }
  _addGroup(group, withEvents = true) {
    if (group.id) {
      throw new TypeError("Can not re-add a group which has already been added");
    }
    this._store.dispatch(addGroup(group));
    if (!group.choices) {
      return;
    }
    this._lastAddedGroupId++;
    group.id = this._lastAddedGroupId;
    group.choices.forEach((item) => {
      item.group = group;
      if (group.disabled) {
        item.disabled = true;
      }
      this._addChoice(item, withEvents);
    });
  }
  /**
   * A group can only be collapsed when the consumer supplies a stable key.
   * The key is scoped to this group alone, so groups sharing a label are
   * independent.
   */
  isCollapsibleGroup(group) {
    return !!group.groupKey;
  }
  isGroupCollapsed(group) {
    const { groupKey } = group;
    if (!groupKey) {
      return false;
    }
    if (this._isSearching) {
      return false;
    }
    return !!this._collapsedGroupKeys[groupKey];
  }
  /**
   * Toggle the collapsed state of a group by its groupKey. Returns true when
   * the group folded, false when it unfolded, and null when the key does not
   * belong to a collapsible group.
   */
  toggleGroup(groupKey) {
    const group = this._store.groups.find((entry) => entry.groupKey === groupKey);
    if (!group || !this.isCollapsibleGroup(group) || group.disabled) {
      return null;
    }
    const collapsed = !this._collapsedGroupKeys[groupKey];
    this._collapsedGroupKeys[groupKey] = collapsed;
    this._renderChoices();
    return collapsed;
  }
  _getGroupElement(group) {
    const groupEl = group.groupEl || this._templates.choiceGroup(this.config, group);
    group.groupEl = groupEl;
    const heading = groupEl.querySelector("[data-group-toggle]");
    if (heading) {
      group.groupHeadingEl = heading;
      if (this.isCollapsibleGroup(group)) {
        const collapsed = this.isGroupCollapsed(group);
        heading.setAttribute("aria-expanded", collapsed ? "false" : "true");
        getClassNames(this.config.classNames.collapsedState).forEach((className) => {
          groupEl.classList.toggle(className, collapsed);
        });
        groupEl.dataset.collapsed = collapsed ? "true" : "false";
      }
    }
    return groupEl;
  }
  _getHighlightedChoiceId() {
    const highlighted = this.dropdown.element.querySelector(
      getClassNamesSelector(this.config.classNames.highlightedState)
    );
    const id = parseDataSetId(highlighted);
    return typeof id === "number" ? id : null;
  }
  /**
   * The single source of truth for keyboard navigation, Enter and
   * aria-activedescendant: every visible, selectable choice element in
   * document order. Collapsed groups and disabled choices are never part of
   * this set.
   */
  _getSelectableChoiceElements() {
    const elements = Array.from(
      this.dropdown.element.querySelectorAll(selectableChoiceIdentifier)
    );
    return elements.filter((element) => !element.closest('[data-group][data-collapsed="true"]'));
  }
  /**
   * Re-anchor the highlight after the visible set changed. If the previously
   * highlighted choice is still visible it stays highlighted. Otherwise the
   * first still-visible choice that came after it is selected, falling back
   * to the last one before it; with nothing visible the active descendant is
   * cleared.
   */
  _restoreHighlightAfterRender(previousId, previousChoices = [], fallbackEl = null) {
    const choices2 = this._getSelectableChoiceElements();
    if (!choices2.length) {
      this._clearHighlight();
      return;
    }
    if (previousId !== null) {
      const previousIndex = choices2.findIndex((element) => parseDataSetId(element) === previousId);
      if (previousIndex !== -1) {
        this._highlightChoiceByIndex(previousIndex);
        return;
      }
      const oldPosition2 = previousChoices.findIndex((element) => parseDataSetId(element) === previousId);
      if (oldPosition2 !== -1) {
        const nextId = this._findVisibleNeighbourId(previousChoices, previousId, choices2, 1);
        if (nextId !== null) {
          this._highlightChoiceByIndex(choices2.findIndex((element) => parseDataSetId(element) === nextId));
          return;
        }
        const previousVisibleId = this._findVisibleNeighbourId(previousChoices, previousId, choices2, -1);
        if (previousVisibleId !== null) {
          this._highlightChoiceByIndex(
            choices2.findIndex((element) => parseDataSetId(element) === previousVisibleId)
          );
          return;
        }
      }
    }
    if (fallbackEl && choices2.includes(fallbackEl)) {
      this._highlightChoice(fallbackEl);
      return;
    }
    const oldPosition = this._highlightPosition >= 0 ? this._highlightPosition : 0;
    this._highlightChoiceByIndex(Math.min(oldPosition, choices2.length - 1));
  }
  _findVisibleNeighbourId(previousChoices, previousId, visibleChoices, direction) {
    const startIndex = previousChoices.findIndex((element) => parseDataSetId(element) === previousId);
    if (startIndex === -1) {
      return null;
    }
    for (let i = startIndex + direction; i >= 0 && i < previousChoices.length; i += direction) {
      const id = parseDataSetId(previousChoices[i]);
      if (id !== void 0 && visibleChoices.some((element) => parseDataSetId(element) === id)) {
        return id;
      }
    }
    return null;
  }
  _highlightChoiceByIndex(index) {
    const choices2 = this._getSelectableChoiceElements();
    if (!choices2.length) {
      this._clearHighlight();
      return;
    }
    const safeIndex = Math.max(0, Math.min(index, choices2.length - 1));
    this._highlightChoice(choices2[safeIndex]);
  }
  _clearHighlight() {
    this._removeHighlightedChoices();
    this._highlightPosition = 0;
    this.input.removeActiveDescendant();
    this.containerOuter.removeActiveDescendant();
  }
  _createTemplates() {
    const { callbackOnCreateTemplates } = this.config;
    let userTemplates = {};
    if (typeof callbackOnCreateTemplates === "function") {
      userTemplates = callbackOnCreateTemplates.call(this, strToEl, escapeForTemplate, getClassNames);
    }
    const templating = {};
    Object.keys(this._templates).forEach((name) => {
      if (name in userTemplates) {
        templating[name] = userTemplates[name].bind(this);
      } else {
        templating[name] = this._templates[name].bind(this);
      }
    });
    this._templates = templating;
  }
  _createElements() {
    const templating = this._templates;
    const { config, _isSelectOneElement: isSelectOneElement } = this;
    const { position, classNames } = config;
    const elementType = this._elementType;
    this.containerOuter = new Container({
      element: templating.containerOuter(
        config,
        this._direction,
        this._isSelectElement,
        isSelectOneElement,
        config.searchEnabled,
        elementType,
        config.labelId
      ),
      classNames,
      type: elementType,
      position
    });
    this.containerInner = new Container({
      element: templating.containerInner(config),
      classNames,
      type: elementType,
      position
    });
    this.input = new Input({
      element: templating.input(config, this._placeholderValue),
      classNames,
      type: elementType,
      preventPaste: !config.paste
    });
    this.choiceList = new List({
      element: templating.choiceList(config, isSelectOneElement)
    });
    this.itemList = new List({
      element: templating.itemList(config, isSelectOneElement)
    });
    this.dropdown = new Dropdown({
      element: templating.dropdown(config, elementType),
      classNames,
      type: elementType
    });
  }
  _createStructure() {
    const { containerInner, containerOuter, passedElement } = this;
    const dropdownElement = this.dropdown.element;
    passedElement.conceal();
    containerInner.wrap(passedElement.element);
    containerOuter.wrap(containerInner.element);
    containerOuter.element.appendChild(containerInner.element);
    containerOuter.element.appendChild(dropdownElement);
    containerInner.element.appendChild(this.itemList.element);
    dropdownElement.appendChild(this.choiceList.element);
    if (this._isSelectOneElement) {
      this.input.placeholder = this.config.searchPlaceholderValue || "";
      if (this.config.searchEnabled) {
        dropdownElement.insertBefore(this.input.element, dropdownElement.firstChild);
      }
    } else {
      if (!this._isSelectMultipleElement || this.config.searchEnabled) {
        containerInner.element.appendChild(this.input.element);
      }
      if (this._placeholderValue) {
        this.input.placeholder = this._placeholderValue;
      }
      this.input.setWidth();
    }
    this._highlightPosition = 0;
    this._isSearching = false;
  }
  _initStore() {
    this._store.subscribe(this._render).withTxn(() => {
      this._addPredefinedChoices(
        this._presetChoices,
        this._isSelectOneElement && !this._hasNonChoicePlaceholder,
        false
      );
    });
    if (!this._store.choices.length || this._isSelectOneElement && this._hasNonChoicePlaceholder) {
      this._render();
    }
  }
  _addPredefinedChoices(choices2, selectFirstOption = false, withEvents = true) {
    if (selectFirstOption) {
      const noSelectedChoices = choices2.findIndex((choice) => choice.selected) === -1;
      if (noSelectedChoices) {
        choices2.some((choice) => {
          if (choice.disabled || "choices" in choice) {
            return false;
          }
          choice.selected = true;
          return true;
        });
      }
    }
    choices2.forEach((item) => {
      if ("choices" in item) {
        if (this._isSelectElement) {
          this._addGroup(item, withEvents);
        }
      } else {
        this._addChoice(item, withEvents);
      }
    });
  }
  _findAndSelectChoiceByValue(value, userTriggered = false) {
    const foundChoice = this._store.choices.find((choice) => this.config.valueComparer(choice.value, value));
    if (foundChoice && !foundChoice.disabled && !foundChoice.selected) {
      this._addItem(foundChoice, true, userTriggered);
      return true;
    }
    return false;
  }
  _generatePlaceholderValue() {
    const { config } = this;
    if (!config.placeholder) {
      return null;
    }
    if (this._hasNonChoicePlaceholder) {
      return config.placeholderValue;
    }
    if (this._isSelectElement) {
      const { placeholderOption } = this.passedElement;
      return placeholderOption ? placeholderOption.text : null;
    }
    return null;
  }
  _warnChoicesInitFailed(caller) {
    if (this.config.silent) {
      return;
    }
    if (!this.initialised) {
      throw new TypeError(`${caller} called on a non-initialised instance of Choices`);
    } else if (!this.initialisedOK) {
      throw new TypeError(`${caller} called for an element which has multiple instances of Choices initialised on it`);
    }
  }
};
_Choices.version = "11.2.4";
var Choices = _Choices;
var choices_default = Choices;

// ../src/entry.js
var entry_default3 = choices_default;

    return module.exports.default || module.exports;
}));
