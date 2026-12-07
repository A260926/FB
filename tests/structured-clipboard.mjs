import Tagify from '../src/tagify.js';

const MIME = 'application/x-tagify-fragment+json';
const made = [];

function baseOptions(extra) {
  return Object.assign({ mode: 'mix', pattern: /@/, structuredClipboard: true, dropdown: { enabled: 99 } }, extra || {});
}

function make(extra) {
  const el = document.createElement('textarea');
  document.body.appendChild(el);
  const instance = new Tagify(el, baseOptions(extra));
  made.push({ instance, el });
  return instance;
}

function selectBetween(startNode, startOffset, endNode, endOffset) {
  const range = document.createRange();
  range.setStart(startNode, startOffset);
  range.setEnd(endNode, endOffset);
  const selection = window.getSelection();
  selection.removeAllRanges();
  selection.addRange(range);
  return range;
}

function selectNode(node) {
  const range = document.createRange();
  range.selectNode(node);
  const selection = window.getSelection();
  selection.removeAllRanges();
  selection.addRange(range);
  return range;
}

function caretAt(node, offset) {
  return selectBetween(node, offset, node, offset);
}

function fire(target, type, clipboardData) {
  const event = new ClipboardEvent(type, { bubbles: true, cancelable: true, clipboardData });
  target.dispatchEvent(event);
  return event;
}

function copyFrom(tagify, clipboard) {
  return fire(tagify.DOM.input, 'copy', clipboard || new DataTransfer());
}

function cutFrom(tagify, clipboard) {
  return fire(tagify.DOM.input, 'cut', clipboard || new DataTransfer());
}

function pasteInto(tagify, clipboard) {
  return fire(tagify.DOM.input, 'paste', clipboard);
}

function fragmentOf(clipboard) {
  return JSON.parse(clipboard.getData(MIME));
}

function tagValues(tagify) {
  return tagify.getTagElms().map(node => tagify.__getTagData ? tagify.__getTagData(node) : node.__tagifyTagData.value);
}

function internalKeys(data) {
  return Object.keys(data).filter(key => key.slice(0, 2) === '__');
}

function tagTextNode(tagElm) {
  return tagElm.querySelector('.tagify__tag-text').firstChild;
}

// ---- plain text within a single text node ---------------------------------
{
  const from = make();
  from.loadOriginalValues('Hello world');
  const text = from.DOM.input.firstChild;
  const before = from.DOM.input.textContent;
  selectBetween(text, 2, text, 8);
  const clipboard = new DataTransfer();
  const event = copyFrom(from, clipboard);

  TaskCheck.equal(event.defaultPrevented, true, 'copy is handled');
  TaskCheck.equal(clipboard.getData('text/plain'), 'llo wo', 'plain text copy');
  const fragment = fragmentOf(clipboard);
  TaskCheck.equal(fragment.version, 1, 'fragment version');
  TaskCheck.equal(fragment.parts, [{ type: 'text', text: 'llo wo' }], 'fragment text parts');
  TaskCheck.equal(from.DOM.input.textContent, before, 'copy leaves content untouched');
}

// ---- partial selection crossing text and a tag ------------------------------
{
  const from = make();
  from.loadOriginalValues('Hello [[{"value":"A","label":"Alice"}]] world!');
  const firstText = from.DOM.input.firstChild; // "Hello "
  const tag = from.getTagElms()[0];
  const lastText = tag.nextSibling; // " world!"
  const beforeHtml = from.DOM.input.innerHTML;

  selectBetween(firstText, 2, lastText, 3);
  const clipboard = new DataTransfer();
  copyFrom(from, clipboard);

  TaskCheck.equal(clipboard.getData('text/plain'), 'llo A wo', 'plain text uses tag display text');
  const fragment = fragmentOf(clipboard);
  TaskCheck.equal(fragment.parts.map(part => part.type), ['text', 'tag', 'text'], 'mixed fragment part order');
  TaskCheck.equal(fragment.parts[0].text, 'llo ', 'leading text fragment');
  TaskCheck.equal(fragment.parts[1].data.value, 'A', 'tag value in fragment');
  TaskCheck.equal(fragment.parts[1].data.label, 'Alice', 'tag business metadata kept');
  TaskCheck.equal(fragment.parts[1].data.label !== undefined && !('__tagId' in fragment.parts[1].data), true, 'tag identity stripped');
  TaskCheck.equal(fragment.parts[2].text, ' wo', 'trailing text fragment');
  TaskCheck.equal(from.DOM.input.innerHTML, beforeHtml, 'copy does not alter mixed content');
}

