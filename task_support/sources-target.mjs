import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import { setupDOM } from './dom.mjs';

/**
 * Scenario suite for the `choiceSources` multi-source directory.
 *
 * Each scenario builds a real Choices instance against the bundled jsdom
 * environment, mutates the source registry and asserts on the merged directory,
 * native options, form data, events, search and highlight state.
 */
export default async function run({ scenario, check }) {
  const env = setupDOM();
  // jsdom has no layout engine; Container.shouldFlip needs matchMedia for
  // opening the dropdown as a browser would.
  env.window.matchMedia =
    env.window.matchMedia || (() => ({ matches: false, addListener() {}, removeListener() {} }));
  globalThis.matchMedia = env.window.matchMedia;
  const require = createRequire(import.meta.url);
  const Choices = require('../.task-build/cjs/index.js').default;

  const make = (html, config = {}) => {
    document.body.innerHTML = html;
    const select = document.querySelector('select');
    const choices = new Choices(select, { choiceSources: true, ...config });
    env.flush();

    return { select, choices };
  };

  const formData = () => new env.window.FormData(document.querySelector('form')).getAll('picked');
  const directory = (choices) => choices._store.choices.map((choice) => choice.value);
  const itemValues = (choices) => choices._store.items.map((item) => item.value);
  const optionState = (select) =>
    Array.from(select.options).map((option) => ({
      value: option.value,
      selected: option.selected,
      disabled: option.disabled,
      label: option.textContent,
    }));

  // ---------------------------------------------------------------------------
  await scenario('merge', async () => {
    const { select, choices } = make(
      '<form><select name="picked" multiple><option value="base">Base Choice</option></select></form>',
      { searchEnabled: true },
    );

    check(directory(choices).join(',') === 'base', 'the initial HTML option is the @base source');
    check(!optionState(select).some((option) => option.selected), 'no initial selection is invented');

    choices.setChoiceSource('first', [
      { value: 'shared', label: 'First label' },
      { value: 'one', label: 'One' },
    ]);
    env.flush();
    choices.setChoiceSource('second', [
      { value: 'shared', label: 'Second label' },
      { value: 'two', label: 'Two' },
    ]);
    env.flush();

    check(
      directory(choices).join(',') === 'base,shared,one,two',
      'values are ordered by first encounter across source registration order',
    );
    check(
      choices._store.choices.find((choice) => choice.value === 'shared').label === 'First label',
      'the earliest registered contribution supplies the display label',
    );
    check(
      optionState(select).filter((option) => option.value === 'shared').length === 1,
      'a merged value renders exactly one native option',
    );
    check(choices._store.searchableChoices.length === 4, 'each merged value is a search candidate');

    choices.setChoiceSource('second', [
      { value: 'shared', label: 'Second label', disabled: true },
      { value: 'two', label: 'Two' },
    ]);
    env.flush();
    check(
      choices._store.choices.find((choice) => choice.value === 'shared').disabled === false,
      'a value is selectable while any contribution is not disabled',
    );
    choices.removeChoiceSource('first');
    env.flush();
    check(
      choices._store.choices.find((choice) => choice.value === 'shared').disabled === true,
      'disabling every remaining contribution makes the value disabled',
    );

    // Validation rejects the whole batch without changing state or events.
    let events = 0;
    select.addEventListener('addItem', () => {
      events += 1;
    });
    const before = JSON.stringify(
      choices._store.choices.map((choice) => [choice.id, choice.value, choice.label, choice.disabled]),
    );
    try {
      choices.setChoiceSource('bad', [
        { value: 'dup', label: 'Dup one' },
        { value: 'dup', label: 'Dup two' },
      ]);
      check(false, 'equivalent values in one source must be rejected');
    } catch (error) {
      check(/equivalent/.test(error.message), 'the duplicate-value rejection is explicit');
    }
    try {
      choices.setChoiceSource('bad', [{ value: 'x', label: 'X', selected: true }]);
      check(false, 'records may not carry a selected flag');
    } catch (error) {
      check(/value, label, disabled/.test(error.message), 'records are restricted to value/label/disabled');
    }
    try {
      choices.setChoiceSource('', []);
      check(false, 'an empty source id is invalid');
    } catch (error) {
      check(/non-empty/.test(error.message), 'source ids must be non-empty strings');
    }
    try {
      choices.removeChoiceSource('@base');
      check(false, '@base may not be removed');
    } catch (error) {
      check(/base/.test(error.message), 'the immutable @base source rejects removal');
    }
    check(
      JSON.stringify(choices._store.choices.map((choice) => [choice.id, choice.value, choice.label, choice.disabled])) ===
        before,
      'rejected updates leave the original state untouched',
    );
    check(events === 0, 'rejected updates emit no selection events');

    choices.removeChoiceSource('second');
    env.flush();
    check(directory(choices).join(',') === 'base', 'removing a source withdraws its contribution');

    // Empty records keep the registration position while withdrawing.
    choices.setChoiceSource('first', [{ value: 'one', label: 'One' }]);
    choices.setChoiceSource('second', [{ value: 'two', label: 'Two' }]);
    env.flush();
    choices.setChoiceSource('first', []);
    env.flush();
    check(directory(choices).join(',') === 'base,two', 'empty records withdraw only that source contribution');
    choices.setChoiceSource('first', [{ value: 'one', label: 'One again' }]);
    env.flush();
    check(
      directory(choices).join(',') === 'base,one,two',
      'a refilled source keeps its original registration position',
    );
    choices.removeChoiceSource('second');
    choices.removeChoiceSource('second');
    env.flush();
    check(directory(choices).join(',') === 'base,one', 'repeated remove is a no-op');
    choices.setChoiceSource('second', [{ value: 'two', label: 'Two' }]);
    env.flush();
    check(
      directory(choices).join(',') === 'base,one,two',
      'a source removed then re-added sorts after sources registered before it',
    );

    choices.destroy();
  });

  // ---------------------------------------------------------------------------
  await scenario('orphan', async () => {
    const { select, choices } = make(
      '<form><select name="picked" multiple><option value="base" selected>Base Choice</option></select></form>',
      { removeItemButton: true },
    );

    choices.setChoiceSource('source', [
      { value: 'kept', label: 'Kept' },
      { value: 'lost', label: 'Lost label' },
    ]);
    env.flush();
    choices.setChoiceByValue('lost');
    env.flush();
    const lostId = choices._store.choices.find((choice) => choice.value === 'lost').id;
    const lostOption = choices._store.choices.find((choice) => choice.value === 'lost').element;

    check(itemValues(choices).includes('lost'), 'selecting a sourced value adds its chip');
    check(formData().join(',') === 'base,lost', 'the selected sourced value is submitted');
    check(formData().includes('lostId') === false, 'FormData uses the option value, not the internal id');

    choices.removeChoiceSource('source');
    env.flush();

    const orphan = choices._store.items.find((item) => item.value === 'lost');
    check(!!orphan && orphan.orphan === true, 'a selected value losing its last source becomes an orphan');
    check(itemValues(choices).includes('lost'), 'the orphan keeps its chip');
    check(formData().join(',') === 'base,lost', 'the orphan keeps its value in form data');
    check(
      choices._store.choices.some((choice) => choice.value === 'lost') === false,
      'the orphan is not offered as a dropdown candidate',
    );
    check(
      choices._store.searchableChoices.some((choice) => choice.value === 'lost') === false,
      'orphans are not searchable',
    );
    check(
      choices._store.activeChoices.some((choice) => choice.value === 'lost') === false,
      'orphans are not active candidates',
    );
    check(
      optionState(select).find((option) => option.value === 'lost').selected === true,
      'the orphan native option stays selected for submission',
    );
    check(
      optionState(select).find((option) => option.value === 'lost').label === 'Lost label',
      'the orphan keeps its last label',
    );

    // A returning source revives the exact identity (id and native option).
    choices.setChoiceSource('source', [{ value: 'lost', label: 'Restored label' }]);
    env.flush();
    const revived = choices._store.choices.find((choice) => choice.value === 'lost');
    check(revived.id === lostId, 'a returning source reuses the orphan choice id');
    check(revived.element === lostOption, 'a returning source reuses the orphan native option');
    check(revived.label === 'Restored label', 'the returning source restores the label');
    check(revived.disabled === false && revived.orphan === false, 'the returning source restores selectability');
    check(itemValues(choices).includes('lost'), 'the revived value keeps its single chip');
    check(formData().join(',') === 'base,lost', 'the revived value stays selected and submitted');

    // Explicit removal of an orphan releases its identity and form value.
    choices.removeChoiceSource('source');
    env.flush();
    choices.removeActiveItemsByValue('lost');
    env.flush();
    check(!itemValues(choices).includes('lost'), 'the user can explicitly remove a lost-source item');
    check(formData().join(',') === 'base', 'removing the orphan removes it from form data');
    check(
      Array.from(select.options).some((option) => option.value === 'lost') === false,
      'the orphan native option is released after explicit removal',
    );

    const before = directory(choices).join(',');
    choices.setChoiceSource('source', [{ value: 'lost', label: 'Lost again' }]);
    env.flush();
    check(before === 'base', 'no stale candidates survived the explicit orphan removal');
    check(directory(choices).join(',') === 'base,lost', 'the source can still offer the value again');

    choices.destroy();
  });

  // ---------------------------------------------------------------------------
  await scenario('interaction', async () => {
    const { select, choices } = make('<form><select name="picked" multiple></select></form>', {
      searchEnabled: true,
      removeItemButton: true,
      renderSelectedChoices: 'always',
    });
    choices.setChoiceSource('source', [
      { value: 'alpha', label: 'Alpha' },
      { value: 'beta', label: 'Beta' },
      { value: 'gamma', label: 'Gamma' },
    ]);
    env.flush();

    const events = [];
    ['addItem', 'removeItem', 'change', 'choice'].forEach((type) =>
      select.addEventListener(type, (event) => events.push([type, event.detail && event.detail.value])),
    );

    const result = choices._searchChoices('alp');
    env.flush();
    check(result === 1, 'search finds the matching sourced value');
    const highlighted = choices.choiceList.element.querySelector('.is-highlighted');
    check(highlighted !== null && highlighted.dataset.value === 'alpha', 'search highlights the matching candidate');
    check(
      choices.input.element.getAttribute('aria-activedescendant') !== null || !choices.dropdown.isActive,
      'search keeps the active descendant consistent',
    );

    // Leaving search restores every candidate again.
    choices._stopSearch();
    env.flush();
    check(
      choices.choiceList.element.querySelectorAll('[data-choice-selectable]').length === 3,
      'leaving search restores the full candidate set',
    );

    // Update labels without dropping candidate/chip identity.
    const betaChoice = choices._store.choices.find((choice) => choice.value === 'beta');
    const betaEl = choices.choiceList.element.querySelector(`[data-id="${betaChoice.id}"]`);
    check(betaEl !== null, 'each value has one dropdown candidate element');
    const chip = choices.itemList.element.querySelector(`[data-id="${betaChoice.id}"]`);
    check(!!betaChoice && chip === null, 'unselected values have no chip yet');

    // Keyboard navigation reaches candidates and selection uses the standard events.
    choices.showDropdown(true);
    env.flush();
    choices.input.focus();
    const pressKey = (keyCode) => {
      const event = new env.window.KeyboardEvent('keydown', { bubbles: true, cancelable: true });
      Object.defineProperty(event, 'keyCode', { value: keyCode });
      Object.defineProperty(event, 'key', { value: '' });
      choices._onKeyDown(event);
      env.flush();
    };
    pressKey(40); // ArrowDown
    const firstKeyboardHit = choices.choiceList.element.querySelector('.is-highlighted');
    check(firstKeyboardHit !== null, 'keyboard navigation highlights a candidate');
    check(
      choices.input.element.getAttribute('aria-activedescendant') === firstKeyboardHit.id,
      'keyboard highlight is mirrored on aria-activedescendant',
    );
    pressKey(40);
    const highlightedValue = choices.choiceList.element.querySelector('.is-highlighted').dataset.value;
    const highlightedId = choices.choiceList.element.querySelector('.is-highlighted').id;
    check(highlightedValue !== firstKeyboardHit.dataset.value, 'keyboard navigation moves to the next candidate');

    const reorderedRecords = [
      { value: highlightedValue, label: 'Updated label' },
      { value: 'alpha', label: 'Alpha two' },
      { value: 'gamma', label: 'Gamma two' },
    ].filter((record, index, all) => all.findIndex((other) => other.value === record.value) === index);
    choices.setChoiceSource('source', reorderedRecords);
    env.flush();
    check(
      choices.choiceList.element.querySelector('.is-highlighted').id === highlightedId,
      'keyboard highlight follows the same value after a source update',
    );
    check(
      choices.input.element.getAttribute('aria-activedescendant') === highlightedId,
      'aria-activedescendant follows the surviving highlight',
    );

    choices.setChoiceSource('source', [{ value: 'gamma', label: 'Gamma two' }]);
    env.flush();
    const fallback = choices.choiceList.element.querySelector('[data-choice-selectable]');
    check(
      fallback !== null && fallback.classList.contains('is-highlighted'),
      'the first remaining candidate takes the highlight when the highlighted value disappears',
    );
    check(
      choices.input.element.getAttribute('aria-activedescendant') === fallback.id,
      'aria-activedescendant never dangles after the highlighted candidate disappears',
    );
    choices.setChoiceSource('source', [
      { value: 'alpha', label: 'Alpha two' },
      { value: 'beta', label: 'Beta two' },
    ]);
    env.flush();
    pressKey(13); // Enter
    const enterHighlighted = choices.choiceList.element.querySelector('.is-highlighted');
    check(enterHighlighted !== null, 'a candidate is highlighted before Enter');
    check(
      events.some(([type, value]) => type === 'addItem' && value === enterHighlighted.dataset.value),
      'Enter on a highlighted candidate emits addItem',
    );
    check(
      events.some(([type, value]) => type === 'choice' && value === enterHighlighted.dataset.value),
      'keyboard selection emits the existing choice event',
    );
    check(formData().length > 0 && formData().includes(enterHighlighted.dataset.value), 'keyboard selection updates form data');

    const beforeSetChoiceByValue = events.length;
    choices.setChoiceByValue('beta');
    env.flush();
    check(
      events.some(([type, value]) => type === 'addItem' && value === 'beta'),
      'setChoiceByValue emits the existing addItem event',
    );
    check(
      events.length === beforeSetChoiceByValue + 1,
      'setChoiceByValue emits exactly one selection event',
    );
    check(formData().includes('beta'), 'setChoiceByValue selects the source candidate');
    const selectedBeta = choices._store.choices.find((choice) => choice.value === 'beta');
    const chipEl = choices.itemList.element.querySelector(`[data-id="${selectedBeta.id}"]`);
    check(chipEl !== null, 'the selected chip is created through the normal path');

    const clickTarget =
      choices.choiceList.element.querySelector('[data-value="gamma"]') ||
      choices.choiceList.element.querySelector('[data-choice-selectable]');
    clickTarget.dispatchEvent(new env.window.MouseEvent('mousedown', { bubbles: true, cancelable: true }));
    env.flush();
    const clickedValue = clickTarget.dataset.value;
    check(
      events.some(([type, value]) => type === 'addItem' && value === clickedValue),
      'mouse selection emits addItem',
    );
    check(
      formData().includes(clickedValue) && formData().includes('beta'),
      'mouse selection updates form data',
    );

    const betaId = choices._store.choices.find((choice) => choice.value === 'beta').id;
    const removeButton = choices.itemList.element.querySelector(`[data-id="${betaId}"] [data-button]`);
    check(!!removeButton, 'selected chips expose the remove button');
    removeButton.dispatchEvent(new env.window.MouseEvent('mousedown', { bubbles: true, cancelable: true }));
    env.flush();
    check(events.some(([type, value]) => type === 'removeItem' && value === 'beta'), 'explicit removal emits removeItem');
    check(events.some(([type, value]) => type === 'change' && value === 'beta'), 'explicit removal emits change');
    check(!formData().includes('beta'), 'explicit removal drops the value from form data');
    check(formData().includes(clickedValue), 'removal of beta leaves the mouse-selected value intact');

    // Source updates do not masquerade as user selection events.
    const keptValue = clickedValue;
    const keptChoice = choices._store.choices.find((choice) => choice.value === keptValue);
    const keptChipBefore = choices.itemList.element.querySelector(`[data-id="${keptChoice.id}"]`);
    check(keptChipBefore !== null, 'the selected chip exists before the source update');
    const eventCount = events.length;
    choices.setChoiceSource('source', [
      { value: 'gamma', label: 'Gamma two' },
      { value: 'alpha', label: 'Alpha two' },
      { value: 'beta', label: 'Beta two' },
    ]);
    env.flush();
    check(events.length === eventCount, 'source updates do not emit addItem/removeItem/change');
    check(itemValues(choices).join(',') === keptValue, 'selection survives a source directory update');
    check(
      choices.itemList.element.querySelector(`[data-id="${keptChoice.id}"]`) === keptChipBefore,
      'the selected chip identity survives a source update',
    );
    check(
      choices._store.choices.find((choice) => choice.value === keptValue).id === keptChoice.id,
      'the surviving choice id is preserved across label updates',
    );
    check(
      choices._store.choices.find((choice) => choice.value === keptValue).label ===
        (keptValue === 'gamma' ? 'Gamma two' : keptValue === 'alpha' ? 'Alpha two' : 'Beta two'),
      'the surviving choice picks up the updated label',
    );

    // Disabled candidates cannot be newly selected but selected ones survive.
    const disabledValue = 'disabled-candidate';
    choices.setChoiceSource('source', [
      { value: keptValue, label: 'Still selected' },
      { value: disabledValue, label: 'Disabled candidate', disabled: true },
    ]);
    env.flush();
    const beforeDisabledSelect = choices.getValue(true).join(',');
    const beforeDisabledEvents = events.length;
    choices.setChoiceByValue(disabledValue);
    env.flush();
    check(choices.getValue(true).join(',') === beforeDisabledSelect, 'setChoiceByValue does not select a disabled value');
    check(events.length === beforeDisabledEvents, 'a refused disabled selection emits no events');
    check(formData().includes(keptValue), 'disabling a source does not cancel selected values');

    choices.destroy();
  });

  // ---------------------------------------------------------------------------
  await scenario('lifecycle', async () => {
    const { select, choices } = make('<form><select name="picked" multiple></select></form>', { searchEnabled: true });
    choices.setChoiceSource('source', [
      { value: 'alpha', label: 'Alpha' },
      { value: 'beta', label: 'Beta' },
    ]);
    env.flush();

    const rejected = ['setChoices', 'clearChoices', 'clearStore', 'refresh', 'setValue'];
    const before = JSON.stringify(choices._store.choices.map((choice) => [choice.id, choice.value, choice.label]));
    rejected.forEach((method) => {
      let threw = false;
      let called = false;
      try {
        choices[method]([]);
        called = true;
      } catch (error) {
        threw = true;
        check(/choiceSources/.test(error.message), `${method} rejection mentions the source mode`);
      }
      check(threw, `${method} is rejected before writing while sources are enabled`);
      check(threw && !called, `${method} never begins a rebuild`);
    });
    check(
      JSON.stringify(choices._store.choices.map((choice) => [choice.id, choice.value, choice.label])) === before,
      'rejected directory rebuilds leave the source directory untouched',
    );

    choices.showDropdown(true);
    env.flush();
    const beta = choices._store.choices.find((choice) => choice.value === 'beta');
    const betaEl = choices.choiceList.element.querySelector(`[data-id="${beta.id}"]`);
    choices._highlightChoice(betaEl);
    env.flush();
    check(
      choices.input.element.getAttribute('aria-activedescendant') === betaEl.id,
      'highlight is reflected in aria-activedescendant',
    );
    choices.setChoiceSource('source', [
      { value: 'beta', label: 'Beta two' },
      { value: 'alpha', label: 'Alpha two' },
    ]);
    env.flush();
    check(
      choices.input.element.getAttribute('aria-activedescendant') === betaEl.id,
      'a surviving highlighted value keeps its highlight after a reorder',
    );
    check(betaEl.classList.contains('is-highlighted'), 'the highlighted element stays highlighted');

    choices.setChoiceSource('source', [{ value: 'alpha', label: 'Alpha two' }]);
    env.flush();
    const firstCandidate = choices.choiceList.element.querySelector('[data-choice-selectable]');
    check(firstCandidate !== null, 'the fallback highlight uses the first selectable candidate');
    check(
      firstCandidate.classList.contains('is-highlighted'),
      'when the highlighted value disappears the first candidate takes the highlight',
    );
    check(
      choices.input.element.getAttribute('aria-activedescendant') === firstCandidate.id,
      'aria-activedescendant follows the fallback highlight',
    );

    choices.setChoiceSource('source', []);
    env.flush();
    check(
      choices.input.element.getAttribute('aria-activedescendant') === null,
      'no dangling aria-activedescendant remains when all candidates disappear',
    );

    // Form reset restores only the initial selection set but keeps the directory.
    choices.setChoiceSource('source', [
      { value: 'alpha', label: 'Alpha' },
      { value: 'beta', label: 'Beta' },
    ]);
    env.flush();
    const alphaOption = choices._store.choices.find((choice) => choice.value === 'alpha').element;
    choices.setChoiceByValue('beta');
    env.flush();
    check(formData().join(',') === 'beta', 'a value is selected before reset');

    select.form.reset();
    env.flush();
    check(choices.getValue(true).length === 0, 'form reset restores the initial (empty) selection');
    check(formData().length === 0, 'form reset clears the submitted value');
    check(directory(choices).join(',') === 'alpha,beta', 'form reset keeps the live source directory');
    check(optionState(select).length === 2, 'the directory native options survive a form reset');
    check(
      choices._store.choices.find((choice) => choice.value === 'alpha').element === alphaOption,
      'form reset keeps native option identity for live candidates',
    );
    choices.setChoiceByValue('alpha');
    env.flush();
    check(formData().join(',') === 'alpha', 'the restored directory remains interactive');

    // Labels and selectability follow source updates on the same native option.
    choices.setChoiceSource('source', [
      { value: 'alpha', label: 'Alpha renamed' },
      { value: 'beta', label: 'Beta' },
    ]);
    env.flush();
    check(
      choices._store.choices.find((choice) => choice.value === 'alpha').element === alphaOption,
      'label updates keep native option identity',
    );
    check(
      optionState(select).find((option) => option.value === 'alpha').label === 'Alpha renamed',
      'the native option carries the updated label',
    );
    check(formData().join(',') === 'alpha', 'label updates never drop the selected value');

    // Destroy releases generated options and restores the original controls.
    choices.destroy();
    check(optionState(select).length === 0, 'destroy removes generated native options');
    check(select.multiple === true, 'destroy returns the native multiple select');
    check(!select.hidden, 'destroy reveals the backing select');
    check(select.options.length === 0, 'the backing select no longer carries source options');

    // Base options come back untouched after destroy.
    const baseFixture = make(
      '<form><select name="picked" multiple><option value="base" selected>Base</option></select></form>',
      {},
    );
    baseFixture.choices.setChoiceSource('source', [{ value: 'extra', label: 'Extra' }]);
    env.flush();
    baseFixture.choices.destroy();
    check(
      optionState(baseFixture.select).length === 1 &&
        optionState(baseFixture.select)[0].value === 'base' &&
        optionState(baseFixture.select)[0].selected,
      'destroy keeps the original @base option and its selection',
    );
    check(baseFixture.select.hidden === false, 'destroy reveals the original select');
  });

  // ---------------------------------------------------------------------------
  await scenario('compatibility', async () => {
    // Default mode is untouched by the source machinery.
    document.body.innerHTML = '<form><select name="picked" multiple></select></form>';
    const plainSelect = document.querySelector('select');
    const plain = new Choices(plainSelect, {
      shouldSort: false,
      choices: [
        { value: 'one', label: 'One', selected: true },
        { value: 'two', label: 'Two' },
      ],
    });
    env.flush();
    check(plain.getValue(true).join(',') === 'one', 'the default mode selects configured choices');
    check(new env.window.FormData(document.querySelector('form')).getAll('picked').join(',') === 'one', 'the default mode still submits');
    plain.setChoiceByValue('two');
    env.flush();
    check(plain.getValue(true).join(',') === 'one,two', 'the default mode still supports setChoiceByValue');
    plain.setChoices([{ value: 'three', label: 'Three' }], 'value', 'label', true);
    env.flush();
    check(plain.getValue(true).join(',') === 'one,two', 'setChoices keeps the default behaviour');
    plain.destroy();

    // choiceSources is only valid for select-multiple.
    document.body.innerHTML = '<form><select name="single"></select></form>';
    const singleSelect = document.querySelector('select');
    check(singleSelect.multiple === false, 'the compatibility fixture is a select-one');
    let rejected = false;
    try {
      // eslint-disable-next-line no-new
      new Choices(singleSelect, { choiceSources: true });
    } catch (error) {
      rejected = true;
      check(/select-multiple/.test(error.message), 'choiceSources rejects select-one inputs');
    }
    check(rejected, 'choiceSources cannot be enabled for a select-one');
    singleSelect.id = 'single';
    const plainSingle = new Choices(singleSelect, { shouldSort: false, choices: [{ value: 'only', label: 'Only' }] });
    env.flush();
    check(plainSingle.getValue(true) === 'only', 'select-one keeps working without source mode');
    plainSingle.destroy();

    // setChoiceByValue, explicit removal and search still follow the existing paths.
    const { select, choices } = make(
      '<form><select name="picked" multiple><option value="base">Base</option></select></form>',
      { searchEnabled: true },
    );
    choices.setChoiceSource('source', [{ value: 'native', label: 'Native' }]);
    env.flush();
    check(
      Array.from(select.options).map((option) => option.value).join(',') === 'base,native',
      'source mode renders native options for the backing select',
    );
    choices.setChoiceByValue('native');
    env.flush();
    check(formData().join(',') === 'native', 'setChoiceByValue uses the native option for submission');
    check(
      Array.from(select.options).find((option) => option.value === 'native').selected,
      'the native option reflects the selection',
    );
    choices.setChoiceSource('source', [{ value: 'native', label: 'Native', disabled: true }]);
    env.flush();
    check(
      Array.from(select.options).find((option) => option.value === 'native').disabled === false,
      'a selected value stays enabled in the native option even when its source is disabled',
    );
    choices.removeChoiceSource('source');
    env.flush();
    check(
      Array.from(select.options).find((option) => option.value === 'native').selected === true,
      'an orphan native option stays selected',
    );
    choices.removeActiveItemsByValue('native');
    env.flush();
    check(formData().length === 0, 'the user can still explicitly remove a selected value');
    choices.destroy();

    // Search results and disabled search opt-in follow config.
    const searchFixture = make('<form><select name="picked" multiple></select></form>', {
      searchEnabled: true,
      searchDisabledChoices: false,
    });
    searchFixture.choices.setChoiceSource('source', [
      { value: 'enabled', label: 'Enabled' },
      { value: 'disabled', label: 'Disabled', disabled: true },
    ]);
    env.flush();
    check(
      searchFixture.choices._store.searchableChoices.map((choice) => choice.value).join(',') === 'enabled',
      'disabled choices stay out of search by default',
    );
    check(searchFixture.choices._searchChoices('disa') === 0, 'searching a disabled value yields no result');
    searchFixture.choices.destroy();

    env.close();
  });
}
