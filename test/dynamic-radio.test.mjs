'use strict';

import { describe, it, after } from 'node:test';
import assert from 'node:assert/strict';
import { document, hyperform, closeDOM } from '../support/dom.mjs';

/*
 * Dynamic radio group lifecycle for hyperform's wrapper.refresh().
 *
 * The DOM is the fixed happy-dom environment provided by support/dom.mjs;
 * every test drives the real hyperform() wrapper, the real
 * form/element reportValidity() and the wrapper/DOM mutation interfaces.
 */

const $ = (selector, root = document) => root.querySelector(selector);
const $$ = (selector, root = document) => Array.from(root.querySelectorAll(selector));

const ariaTokens = (element, attribute) =>
  (element.getAttribute(attribute) || '').split(/\s+/).filter(Boolean);

const warningNodes = root => $$('.hf-warning', root);

/** every id referenced by an ARIA token must resolve to a real element */
function assertNoDanglingAriaReferences() {
  const ids = new Set($$('[id]').map(element => element.id));
  const dangling = [];
  $$('[aria-describedby],[aria-errormessage]').forEach(element => {
    for (const attribute of ['aria-describedby', 'aria-errormessage']) {
      for (const token of ariaTokens(element, attribute)) {
        if (! ids.has(token)) {
          dangling.push(`${element.id || element.tagName}[${attribute}] -> ${token}`);
        }
      }
    }
  });
  assert.deepEqual(dangling, [], 'no ARIA token may point at a missing element');
}

/** count validation-related events delivered to a form (capture phase) */
function attachEventRecorder(form) {
  const counts = { invalid: 0, valid: 0, validate: 0, submit: 0 };
  for (const type of Object.keys(counts)) {
    form.addEventListener(type, () => { counts[type] += 1; }, true);
  }
  return {
    counts,
    reset() {
      for (const type of Object.keys(counts)) {
        counts[type] = 0;
      }
    },
  };
}