// ---- an endpoint inside a tag pulls the whole tag in ------------------------
{
  const from = make();
  from.loadOriginalValues('[[{"value":"A","label":"Alice"}]] tail');
  const tag = from.getTagElms()[0];
  const tail = tag.nextSibling;

  selectBetween(tagTextNode(tag), 0, tail, 3);
  const clipboard = new DataTransfer();
  copyFrom(from, clipboard);

  TaskCheck.equal(clipboard.getData('text/plain'), 'A ta', 'selection starting inside tag');
  const fragment = fragmentOf(clipboard);
  TaskCheck.equal(fragment.parts[0].type, 'tag', 'inner tag endpoint copies whole tag');
  TaskCheck.equal(fragment.parts[0].data.value, 'A', 'inner tag endpoint tag value');
  TaskCheck.equal(fragment.parts[1], { type: 'text', text: ' ta' }, 'text after tag kept');
}

// ---- newlines are normalized to \n ------------------------------------------
{
  const from = make();
  from.loadOriginalValues('line1');
  const input = from.DOM.input;
  const text = document.createTextNode('a\r\nb\rc');
  input.appendChild(text);
  caretAt(input.firstChild, 0);
  selectBetween(input.firstChild, 0, text, text.nodeValue.length);

  const clipboard = new DataTransfer();
  copyFrom(from, clipboard);

  TaskCheck.equal(clipboard.getData('text/plain'), 'line1\na\nb\nc', 'newlines normalized on copy');
  const fragment = fragmentOf(clipboard);
  TaskCheck.equal(fragment.parts.every(part => part.type === 'text'), true, 'newline fragment is text only');
  TaskCheck.equal(fragment.parts.map(part => part.text).join('').includes('\r'), false, 'no carriage returns in fragment');
}

// ---- duplicates + capacity together -------------------------------------------
{
  const to = make({
    whitelist: [{ value: 'A' }, { value: 'B' }, { value: 'C' }],
    enforceWhitelist: true,
    maxTags: 2,
    duplicates: false,
  });
  to.loadOriginalValues('[[{"value":"A"}]] [[{"value":"B"}]]');
  TaskCheck.equal(to.value.length, 2, 'target starts at capacity');

  const source = make({ whitelist: [{ value: 'A' }, { value: 'B' }, { value: 'C' }], enforceWhitelist: true, duplicates: true });
  source.loadOriginalValues('[[{"value":"A"}]] [[{"value":"A"}]] [[{"value":"C"}]]');
  const clipboard = new DataTransfer();
  const whole = document.createRange();
  whole.selectNodeContents(source.DOM.input);
  const selection = window.getSelection();
  selection.removeAllRanges();
  selection.addRange(whole);
  copyFrom(source, clipboard);

  const fragment = fragmentOf(clipboard);
  TaskCheck.equal(fragment.parts.filter(part => part.type === 'tag').length, 3, 'source fragment has three tags');

  // paste over the selected "A" tag in the target: capacity freed by the replaced tag
  selectNode(to.getTagElms()[0]);
  const event = pasteInto(to, clipboard);

  TaskCheck.equal(event.defaultPrevented, true, 'structured paste intercepted');
  TaskCheck.equal(to.getTagElms().length, 2, 'capacity respected after freeing selection');
  TaskCheck.equal(tagValues(to), ['A', 'B'], 'first duplicate accepted, B preserved');
  TaskCheck.equal(to.DOM.input.textContent.includes('C'), true, 'rejected tags fall back to display text');
  TaskCheck.equal(to.DOM.input.textContent.includes('[[{"value":"A"}]]'), false, 'rejected tags are not raw source nodes');
  TaskCheck.equal(to.value.length, 2, 'value matches two accepted tags');
  TaskCheck.equal(to.DOM.originalInput.value.includes('"value":"B"'), true, 'textarea keeps surviving tag');
  TaskCheck.equal(to.DOM.originalInput.value.includes('C'), true, 'textarea keeps rejected tag text');
  TaskCheck.equal(to.getMixedTagsAsString().replace(/​/g, '').trim(), '[[{"value":"A"}]] A C [[{"value":"B"}]]', 'mixed order includes fallback text');
}

