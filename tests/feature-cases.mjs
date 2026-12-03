/**
 * Regression cases for collapsible choice groups.
 *
 * Run through task_support/feature.html via:
 *   node task_support/browser.mjs task_support/feature.html TARGET_CASES_OK
 *
 * The page harness provides `check(condition, message)`.
 */

const waitFrame = () => new Promise((resolve) => requestAnimationFrame(() => resolve()));

const visibleChoices = (root) =>
  Array.from(root.querySelectorAll('[data-choice-selectable]')).filter(
    (element) => !element.closest('[data-group][data-collapsed="true"]'),
  );

const visibleValues = (root) => visibleChoices(root).map((element) => element.dataset.value);

const highlightedValue = (root) => {
  const element = visibleChoices(root).find((choice) => choice.classList.contains('is-highlighted'));
  return element ? element.dataset.value : null;
};

const fireKey = (window, element, key, keyCode) => {
  const event = new window.KeyboardEvent('keydown', { key, keyCode, bubbles: true, cancelable: true });
  element.dispatchEvent(event);
};

const fireMouseDown = (window, element) => {
  element.dispatchEvent(new window.MouseEvent('mousedown', { bubbles: true, cancelable: true }));
};

const nativeSelectedValues = (select) =>
  Array.from(select.querySelectorAll('option:checked')).map((option) => option.value);

const typeSearch = (window, instance, value) => {
  const input = instance.input.element;
  input.focus();
  instance.input.isFocussed = true;
  instance._canSearch = true;
  input.value = value;
  input.dispatchEvent(new window.Event('input', { bubbles: true }));
};

const toggleHeading = (window, document, groupKey) => {
  const heading = document.querySelector(`[data-group-toggle][data-group-key="${groupKey}"]`);
  if (!heading) throw Error(`missing heading for ${groupKey}`);
  fireMouseDown(window, heading);
};