describe('group-lifecycle', () => {

  it('runs the static required group: one warning, correct anchor/message/ARIA, silent idempotent refresh', () => {
    document.body.innerHTML =
      '<form id="static-form">' +
      '<p id="static-help">Pick an option</p>' +
      '<input type="radio" name="choice" required id="static-a" aria-describedby="static-help">' +
      '<input type="radio" name="choice" required id="static-b">' +
      '</form>';

    const form = $('#static-form');
    const a = $('#static-a');
    const b = $('#static-b');
    const recorder = attachEventRecorder(form);
    const wrapper = hyperform(form, { revalidate: 'never' });

    assert.equal(typeof wrapper.refresh, 'function');

    assert.equal(form.reportValidity(), false);
    assert.equal(recorder.counts.invalid, 2, 'both group members receive an invalid event during form report');
    assert.equal(recorder.counts.valid, 0);

    const warnings = warningNodes(form);
    assert.equal(warnings.length, 1, 'static group shows exactly one prompt');
    const warning = warnings[0];
    assert.match(warning.id, /^hf_/, 'warning gets a library generated id');
    assert.match(warning.textContent, /please select one of these options/i, 'default radio message is rendered');
    assert.equal(warning.previousElementSibling, a, 'prompt anchors next to the first member');

    for (const member of [a, b]) {
      assert.deepEqual(ariaTokens(member, 'aria-errormessage'), [warning.id]);
    }
    /* a carries a business describedby token that must survive */
    assert.deepEqual(ariaTokens(a, 'aria-describedby'), ['static-help', warning.id]);
    assert.deepEqual(ariaTokens(b, 'aria-describedby'), [warning.id]);
    assertNoDanglingAriaReferences();

    recorder.reset();
    wrapper.refresh();
    wrapper.refresh();

    assert.deepEqual(recorder.counts, { invalid: 0, valid: 0, validate: 0, submit: 0 },
      'refresh() dispatches no validation/submission events');
    assert.equal(a.checked, false);
    assert.equal(b.checked, false, 'refresh() does not change checked state');

    assert.equal(warningNodes(form).length, 1, 'repeated refresh keeps a single prompt');
    assert.equal(warningNodes(form)[0], warning, 'the warning node is reused');
    assert.deepEqual(ariaTokens(b, 'aria-describedby'), [warning.id], 'no token accumulation');
    assert.deepEqual(ariaTokens(b, 'aria-errormessage'), [warning.id]);
    assertNoDanglingAriaReferences();

    wrapper.destroy();
    assert.equal(warningNodes(form).length, 0, 'destroy removes the wrapper prompt');
    wrapper.refresh();
    assert.equal(warningNodes(form).length, 0, 'refresh is a no-op after destroy');
  });

  it('keeps the displayed error on the survivor after deleting the first member', () => {
    document.body.innerHTML =
      '<form id="headline-form">' +
      '<input type="radio" name="choice" required id="head-a">' +
      '<input type="radio" name="choice" required id="head-b">' +
      '</form>';

    const form = $('#headline-form');
    const a = $('#head-a');
    const b = $('#head-b');
    const wrapper = hyperform(form, { revalidate: 'never' });
    /* a custom message stored through the existing message entry point */
    hyperform.setMessage(a, 'valueMissing', '请至少选择一个选项');

    assert.equal(form.reportValidity(), false);
    const before = warningNodes(form);
    assert.equal(before.length, 1);
    const warning = before[0];
    assert.equal(warning.textContent, '请至少选择一个选项');

    const recorder = attachEventRecorder(form);
    a.remove();
    wrapper.refresh();

    const after = warningNodes(form);
    assert.equal(after.length, 1, 'error remains exactly once on the surviving group');
    const migrated = after[0];
    assert.equal(migrated, warning, 'the same prompt node is migrated');
    assert.equal(migrated.id, warning.id, 'the generated id stays stable');
    assert.equal(migrated.previousElementSibling, b, 'prompt anchors next to the survivor b');
    assert.equal(migrated.textContent, '请至少选择一个选项', 'the existing message survives migration');

    assert.deepEqual(ariaTokens(b, 'aria-describedby'), [warning.id]);
    assert.deepEqual(ariaTokens(b, 'aria-errormessage'), [warning.id]);
    /* the deleted member no longer carries the library token */
    assert.equal(a.getAttribute('aria-describedby'), null);
    assert.equal(a.getAttribute('aria-errormessage'), null);
    assertNoDanglingAriaReferences();

    assert.deepEqual(recorder.counts, { invalid: 0, valid: 0, validate: 0, submit: 0 });

    wrapper.refresh();
    wrapper.refresh();
    assert.equal(warningNodes(form).length, 1);
    assert.equal(warningNodes(form)[0].id, warning.id);
    assert.equal(ariaTokens(b, 'aria-errormessage').filter(token => token === warning.id).length, 1);

    wrapper.destroy();
  });

  it('anchors on a newly inserted first member and adds it to the ARIA group', () => {
    document.body.innerHTML =
      '<form id="insert-form">' +
      '<input type="radio" name="choice" required id="ins-a">' +
      '<input type="radio" name="choice" required id="ins-b">' +
      '</form>';

    const form = $('#insert-form');
    const a = $('#ins-a');
    const b = $('#ins-b');
    const wrapper = hyperform(form, { revalidate: 'never' });
    form.reportValidity();
    const warning = warningNodes(form)[0];
    assert.equal(warning.previousElementSibling, a);

    const newcomer = document.createElement('input');
    newcomer.type = 'radio';
    newcomer.name = 'choice';
    newcomer.required = true;
    newcomer.id = 'ins-z';
    form.insertBefore(newcomer, a);

    const recorder = attachEventRecorder(form);
    wrapper.refresh();

    assert.equal(warningNodes(form).length, 1);
    assert.equal(warningNodes(form)[0], warning, 'lineage warning is reused');
    assert.equal(warning.previousElementSibling, newcomer, 'new first member becomes the anchor');
    for (const member of [newcomer, a, b]) {
      assert.ok(ariaTokens(member, 'aria-describedby').includes(warning.id));
      assert.ok(ariaTokens(member, 'aria-errormessage').includes(warning.id));
    }
    assert.equal(newcomer.checked, false);
    assert.deepEqual(recorder.counts, { invalid: 0, valid: 0, validate: 0, submit: 0 });
    assertNoDanglingAriaReferences();

    wrapper.destroy();
  });

  it('never uses disabled members as anchors and clears a group with no verifiable member', () => {
    document.body.innerHTML =
      '<form id="disabled-form">' +
      '<input type="radio" name="g" required id="dis-q1">' +
      '<input type="radio" name="g" required id="dis-q2">' +
      '</form>';

    const form = $('#disabled-form');
    const q1 = $('#dis-q1');
    const q2 = $('#dis-q2');
    const wrapper = hyperform(form, { revalidate: 'never' });
    form.reportValidity();
    const warning = warningNodes(form)[0];
    assert.equal(warning.previousElementSibling, q1);

    /* insert a disabled radio ahead of everything */
    const disabledFront = document.createElement('input');
    disabledFront.type = 'radio';
    disabledFront.name = 'g';
    disabledFront.disabled = true;
    disabledFront.id = 'dis-front';
    form.insertBefore(disabledFront, q1);
    wrapper.refresh();

    assert.equal(warningNodes(form).length, 1);
    assert.equal(warning.previousElementSibling, q1, 'disabled front member is skipped as anchor');
    assert.notEqual(warning.previousElementSibling, disabledFront);

    /* disabling the current anchor moves the prompt to the next candidate */
    q1.disabled = true;
    wrapper.refresh();
    assert.equal(warningNodes(form).length, 1);
    assert.equal(warning.previousElementSibling, q2, 'anchor moves to the first enabled member');
    assert.ok(ariaTokens(disabledFront, 'aria-errormessage').includes(warning.id),
      'all group members stay associated, disabled ones included');

    /* now every member is barred from constraint validation */
    q2.disabled = true;
    wrapper.refresh();
    assert.equal(warningNodes(form).length, 0, 'group with no verifiable member clears its prompt');
    for (const member of [disabledFront, q1, q2]) {
      assert.equal(member.getAttribute('aria-errormessage'), null);
      assert.equal(member.getAttribute('aria-describedby'), null);
    }
    assertNoDanglingAriaReferences();

    wrapper.destroy();
  });

  it('inherits shown state across a split into two groups and collapses back on merge', () => {
    document.body.innerHTML =
      '<form id="split-form">' +
      '<input type="radio" name="choice" required id="split-a">' +
      '<input type="radio" name="choice" required id="split-b">' +
      '<input type="radio" name="choice" required id="split-c">' +
      '</form>';

    const form = $('#split-form');
    const a = $('#split-a');
    const b = $('#split-b');
    const c = $('#split-c');
    const wrapper = hyperform(form, { revalidate: 'never' });
    assert.equal(form.reportValidity(), false);
    const original = warningNodes(form)[0];
    const originalId = original.id;

    /* split c into its own still-required group */
    c.setAttribute('name', 'choice-two');
    wrapper.refresh();
    let warnings = warningNodes(form);
    assert.equal(warnings.length, 2, 'each split part that keeps old members keeps a prompt');

    const [first, second] = warnings;
    assert.equal(first.previousElementSibling, a, 'first part anchors at a');
    assert.equal(second.previousElementSibling, c, 'split part anchors at its old member c');
    assert.match(first.textContent, /please select one of these options/i);
    assert.match(second.textContent, /please select one of these options/i);
    assert.notEqual(first.id, second.id, 'the split part gets its own warning id');

    assert.deepEqual(ariaTokens(a, 'aria-errormessage'), [originalId]);
    assert.deepEqual(ariaTokens(b, 'aria-errormessage'), [originalId]);
    assert.deepEqual(ariaTokens(c, 'aria-errormessage'), [second.id]);
    assert.ok(! ariaTokens(c, 'aria-errormessage').includes(originalId));
    const splitId = second.id;
    assertNoDanglingAriaReferences();

    /* merge the two parts back into one group */
    c.setAttribute('name', 'choice');
    wrapper.refresh();
    wrapper.refresh();
    warnings = warningNodes(form);
    assert.equal(warnings.length, 1, 'merged group has exactly one prompt');
    assert.equal(warnings[0].id, originalId, 'the original lineage warning is reused');
    assert.equal(document.getElementById(splitId), null, 'surplus split warning node is removed');
    for (const member of [a, b, c]) {
      assert.deepEqual(ariaTokens(member, 'aria-describedby'), [originalId]);
      assert.deepEqual(ariaTokens(member, 'aria-errormessage'), [originalId]);
    }
    assertNoDanglingAriaReferences();

    wrapper.destroy();
  });

  it('follows renamed members and form-attribute external members, and migrates across forms under a global wrapper', () => {
    /* rename + external member associated through form="" */
    document.body.innerHTML =
      '<form id="rename-form">' +
      '<input type="radio" name="choice" required id="rn-a">' +
      '<input type="radio" name="choice" required id="rn-b">' +
      '</form>' +
      '<div id="rn-outside">' +
      '<input type="radio" name="choice" required id="rn-x" form="rename-form">' +
      '</div>';

    const form = $('#rename-form');
    const a = $('#rn-a');
    const b = $('#rn-b');
    const x = $('#rn-x');
    const wrapper = hyperform(form, { revalidate: 'never' });
    assert.equal(form.reportValidity(), false);
    const warning = warningNodes(form)[0];
    assert.ok(form.elements.namedItem('rn-x') || Array.from(form.elements).includes(x),
      'form-attribute external member belongs to the form');
    assert.ok(ariaTokens(x, 'aria-errormessage').includes(warning.id),
      'external member receives the group ARIA token');

    for (const member of [a, b, x]) {
      member.setAttribute('name', 'pick');
    }
    wrapper.refresh();
    let warnings = warningNodes(form);
    assert.equal(warnings.length, 1, 'renamed group keeps one prompt');
    assert.equal(warnings[0].id, warning.id, 'warning id survives rename');
    assert.equal(warnings[0].previousElementSibling, a, 'anchor stays the first member');
    for (const member of [a, b, x]) {
      assert.deepEqual(ariaTokens(member, 'aria-errormessage'), [warning.id]);
    }
    assertNoDanglingAriaReferences();
    wrapper.destroy();

    /* moving a whole group from one form to another is tracked by the
     * current form ownership when one wrapper manages a container that
     * holds both forms */
    document.body.innerHTML =
      '<div id="move-scope">' +
      '<form id="global-f1">' +
      '<input type="radio" name="g" required id="gf-a">' +
      '<input type="radio" name="g" required id="gf-b">' +
      '</form>' +
      '<form id="global-f2"></form>' +
      '</div>';

    const scope = $('#move-scope');
    const f1 = $('#global-f1');
    const f2 = $('#global-f2');
    const ga = $('#gf-a');
    const gb = $('#gf-b');
    const scopeWrapper = hyperform(scope, { revalidate: 'never' });
    assert.equal(typeof scopeWrapper.refresh, 'function');
    assert.equal(f1.reportValidity(), false);
    const globalWarning = warningNodes(f1)[0];
    assert.ok(globalWarning, 'container wrapper renders the group through the concrete form');
    assert.equal(globalWarning.previousElementSibling, ga);

    f2.appendChild(ga);
    f2.appendChild(gb);
    scopeWrapper.refresh();

    const moved = warningNodes(document);
    assert.equal(moved.length, 1);
    assert.equal(moved[0], globalWarning, 'lineage warning follows the group');
    assert.equal(globalWarning.parentNode, f2, 'prompt node moves into the new form');
    assert.equal(f2.querySelector('.hf-warning'), globalWarning, 'new form owns the prompt');
    assert.equal(globalWarning.previousElementSibling, ga, 'anchor is the moved first member');
    assert.equal(warningNodes(f1).length, 0, 'old form has no prompt left');
    for (const member of [ga, gb]) {
      assert.deepEqual(ariaTokens(member, 'aria-errormessage'), [globalWarning.id]);
    }
    assertNoDanglingAriaReferences();

    scopeWrapper.destroy();
    assert.equal(document.querySelectorAll('.hf-warning').length, 0);
  });

  it('never shows an error for a group that was never reported, but reports it on demand', () => {
    document.body.innerHTML =
      '<form id="fresh-form">' +
      '<input type="radio" name="shown" required id="fr-s1">' +
      '<input type="radio" name="shown" required id="fr-s2">' +
      '<input type="radio" name="fresh" required id="fr-f1">' +
      '<input type="radio" name="fresh" required id="fr-f2">' +
      '</form>';

    const form = $('#fresh-form');
    const s1 = $('#fr-s1');
    const f1 = $('#fr-f1');
    const f2 = $('#fr-f2');
    const wrapper = hyperform(form, { revalidate: 'never' });

    /* manual report on one member only reports its own group */
    assert.equal(s1.reportValidity(), false);
    assert.equal(warningNodes(form).length, 1);
    const shownWarning = warningNodes(form)[0];
    assert.ok(shownWarning.id);

    wrapper.refresh();
    assert.equal(warningNodes(form).length, 1, 'refresh does not surface the unreported group');
    assert.equal(f1.getAttribute('aria-errormessage'), null);
    assert.equal(f2.getAttribute('aria-errormessage'), null);
    assert.equal(f1.getAttribute('aria-describedby'), null);

    /* now the second group is reported normally */
    assert.equal(f1.reportValidity(), false);
    assert.equal(warningNodes(form).length, 2);
    wrapper.refresh();
    wrapper.refresh();
    assert.equal(warningNodes(form).length, 2, 'repeated refresh keeps both prompts');
    assertNoDanglingAriaReferences();

    wrapper.destroy();
  });

  it('clears a refreshed prompt when the group becomes valid or loses all members', () => {
    /* valid after a selection */
    document.body.innerHTML =
      '<form id="clear-valid-form">' +
      '<input type="radio" name="choice" required id="cv-a">' +
      '<input type="radio" name="choice" required id="cv-b">' +
      '</form>';
    const validForm = $('#clear-valid-form');
    const va = $('#cv-a');
    const vb = $('#cv-b');
    const validWrapper = hyperform(validForm, { revalidate: 'never' });
    validForm.reportValidity();
    assert.equal(warningNodes(validForm).length, 1);
    vb.checked = true;
    validWrapper.refresh();
    assert.equal(warningNodes(validForm).length, 0, 'valid group clears its prompt on refresh');
    assert.equal(va.getAttribute('aria-errormessage'), null);
    assert.equal(vb.getAttribute('aria-errormessage'), null);
    assert.equal(va.getAttribute('aria-describedby'), null);
    validWrapper.destroy();

    /* all members removed from the document */
    document.body.innerHTML =
      '<form id="clear-gone-form">' +
      '<input type="radio" name="choice" required id="cg-a">' +
      '<input type="radio" name="choice" required id="cg-b">' +
      '</form>';
    const goneForm = $('#clear-gone-form');
    const ga = $('#cg-a');
    const gb = $('#cg-b');
    const goneWrapper = hyperform(goneForm, { revalidate: 'never' });
    goneForm.reportValidity();
    const goneWarning = warningNodes(goneForm)[0];
    ga.remove();
    gb.remove();
    goneWrapper.refresh();
    assert.equal(warningNodes(goneForm).length, 0);
    assert.equal(document.getElementById(goneWarning.id), null);
    assertNoDanglingAriaReferences();
    goneWrapper.destroy();
  });

  it('keeps text-control validation, canceled invalid events and the showWarning Renderer convention', () => {
    /* text control path is untouched */
    document.body.innerHTML =
      '<form id="text-form">' +
      '<input type="text" name="mail" required id="tf-mail">' +
      '<input type="radio" name="r" required id="tf-r1">' +
      '</form>';
    const textForm = $('#text-form');
    const mail = $('#tf-mail');
    const textWrapper = hyperform(textForm, { revalidate: 'never' });
    assert.equal(textForm.reportValidity(), false);
    assert.equal(warningNodes(textForm).length, 2, 'one text warning plus one radio warning');
    const textWarningId = mail.getAttribute('aria-errormessage');
    assert.ok(textWarningId);
    assert.ok(document.getElementById(textWarningId), 'text ARIA target exists');
    mail.value = 'user@example.com';
    assert.equal(mail.reportValidity(), true);
    assert.equal(mail.getAttribute('aria-errormessage'), null, 'text warning clears on valid report');
    textWrapper.destroy();

    /* canceling the invalid event suppresses rendering and refresh stays silent */
    document.body.innerHTML =
      '<form id="cancel-form">' +
      '<input type="radio" name="choice" required id="cx-a">' +
      '<input type="radio" name="choice" required id="cx-b">' +
      '</form>';
    const cancelForm = $('#cancel-form');
    cancelForm.addEventListener('invalid', event => event.preventDefault(), true);
    const cancelWrapper = hyperform(cancelForm, { revalidate: 'never' });
    assert.equal(cancelForm.reportValidity(), false);
    assert.equal(warningNodes(cancelForm).length, 0);
    cancelWrapper.refresh();
    assert.equal(warningNodes(cancelForm).length, 0, 'no presented lineage means refresh shows nothing');
    cancelWrapper.destroy();

    /* custom showWarning still receives the original call convention */
    document.body.innerHTML =
      '<form id="renderer-form">' +
      '<input type="radio" name="choice" required id="rw-a">' +
      '<input type="radio" name="choice" required id="rw-b">' +
      '</form>';
    const rendererForm = $('#renderer-form');
    const rwA = $('#rw-a');
    const calls = [];
    hyperform.setRenderer('showWarning', (element, wholeFormValidated) => {
      calls.push([element.id, wholeFormValidated]);
    });
    try {
      const rendererWrapper = hyperform(rendererForm, { revalidate: 'never' });
      rendererForm.reportValidity();
      assert.equal(calls.length, 2, 'showWarning is invoked per validated member');
      assert.deepEqual(calls[0], ['rw-a', true], 'form-wide flag and first member are passed');
      assert.deepEqual(calls[1], ['rw-b', true]);
      rendererWrapper.destroy();
    } finally {
      hyperform.setRenderer('showWarning'); // restore the default delegate
    }
  });

  it('routes refresh content through the configured attach/setMessage/detach Renderer entries', () => {
    document.body.innerHTML =
      '<form id="custom-renderer-form">' +
      '<input type="radio" name="choice" required id="cr-a">' +
      '<input type="radio" name="choice" required id="cr-b">' +
      '</form>';
    const form = $('#custom-renderer-form');
    const b = $('#cr-b');
    const calls = { attach: 0, setMessage: 0, detach: 0, lastAnchor: null, lastMessage: null };

    hyperform.setRenderer('attachWarning', (warning, element) => {
      calls.attach += 1;
      calls.lastAnchor = element;
      if (warning.parentNode) {
        warning.parentNode.removeChild(warning);
      }
      element.parentNode.insertBefore(warning, element.nextSibling);
    });
    hyperform.setRenderer('setMessage', (warning, message) => {
      calls.setMessage += 1;
      calls.lastMessage = message;
      warning.textContent = `CUSTOM::${message}`;
    });
    hyperform.setRenderer('detachWarning', warning => {
      calls.detach += 1;
      if (warning.parentNode) {
        warning.parentNode.removeChild(warning);
      }
    });

    const wrapper = hyperform(form, { revalidate: 'never' });
    try {
      form.reportValidity();
      assert.equal(calls.attach, 1);
      assert.equal(calls.setMessage, 1);
      const warning = warningNodes(form)[0];
      assert.equal(warning.textContent, 'CUSTOM::Please select one of these options.');

      $('#cr-a').remove();
      wrapper.refresh();

      assert.equal(calls.attach, 2, 'refresh uses the custom attachWarning entry');
      assert.equal(calls.lastAnchor, b, 'custom attach receives the new anchor');
      assert.equal(calls.setMessage, 2, 'refresh updates content through setMessage');
      assert.match(calls.lastMessage, /please select one of these options/i);
      assert.equal(warningNodes(form).length, 1);
      assert.equal(warning.textContent, 'CUSTOM::Please select one of these options.');
      assert.equal(warning.previousElementSibling, b);

      b.checked = true;
      wrapper.refresh();
      assert.equal(calls.detach, 1, 'clearing uses the custom detachWarning entry');
      assert.equal(warningNodes(form).length, 0);
    } finally {
      hyperform.setRenderer('attachWarning');
      hyperform.setRenderer('setMessage');
      hyperform.setRenderer('detachWarning');
      wrapper.destroy();
    }
  });
});