// ---- replacing a selection releases capacity --------------------------------
{
  const to = make({
    whitelist: [{ value: 'A' }, { value: 'B' }, { value: 'C' }],
    enforceWhitelist: true,
    maxTags: 2,
    duplicates: false,
  });
  to.loadOriginalValues('[[{"value":"A"}]] [[{"value":"B"}]]');

  const source = make({ whitelist: [{ value: 'C' }], enforceWhitelist: true });
  source.loadOriginalValues('[[{"value":"C"}]]');
  const clipboard = new DataTransfer();
  const range = document.createRange();
  range.selectNode(source.getTagElms()[0]);
  const selection = window.getSelection();
  selection.removeAllRanges();
  selection.addRange(range);
  copyFrom(source, clipboard);

  selectNode(to.getTagElms()[0]);
  const event = pasteInto(to, clipboard);
  TaskCheck.equal(event.defaultPrevented, true, 'replacement paste handled');
  TaskCheck.equal(to.getTagElms().length, 2, 'kept target tag plus replacement');
  TaskCheck.equal(tagValues(to).includes('C'), true, 'replacement accepted after freeing capacity');
  TaskCheck.equal(tagValues(to).includes('B'), true, 'untouched target tag preserved');
}

// ---- read-only tags: cut keeps content, paste does not modify ---------------
{
  const from = make();
  from.loadOriginalValues('[[{"value":"A","readonly":true}]] body');
  const input = from.DOM.input;
  const before = input.innerHTML;

  const whole = document.createRange();
  whole.selectNodeContents(input);
  const selection = window.getSelection();
  selection.removeAllRanges();
  selection.addRange(whole);

  const clipboard = new DataTransfer();
  const cutEvent = cutFrom(from, clipboard);

  TaskCheck.equal(cutEvent.defaultPrevented, true, 'cut with readonly is intercepted');
  TaskCheck.equal(input.innerHTML, before, 'readonly tag blocks the cut');
  TaskCheck.equal(from.value.length, 1, 'readonly value preserved after cut');
  TaskCheck.equal(clipboard.getData(MIME), '', 'readonly cut writes nothing to the clipboard');
  TaskCheck.equal(clipboard.getData('text/plain'), '', 'readonly cut leaves plain text empty');

  // copy still works for the read-only tag
  const copyClipboard = new DataTransfer();
  const copyEvent = copyFrom(from, copyClipboard);
  TaskCheck.equal(copyEvent.defaultPrevented, true, 'copy with readonly is handled');
  TaskCheck.equal(fragmentOf(copyClipboard).parts.some(part => part.type === 'tag'), true, 'readonly tag copied as tag');

  // paste replacing a range which contains the readonly tag changes nothing
  const to = make();
  to.loadOriginalValues('[[{"value":"A","readonly":true}]] tail');
  const beforePaste = to.DOM.input.innerHTML;
  selectNode(to.getTagElms()[0]);

  const pasteData = new DataTransfer();
  pasteData.setData(MIME, JSON.stringify({ version: 1, parts: [{ type: 'tag', data: { value: 'B' } }] }));
  pasteData.setData('text/plain', 'B');
  const pasteEvent = pasteInto(to, pasteData);

  TaskCheck.equal(pasteEvent.defaultPrevented, true, 'readonly paste is consumed');
  TaskCheck.equal(to.DOM.input.innerHTML, beforePaste, 'readonly range prevents paste modification');
  TaskCheck.equal(to.value.length, 1, 'readonly paste leaves value intact');
}