export async function run(check) {
  const document = globalThis.document;
  const select = document.querySelector('#control');
  const instance = new globalThis.Choices(select, {
    allowHTML: false,
    shouldSort: false,
    // Selected choices remain in the dropdown so collapsing a group that
    // contains selected choices can be exercised end to end.
    renderSelectedChoices: true,
  });

  try {
    instance.showDropdown();

    const groups = instance._store.groups;
    const groupA = groups.find((group) => group.groupKey === 'group-a');
    const groupB = groups.find((group) => group.groupKey === 'group-b');

    check(groups.filter((group) => group.groupKey).length === 3, 'only keyed groups are collapsible');
    check(groups.some((group) => !group.groupKey), 'the fixture also has a keyless group');
    check(!groupA || !groupB || groupA.label === groupB.label, 'the fixture duplicates a group label');
    check(!!document.querySelector('[data-group-toggle][data-group-key="group-a"]'), 'keyed group A has a toggle heading');
    check(!!document.querySelector('[data-group-toggle][data-group-key="group-b"]'), 'keyed group B has a toggle heading');
    check(
      !document.querySelector('[data-group-toggle][data-group-key=""]') &&
        Array.from(document.querySelectorAll('[data-group-toggle]')).every((heading) =>
          groups.some((group) => group.groupKey === heading.dataset.groupKey),
        ),
      'keyless groups have no toggle heading',
    );

    // Duplicate labels stay independent because state is keyed by groupKey.
    toggleHeading(globalThis, document, 'group-a');
    check(!visibleValues(document).includes('alpha'), 'mouse click collapses group A');
    check(visibleValues(document).includes('delta'), 'group B with the same label stays expanded');
    check(instance.isGroupCollapsed(groupB) === false, 'collapse state is not shared across duplicate labels');
    toggleHeading(globalThis, document, 'group-a');
    check(visibleValues(document).includes('alpha'), 'second click re-expands group A');

    // Enter and Space on the heading toggle a group.
    fireKey(globalThis, document.querySelector('[data-group-toggle][data-group-key="group-a"]'), 'Enter', 13);
    check(!visibleValues(document).includes('alpha'), 'Enter on the heading collapses the group');
    fireKey(globalThis, document.querySelector('[data-group-toggle][data-group-key="group-a"]'), ' ', 32);
    check(visibleValues(document).includes('alpha'), 'Space on the heading re-expands the group');

    // Collapsing does not delete choices, unselect items, or change values.
    const selectedValues = instance.getValue(true).join(',');
    check(selectedValues === 'delta,echo', 'Delta and Echo start selected');
    toggleHeading(globalThis, document, 'group-b');
    check(!visibleValues(document).includes('delta'), 'collapsing group B hides its selected choices');
    check(instance.getValue(true).join(',') === selectedValues, 'collapsing leaves submitted values unchanged');
    check(instance._store.items.some((item) => item.value === 'delta'), 'collapsed choices remain in the store');
    check(nativeSelectedValues(select).sort().join(',') === 'delta,echo', 'the native select keeps its selected options');
    check(
      instance._store.groups.find((group) => group.groupKey === 'group-b').choices.length === 2,
      'collapsing keeps the group choice list intact',
    );
    toggleHeading(globalThis, document, 'group-b');

    // Arrow/Home/End/Enter/aria-activedescendant share one visible set.
    instance._highlightChoiceByIndex(0);
    check(highlightedValue(document) === visibleValues(document)[0], 'the first visible choice is highlighted');
    fireKey(globalThis, instance.containerOuter.element, 'ArrowDown', 40);
    check(highlightedValue(document) === visibleValues(document)[1], 'ArrowDown moves to the next visible choice');
    fireKey(globalThis, instance.containerOuter.element, 'End', 35);
    check(highlightedValue(document) === visibleValues(document).slice(-1)[0], 'End highlights the last visible choice');
    fireKey(globalThis, instance.containerOuter.element, 'Home', 36);
    check(highlightedValue(document) === visibleValues(document)[0], 'Home highlights the first visible choice');
    check(
      instance.input.element.getAttribute('aria-activedescendant') ===
        visibleChoices(document).find((choice) => choice.classList.contains('is-highlighted')).id,
      'aria-activedescendant points at the highlighted visible choice',
    );

    // Enter selects the highlighted visible choice only.
    const beforeEnter = instance.getValue(true).join(',');
    fireKey(globalThis, instance.containerOuter.element, 'Enter', 13);
    check(instance.getValue(true).join(',') !== beforeEnter, 'Enter selects a visible highlighted choice');

    // When the highlighted choice is collapsed away, the first following
    // visible choice takes over; without one, the previous one does.
    instance._highlightChoiceByIndex(visibleValues(document).indexOf('alpha'));
    check(highlightedValue(document) === 'alpha', 'highlight starts on a choice inside group A');
    toggleHeading(globalThis, document, 'group-a');
    check(highlightedValue(document) === 'delta', 'collapsing the highlighted group selects the next visible choice');
    check(
      instance.input.element.getAttribute('aria-activedescendant') ===
        visibleChoices(document).find((choice) => choice.classList.contains('is-highlighted')).id,
      'aria-activedescendant follows the re-anchored highlight',
    );
    toggleHeading(globalThis, document, 'group-a');

    // A backwards fallback applies when nothing follows the removed choice.
    instance._highlightChoiceByIndex(visibleValues(document).indexOf('hotel'));
    check(highlightedValue(document) === 'hotel', 'highlight moves to the trailing keyed choice');
    toggleHeading(globalThis, document, 'group-c');
    check(highlightedValue(document) === 'foxtrot', 'collapsing the tail group falls back to a previous visible choice');
    toggleHeading(globalThis, document, 'group-c');

    // Search temporarily reveals matching choices in collapsed groups.
    toggleHeading(globalThis, document, 'group-a');
    check(!visibleValues(document).includes('charlie'), 'Charlie is hidden while group A is collapsed');
    typeSearch(globalThis, instance, 'charlie');
    check(visibleValues(document).includes('charlie'), 'search reveals a matching choice inside a collapsed group');
    check(!visibleValues(document).includes('alpha'), 'search shows only matching candidates');
    typeSearch(globalThis, instance, '');
    await waitFrame();
    check(!visibleValues(document).includes('charlie'), 'clearing the search restores the collapsed preference');
    check(instance.isGroupCollapsed(groupA) === true, 'the stored collapse preference survives searching');
    toggleHeading(globalThis, document, 'group-a');

    // Search result count and disabled choices follow the visible set.
    const counts = [];
    const onSearch = (event) => counts.push(event.detail.resultCount);
    select.addEventListener('search', onSearch);
    typeSearch(globalThis, instance, 'a');
    const lastCount = counts[counts.length - 1];
    check(typeof lastCount === 'number' && lastCount > 0, 'search emits a numeric result count');
    check(lastCount <= visibleChoices(document).length, 'the result count never exceeds visible candidates');
    check(!visibleValues(document).includes('beta'), 'disabled choices never become visible candidates');
    typeSearch(globalThis, instance, '');
    select.removeEventListener('search', onSearch);

    // setChoices groups can supply groupKey and are collapsible too.
    // (The selected item values are captured after any earlier Enter choice;
    // Hotel additionally starts selected in this replacement.)
    instance.setChoices(
      [
        {
          label: 'Shared',
          groupKey: 'set-a',
          choices: [
            { value: 'hotel', label: 'Hotel', selected: true },
            { value: 'india', label: 'India', disabled: true },
          ],
        },
        { label: 'Shared', groupKey: 'set-b', choices: [{ value: 'juliett', label: 'Juliett' }] },
        { label: 'Legacy', choices: [{ value: 'kilo', label: 'Kilo' }] },
      ],
      'value',
      'label',
      true,
      true,
    );
    instance.showDropdown();

    check(instance._store.groups.some((group) => group.groupKey === 'set-a'), 'setChoices preserves groupKey');
    check(instance._store.groups.some((group) => group.groupKey === 'set-b'), 'a second same-label groupKey survives');
    check(
      instance._store.groups.some((group) => group.label === 'Legacy' && !group.groupKey),
      'setChoices groups without groupKey stay keyless',
    );
    check(
      Array.from(document.querySelectorAll('.choices__group')).some(
        (group) => group.dataset.value === 'Legacy' && !group.querySelector('[data-group-toggle]'),
      ),
      'keyless setChoices groups keep the original heading markup',
    );
    check(
      !document.querySelector('[data-group-toggle][data-group-key=""]'),
      'no toggle is created for groups without a key',
    );
    const valuesAfterSetChoices = instance.getValue(true).join(',');
    check(valuesAfterSetChoices.includes('hotel'), 'the replacement selected Hotel');

    toggleHeading(globalThis, document, 'set-a');
    check(!visibleValues(document).includes('hotel'), 'a setChoices group collapses by groupKey');
    check(visibleValues(document).includes('juliett'), 'the same-label keyed setChoices group stays expanded');
    check(visibleValues(document).includes('kilo'), 'the keyless setChoices group stays expanded');
    check(instance.getValue(true).join(',') === valuesAfterSetChoices, 'collapsing a setChoices group keeps values');
    toggleHeading(globalThis, document, 'set-a');

    // Appending groups later does not disturb existing collapse preferences.
    toggleHeading(globalThis, document, 'set-b');
    instance.setChoices(
      [{ label: 'Later', groupKey: 'set-c', choices: [{ value: 'lima', label: 'Lima' }] }],
      'value',
      'label',
      false,
      true,
    );
    instance.showDropdown();
    check(instance._store.groups.some((group) => group.groupKey === 'set-c'), 'later setChoices groups are appended');
    check(instance.isGroupCollapsed(instance._store.groups.find((group) => group.groupKey === 'set-b')), 'earlier collapse preferences are kept');
    check(!visibleValues(document).includes('juliett'), 'the previously collapsed group stays collapsed');
    toggleHeading(globalThis, document, 'set-c');
    check(!visibleValues(document).includes('lima'), 'the appended group collapses independently');
    check(instance.getValue(true).join(',') === valuesAfterSetChoices, 'dynamic updates keep the submitted values');
  } finally {
    instance.destroy();
  }
}