describe('aria-ownership', () => {

  it('preserves business tokens and page-appended tokens while migrating the library id', () => {
    document.body.innerHTML =
      '<form id="aria-form">' +
      '<p id="biz-desc">Business description</p>' +
      '<p id="biz-err">Business error text</p>' +
      '<p id="biz-desc-two">Second business description</p>' +
      '<p id="page-note">Page appended note</p>' +
      '<p id="page-err">Page appended error token target</p>' +
      '<input type="radio" name="choice" required id="ar-a" ' +
      'aria-describedby="biz-desc" aria-errormessage="biz-err">' +
      '<input type="radio" name="choice" required id="ar-b" ' +
      'aria-describedby="biz-desc-two">' +
      '</form>';

    const form = $('#aria-form');
    const a = $('#ar-a');
    const b = $('#ar-b');
    const wrapper = hyperform(form, { revalidate: 'never' });
    form.reportValidity();
    const warning = warningNodes(form)[0];
    const id = warning.id;

    assert.deepEqual(ariaTokens(a, 'aria-describedby'), ['biz-desc', id]);
    assert.deepEqual(ariaTokens(a, 'aria-errormessage'), ['biz-err', id]);
    assert.deepEqual(ariaTokens(b, 'aria-describedby'), ['biz-desc-two', id]);
    assert.deepEqual(ariaTokens(b, 'aria-errormessage'), [id]);

    /* the page adds its own tokens after reporting */
    a.setAttribute('aria-describedby', [...ariaTokens(a, 'aria-describedby'), 'page-note'].join(' '));
    b.setAttribute('aria-errormessage', [...ariaTokens(b, 'aria-errormessage'), 'page-err'].join(' '));

    /* remove the second member and reconcile */
    b.remove();
    wrapper.refresh();

    const aDesc = ariaTokens(a, 'aria-describedby');
    const aErr = ariaTokens(a, 'aria-errormessage');
    assert.equal(aDesc.length, 3);
    assert.ok(aDesc.includes('biz-desc'));
    assert.ok(aDesc.includes('page-note'));
    assert.equal(aDesc.filter(token => token === id).length, 1, 'library token appears once');
    assert.deepEqual(aErr, ['biz-err', id]);

    /* the departed member keeps its business/page tokens; only our id is gone */
    assert.deepEqual(ariaTokens(b, 'aria-describedby'), ['biz-desc-two']);
    assert.deepEqual(ariaTokens(b, 'aria-errormessage'), ['page-err']);

    assert.equal(warningNodes(form).length, 1);
    assert.equal(warning.previousElementSibling, a);
    assertNoDanglingAriaReferences();

    /* resolving the error removes only the library tokens */
    a.checked = true;
    wrapper.refresh();
    assert.equal(warningNodes(form).length, 0);
    assert.deepEqual(ariaTokens(a, 'aria-describedby'), ['biz-desc', 'page-note']);
    assert.deepEqual(ariaTokens(a, 'aria-errormessage'), ['biz-err']);
    assert.ok(document.getElementById('biz-desc'));
    assert.ok(document.getElementById('biz-err'));
    assert.ok(document.getElementById('page-note'));

    wrapper.destroy();
  });

  it('migrates ARIA references through successive anchor removals without duplicates', () => {
    document.body.innerHTML =
      '<form id="aria-migrate-form">' +
      '<input type="radio" name="choice" required id="am-1">' +
      '<input type="radio" name="choice" required id="am-2">' +
      '<input type="radio" name="choice" required id="am-3">' +
      '</form>';

    const form = $('#aria-migrate-form');
    const m1 = $('#am-1');
    const m2 = $('#am-2');
    const m3 = $('#am-3');
    const wrapper = hyperform(form, { revalidate: 'never' });
    form.reportValidity();
    const warning = warningNodes(form)[0];
    const id = warning.id;

    m1.remove();
    wrapper.refresh();
    assert.equal(warningNodes(form).length, 1);
    assert.equal(warning.id, id);
    assert.equal(warning.previousElementSibling, m2);
    assert.deepEqual(ariaTokens(m2, 'aria-describedby'), [id]);
    assert.deepEqual(ariaTokens(m2, 'aria-errormessage'), [id]);
    assert.deepEqual(ariaTokens(m3, 'aria-describedby'), [id]);
    assert.equal(m1.getAttribute('aria-errormessage'), null);

    m2.remove();
    wrapper.refresh();
    wrapper.refresh();
    assert.equal(warningNodes(form).length, 1);
    assert.equal(warning.id, id, 'same warning id throughout');
    assert.equal(warning.previousElementSibling, m3);
    assert.deepEqual(ariaTokens(m3, 'aria-describedby'), [id]);
    assert.deepEqual(ariaTokens(m3, 'aria-errormessage'), [id]);
    assert.equal(ariaTokens(m3, 'aria-describedby').filter(t => t === id).length, 1);
    assert.equal(m2.getAttribute('aria-describedby'), null);
    assert.equal(m2.getAttribute('aria-errormessage'), null);
    assertNoDanglingAriaReferences();

    wrapper.destroy();
    assert.equal(document.getElementById(id), null);
  });

  it('destroy removes the wrapper warning and its tokens while leaving business attributes intact', () => {
    document.body.innerHTML =
      '<form id="aria-destroy-form">' +
      '<input type="radio" name="choice" required id="ad-a" ' +
      'aria-describedby="ad-biz" aria-errormessage="ad-biz-err">' +
      '<input type="radio" name="choice" required id="ad-b" aria-describedby="ad-biz2">' +
      '<p id="ad-biz">business description</p>' +
      '<p id="ad-biz-err">business error</p>' +
      '<p id="ad-biz2">other description</p>' +
      '</form>';

    const form = $('#aria-destroy-form');
    const a = $('#ad-a');
    const b = $('#ad-b');
    const wrapper = hyperform(form, { revalidate: 'never' });
    form.reportValidity();
    const warning = warningNodes(form)[0];
    const id = warning.id;
    assert.ok(id);

    wrapper.destroy();

    assert.equal(warningNodes(form).length, 0);
    assert.equal(document.getElementById(id), null, 'warning node is removed');
    assert.deepEqual(ariaTokens(a, 'aria-describedby'), ['ad-biz']);
    assert.deepEqual(ariaTokens(a, 'aria-errormessage'), ['ad-biz-err']);
    assert.deepEqual(ariaTokens(b, 'aria-describedby'), ['ad-biz2']);
    assert.equal(b.getAttribute('aria-errormessage'), null);
    assert.ok(document.getElementById('ad-biz'));
    assert.ok(document.getElementById('ad-biz-err'));
    assert.ok(document.getElementById('ad-biz2'));

    wrapper.refresh();
    assert.equal(warningNodes(form).length, 0, 'refresh stays inert after destroy');
  });
});