// ---- invalid fragments fall back to plain text ------------------------------
{
  const to = make();
  to.loadOriginalValues('start');
  const input = to.DOM.input;
  caretAt(input.firstChild, input.firstChild.nodeValue.length);

  const clipboard = new DataTransfer();
  clipboard.setData(MIME, '{"version":2,"parts":[{"type":"tag","data":{"value":"X"}}]}');
  clipboard.setData('text/plain', ' fallback');
  const event = pasteInto(to, clipboard);

  TaskCheck.equal(event.defaultPrevented, true, 'fallback paste still prevents native paste');
  // the existing plain-text path resolves its "beforePaste" hook asynchronously
  await new Promise(resolve => setTimeout(resolve, 200));
  TaskCheck.equal(to.value.length, 0, 'unsupported version adds no tags');
  TaskCheck.equal(to.DOM.input.textContent.includes('fallback'), true, 'plain text fallback inserted');

  const broken = new DataTransfer();
  broken.setData(MIME, '{not json');
  broken.setData('text/plain', ' ok');
  const end = input.lastChild.nodeType === 3 ? input.lastChild : input.firstChild;
  caretAt(end, end.nodeValue.length);
  pasteInto(to, broken);
  await new Promise(resolve => setTimeout(resolve, 200));
  TaskCheck.equal(to.value.length, 0, 'broken JSON adds no tags');
  TaskCheck.equal(to.DOM.input.textContent.includes(' ok'), true, 'broken JSON falls back to text');

  const malformed = new DataTransfer();
  malformed.setData(MIME, JSON.stringify({ version: 1, parts: [{ type: 'tag' }] }));
  malformed.setData('text/plain', ' tail');
  const last = input.lastChild.nodeType === 3 ? input.lastChild : input.firstChild;
  caretAt(last, last.nodeValue.length);
  pasteInto(to, malformed);
  await new Promise(resolve => setTimeout(resolve, 200));
  TaskCheck.equal(to.value.length, 0, 'malformed parts add no tags');
  TaskCheck.equal(to.DOM.input.textContent.includes(' tail'), true, 'malformed parts fall back to text');
}

// ---- cross-instance metadata isolation -------------------------------------
{
  const source = make();
  source.loadOriginalValues('[[{"value":"A","label":"Alice","tenant":"t1"}]]');
  const sourceTag = source.getTagElms()[0];
  const sourceData = sourceTag.__tagifyTagData;
  const sourceId = sourceData.__tagId;

  selectNode(sourceTag);
  const clipboard = new DataTransfer();
  copyFrom(source, clipboard);
  const fragment = fragmentOf(clipboard);
  TaskCheck.equal(internalKeys(fragment.parts[0].data).length, 0, 'source internal state not serialized');
  TaskCheck.equal(fragment.parts[0].data.tenant, 't1', 'business metadata serialized');

  const target = make();
  caretAt(target.DOM.input, 0);
  pasteInto(target, clipboard);

  const targetData = target.getTagElms()[0].__tagifyTagData;
  TaskCheck.equal(targetData.value, 'A', 'target receives tag value');
  TaskCheck.equal(targetData.label, 'Alice', 'target receives business metadata');
  TaskCheck.equal(targetData.tenant, 't1', 'target receives extra business metadata');
  TaskCheck.equal(targetData.__tagId !== sourceId, true, 'target assigns its own identity');
  TaskCheck.equal('__originalData' in targetData, false, 'no source internal identity copied');
  TaskCheck.equal(target.getTagElms()[0] === sourceTag, false, 'no source DOM node reused');
}

// ---- target rules: transformTag / whitelist / validate -----------------------
{
  const transformed = [];
  const target = make({
    whitelist: [{ value: 'a' }, { value: 'b' }],
    enforceWhitelist: true,
    transformTag(tagData) {
      transformed.push(tagData.value);
      tagData.value = tagData.value.toLowerCase();
    },
  });
  const clipboard = new DataTransfer();
  clipboard.setData(MIME, JSON.stringify({ version: 1, parts: [
    { type: 'text', text: 'x' },
    { type: 'tag', data: { value: 'A' } },
    { type: 'text', text: '-' },
    { type: 'tag', data: { value: 'Z' } },
  ] }));
  caretAt(target.DOM.input, 0);
  pasteInto(target, clipboard);

  TaskCheck.equal(transformed, ['A', 'Z'], 'target transformTag runs for each tag part');
  TaskCheck.equal(tagValues(target), ['a'], 'whitelist applied after transform');
  TaskCheck.equal(target.DOM.input.textContent.includes('Z'), true, 'rejected tag becomes text');
  TaskCheck.equal(target.DOM.input.textContent.includes('x'), true, 'leading text inserted');
}

// ---- caret position and continued editing ----------------------------------
{
  const to = make();
  to.loadOriginalValues('lead');
  const input = to.DOM.input;
  caretAt(input.firstChild, input.firstChild.nodeValue.length);

  const clipboard = new DataTransfer();
  clipboard.setData(MIME, JSON.stringify({ version: 1, parts: [
    { type: 'tag', data: { value: 'A' } },
    { type: 'text', text: ' tail' },
  ] }));
  pasteInto(to, clipboard);

  const selection = window.getSelection();
  TaskCheck.equal(selection.rangeCount, 1, 'selection exists after paste');
  TaskCheck.equal(selection.getRangeAt(0).collapsed, true, 'caret collapsed after paste');
  TaskCheck.equal(input.contains(selection.focusNode), true, 'caret is inside the editable root');
  TaskCheck.equal(to.value.length, 1, 'inserted tag tracked in value');

  // continue with ordinary typing at the caret and delete/re-copy the interval
  const typed = document.createTextNode(' more');
  selection.getRangeAt(0).insertNode(typed);
  TaskCheck.equal(to.DOM.input.textContent.includes(' tail more'), true, 'normal typing continues after paste');

  const range = document.createRange();
  range.setStart(typed, 0);
  range.setEnd(typed, typed.nodeValue.length);
  const sel = window.getSelection();
  sel.removeAllRanges();
  sel.addRange(range);
  const again = new DataTransfer();
  copyFrom(to, again);
  TaskCheck.equal(again.getData('text/plain'), ' more', 'copy works again after paste and typing');
  TaskCheck.equal(fragmentOf(again).parts[0].type, 'text', 'subsequent copy still produces fragments');
}

// ---- <br> line breaks copy as \n -------------------------------------------
{
  const from = make();
  from.loadOriginalValues('alpha');
  const input = from.DOM.input;
  const br = document.createElement('br');
  const second = document.createTextNode('omega');
  // the trailing placeholder <br> stays last; this one is a real line break
  input.insertBefore(second, input.lastChild);
  input.insertBefore(br, second);

  selectBetween(input.firstChild, 0, second, second.nodeValue.length);
  const clipboard = new DataTransfer();
  copyFrom(from, clipboard);

  TaskCheck.equal(clipboard.getData('text/plain'), 'alpha\nomega', 'DOM line break copies as newline');
  TaskCheck.equal(fragmentOf(clipboard).parts.map(part => part.text).join(''), 'alpha\nomega', 'fragment newline normalized');
}