describe('wrapper-isolation', () => {

  it('keeps two same-named groups on two forms and two interleaved wrappers independent', () => {
    document.body.innerHTML =
      '<form id="iso-fA">' +
      '<input type="radio" name="choice" required id="iso-A1">' +
      '<input type="radio" name="choice" required id="iso-A2">' +
      '</form>' +
      '<form id="iso-fB">' +
      '<input type="radio" name="choice" required id="iso-B1">' +
      '<input type="radio" name="choice" required id="iso-B2">' +
      '</form>';

    const fA = $('#iso-fA');
    const fB = $('#iso-fB');
    const A1 = $('#iso-A1');
    const A2 = $('#iso-A2');
    const B1 = $('#iso-B1');
    const B2 = $('#iso-B2');

    const wrapperA = hyperform(fA, { revalidate: 'never' });
    const wrapperB = hyperform(fB, { revalidate: 'never' });
    const recA = attachEventRecorder(fA);
    const recB = attachEventRecorder(fB);

    /* interleave the reports */
    assert.equal(fA.reportValidity(), false);
    assert.equal(fB.reportValidity(), false);

    assert.equal(document.querySelectorAll('.hf-warning').length, 2);
    const wA = warningNodes(fA)[0];
    const wB = warningNodes(fB)[0];
    assert.notEqual(wA.id, wB.id);
    assert.match(wA.textContent, /please select one/i);
    assert.match(wB.textContent, /please select one/i);

    assert.deepEqual(ariaTokens(A1, 'aria-errormessage'), [wA.id]);
    assert.deepEqual(ariaTokens(A2, 'aria-errormessage'), [wA.id]);
    assert.deepEqual(ariaTokens(B1, 'aria-errormessage'), [wB.id]);
    assert.deepEqual(ariaTokens(B2, 'aria-errormessage'), [wB.id]);
    assert.ok(! ariaTokens(A1, 'aria-errormessage').includes(wB.id));
    assert.ok(! ariaTokens(B1, 'aria-errormessage').includes(wA.id));

    /* mutate and refresh A only; B must be untouched */
    recA.reset();
    recB.reset();
    A1.remove();
    wrapperA.refresh();
    wrapperA.refresh();

    const wAAfter = warningNodes(fA);
    assert.equal(wAAfter.length, 1);
    assert.equal(wAAfter[0], wA, 'A lineage warning reused');
    assert.equal(wA.previousElementSibling, A2, 'A re-anchors to A2');
    assert.deepEqual(ariaTokens(A2, 'aria-errormessage'), [wA.id]);
    assert.equal(warningNodes(fB)[0], wB, 'B warning node untouched by A refresh');
    assert.deepEqual(ariaTokens(B1, 'aria-errormessage'), [wB.id], 'B references untouched');
    assert.deepEqual(recA.counts, { invalid: 0, valid: 0, validate: 0, submit: 0 });
    assert.deepEqual(recB.counts, { invalid: 0, valid: 0, validate: 0, submit: 0 });

    /* mutate and refresh B */
    B1.remove();
    wrapperB.refresh();
    assert.equal(warningNodes(fB).length, 1);
    assert.equal(warningNodes(fB)[0], wB);
    assert.equal(wB.previousElementSibling, B2);
    assert.deepEqual(ariaTokens(B2, 'aria-errormessage'), [wB.id]);
    assert.equal(warningNodes(fA)[0], wA, 'A still stable');
    assertNoDanglingAriaReferences();

    /* destroying A must not remove B's prompt or tokens */
    wrapperA.destroy();
    assert.equal(warningNodes(fA).length, 0);
    assert.equal(A2.getAttribute('aria-errormessage'), null);
    assert.equal(warningNodes(fB).length, 1);
    assert.equal(warningNodes(fB)[0], wB);
    assert.deepEqual(ariaTokens(B2, 'aria-errormessage'), [wB.id]);

    wrapperB.destroy();
    assert.equal(document.querySelectorAll('.hf-warning').length, 0);
  });

  it('cleans old references when a member crosses wrappers and never pre-shows the destination group', () => {
    document.body.innerHTML =
      '<form id="move-f1">' +
      '<input type="radio" name="choice" required id="mv-a">' +
      '<input type="radio" name="choice" required id="mv-b">' +
      '</form>' +
      '<form id="move-f2">' +
      '<input type="radio" name="choice" required id="mv-c">' +
      '<input type="radio" name="choice" id="mv-d">' +
      '</form>';

    const f1 = $('#move-f1');
    const f2 = $('#move-f2');
    const a = $('#mv-a');
    const b = $('#mv-b');
    const c = $('#mv-c');
    const d = $('#mv-d');

    const wrapper1 = hyperform(f1, { revalidate: 'never' });
    const wrapper2 = hyperform(f2, { revalidate: 'never' });

    /* only f1's group has ever been reported */
    assert.equal(f1.reportValidity(), false);
    const w1 = warningNodes(f1)[0];
    const id1 = w1.id;
    assert.deepEqual(ariaTokens(a, 'aria-errormessage'), [id1]);
    assert.deepEqual(ariaTokens(b, 'aria-errormessage'), [id1]);
    assert.equal(warningNodes(f2).length, 0);

    /* move a into the second form's same-named group */
    f2.appendChild(a);

    wrapper1.refresh();
    assert.equal(warningNodes(f1).length, 1, 'f1 still has its error on b');
    assert.equal(warningNodes(f1)[0], w1);
    assert.equal(w1.previousElementSibling, b);
    assert.deepEqual(ariaTokens(b, 'aria-errormessage'), [id1]);
    /* the moved member loses wrapper1 token entirely */
    assert.equal(a.getAttribute('aria-describedby'), null);
    assert.equal(a.getAttribute('aria-errormessage'), null);

    /* wrapper2 has no presented lineage for this group: refresh stays silent */
    wrapper2.refresh();
    assert.equal(warningNodes(f2).length, 0, 'incoming member does not make wrapper2 show early');
    for (const member of [c, d, a]) {
      assert.equal(member.getAttribute('aria-errormessage'), null);
      assert.equal(member.getAttribute('aria-describedby'), null);
    }

    /* a normal report in f2 now creates wrapper2's prompt and adopts the newcomer */
    assert.equal(f2.reportValidity(), false);
    assert.equal(warningNodes(f2).length, 1);
    const w2 = warningNodes(f2)[0];
    const id2 = w2.id;
    assert.notEqual(id1, id2);
    assert.equal(w2.previousElementSibling, c);
    for (const member of [c, d, a]) {
      assert.deepEqual(ariaTokens(member, 'aria-errormessage'), [id2]);
      assert.ok(! ariaTokens(member, 'aria-errormessage').includes(id1));
    }
    assert.equal(warningNodes(f1)[0], w1, 'wrapper1 prompt unaffected');

    /* repeated refreshes on both wrappers remain stable */
    wrapper1.refresh();
    wrapper2.refresh();
    wrapper2.refresh();
    assert.equal(document.querySelectorAll('.hf-warning').length, 2);
    assert.deepEqual(ariaTokens(a, 'aria-errormessage'), [id2]);
    assert.deepEqual(ariaTokens(b, 'aria-errormessage'), [id1]);
    assertNoDanglingAriaReferences();

    /* destroy wrapper1: wrapper2 references on the moved member survive */
    wrapper1.destroy();
    assert.equal(warningNodes(f1).length, 0);
    assert.deepEqual(ariaTokens(a, 'aria-errormessage'), [id2],
      'destroying one wrapper never removes another wrapper token');
    assert.equal(warningNodes(f2).length, 1);

    wrapper2.destroy();
    assert.equal(document.querySelectorAll('.hf-warning').length, 0);
    assert.equal(document.getElementById(id1), null);
    assert.equal(document.getElementById(id2), null);
  });
});


after(async () => {
  await closeDOM();
});