// ---- a successful cut writes first, then removes the same range -------------
{
  const from = make();
  from.loadOriginalValues('one [[{"value":"A"}]] two three');
  const input = from.DOM.input;
  const tag = from.getTagElms()[0];
  const before = input.innerHTML;
  const trailing = tag.nextSibling; // " two three"

  selectBetween(input.firstChild, 0, trailing, 4); // "one A two"
  const clipboard = new DataTransfer();
  const event = cutFrom(from, clipboard);

  TaskCheck.equal(event.defaultPrevented, true, 'cut is handled');
  TaskCheck.equal(clipboard.getData('text/plain'), 'one A two', 'cut plain text');
  TaskCheck.equal(fragmentOf(clipboard).parts[0].type, 'text', 'cut leading text part');
  TaskCheck.equal(fragmentOf(clipboard).parts[1].type, 'tag', 'cut tag part');
  TaskCheck.equal(input.innerHTML !== before, true, 'cut removed content');
  TaskCheck.equal(from.getTagElms().length, 0, 'cut removed the selected tag');
  TaskCheck.equal(from.value.length, 0, 'cut updated value');
  TaskCheck.equal(input.textContent.includes(' three'), true, 'cut kept the unselected remainder');

  const selection = window.getSelection();
  TaskCheck.equal(selection.rangeCount, 1, 'caret restored after cut');
  TaskCheck.equal(selection.getRangeAt(0).collapsed, true, 'caret collapsed at the cut point');
  TaskCheck.equal(input.contains(selection.anchorNode), true, 'caret inside editable root after cut');

  // ordinary typing continues at the cut caret and a later copy still works
  const typed = document.createTextNode('typed');
  selection.getRangeAt(0).insertNode(typed);
  const again = new DataTransfer();
  selectBetween(typed, 0, typed, typed.nodeValue.length);
  copyFrom(from, again);
  TaskCheck.equal(again.getData('text/plain'), 'typed', 'copy works after cut');
}

// ---- no takeover while editing a tag or composing ---------------------------
{
  const to = make();
  to.loadOriginalValues('start');
  const input = to.DOM.input;
  const before = input.innerHTML;

  const clipboard = new DataTransfer();
  clipboard.setData(MIME, JSON.stringify({ version: 1, parts: [{ type: 'tag', data: { value: 'X' } }] }));
  clipboard.setData('text/plain', 'X');
  caretAt(input.firstChild, input.firstChild.nodeValue.length);

  to.state.editing = { scope: null, input: null };
  const editingEvent = pasteInto(to, clipboard);
  TaskCheck.equal(editingEvent.defaultPrevented, true, 'editing session consumes the paste');
  TaskCheck.equal(input.innerHTML, before, 'editing session does not modify content');
  TaskCheck.equal(to.value.length, 0, 'editing session adds no tags');
  to.state.editing = false;

  to.state.composing = true;
  const composingEvent = pasteInto(to, clipboard);
  TaskCheck.equal(composingEvent.defaultPrevented, true, 'composition session consumes the paste');
  TaskCheck.equal(input.innerHTML, before, 'composition session does not modify content');
  to.state.composing = false;
}

// ---- DOM order / value / original textarea consistency ---------------------
{
  const target = make({
    whitelist: [{ value: 'A' }, { value: 'B' }],
    enforceWhitelist: true,
  });
  target.loadOriginalValues('head');
  const clipboard = new DataTransfer();
  clipboard.setData(MIME, JSON.stringify({ version: 1, parts: [
    { type: 'text', text: '> ' },
    { type: 'tag', data: { value: 'A' } },
    { type: 'text', text: ' mid ' },
    { type: 'tag', data: { value: 'B' } },
    { type: 'text', text: ' <' },
  ] }));
  const input = target.DOM.input;
  caretAt(input.firstChild, input.firstChild.nodeValue.length);
  pasteInto(target, clipboard);

  await new Promise(resolve => setTimeout(resolve, 150));
  TaskCheck.equal(target.value.map(item => item.value), ['A', 'B'], 'value follows DOM tag order');
  TaskCheck.equal(target.getTagElms().map(node => node.__tagifyTagData.value), ['A', 'B'], 'DOM tag order matches value');
  TaskCheck.equal(target.getMixedTagsAsString().replace(/[​\r\n]/g, ''), 'head> [[{"value":"A"}]] mid [[{"value":"B"}]] <', 'serialized order matches DOM');
  TaskCheck.equal(target.DOM.originalInput.value.replace(/[​\r\n]/g, ''), 'head> [[{"value":"A"}]] mid [[{"value":"B"}]] <', 'original textarea saved content matches');
  TaskCheck.equal(target.DOM.input.textContent.includes('> '), true, 'surrounding text preserved');
}

// ---- a collapsed caret replaces nothing ---------------------------------------
{
  const target = make({
    whitelist: [{ value: 'A' }, { value: 'B' }],
    enforceWhitelist: true,
    maxTags: 2,
    duplicates: false,
  });
  target.loadOriginalValues('[[{"value":"A"}]] [[{"value":"B"}]]');

  const clipboard = new DataTransfer();
  clipboard.setData(MIME, JSON.stringify({ version: 1, parts: [{ type: 'tag', data: { value: 'A' } }] }));
  clipboard.setData('text/plain', 'A');

  // caret exactly between the two existing tags: neither of them is selected
  const second = target.getTagElms()[1];
  const gap = second.previousSibling;
  caretAt(gap, gap.nodeValue.length);
  pasteInto(target, clipboard);

  TaskCheck.equal(target.getTagElms().length, 2, 'caret paste does not replace a neighbouring tag');
  TaskCheck.equal(tagValues(target), ['A', 'B'], 'caret paste keeps both existing tags');
  TaskCheck.equal(target.DOM.input.textContent.includes('A'), true, 'rejected duplicate became text');
}

// ---- option is off by default ---------------------------------------------
{
  const off = make({ structuredClipboard: false });
  off.loadOriginalValues('Hello [[{"value":"A"}]]');
  const input = off.DOM.input;
  const range = document.createRange();
  range.selectNodeContents(input);

  const clipboard = new DataTransfer();
  const event = copyFrom(off, clipboard);
  TaskCheck.equal(clipboard.getData(MIME), '', 'default-off copy writes no fragment');
  TaskCheck.equal(event.defaultPrevented, false, 'default-off copy leaves native behavior alone');
}

// ---- destroy and recreate handles one operation once ----------------------
{
  const el = document.createElement('textarea');
  document.body.appendChild(el);
  const first = new Tagify(el, baseOptions());
  first.loadOriginalValues('Hello [[{"value":"A"}]]');
  first.destroy();

  const second = new Tagify(el, baseOptions());
  second.loadOriginalValues('Hello [[{"value":"A"}]]');
  const text = second.DOM.input.firstChild;
  selectBetween(text, 0, text, text.nodeValue.length);

  let writes = 0;
  const setData = DataTransfer.prototype.setData;
  DataTransfer.prototype.setData = function (...args) {
    writes++;
    return setData.apply(this, args);
  };

  try {
    const clipboard = new DataTransfer();
    fire(second.DOM.input, 'copy', clipboard);
    const fragment = fragmentOf(clipboard);
    TaskCheck.equal(writes, 2, 'each clipboard write happens once after recreate');
    TaskCheck.equal(fragment.parts.length, 1, 'recreated instance still copies structured data');
    TaskCheck.equal(fragment.parts[0].text, 'Hello ', 'recreated copy content is correct');
  }
  finally {
    DataTransfer.prototype.setData = setData;
    second.destroy();
  }
  made.push({ instance: second, el });
}

TaskCheck.done();
