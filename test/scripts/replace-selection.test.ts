import { afterEach, describe, expect, it, vi } from 'vitest';
import Choices, { EventType, ReplaceSelectionError } from '../../src';
import { ChoiceFull } from '../../src/scripts/interfaces/choice-full';

const MARKUP = `
  <form id="replace-form">
    <select id="replace-select" name="replace" multiple>
      <option value="">Choose a city…</option>
      <optgroup label="UK">
        <option value="London" selected>London</option>
        <option value="Manchester">Manchester</option>
        <option value="Liverpool">Liverpool</option>
      </optgroup>
      <optgroup label="FR">
        <option value="Paris" selected>Paris</option>
        <option value="Lyon">Lyon</option>
        <option value="Marseille" disabled>Marseille</option>
      </optgroup>
      <optgroup label="DE">
        <option value="Munich">Munich</option>
        <option value="Berlin" disabled>Berlin</option>
      </optgroup>
      <option value="Tokyo">Tokyo</option>
    </select>
    <button type="reset" id="replace-reset">Reset form</button>
  </form>
`;

interface EventLog {
  addItem: any[];
  removeItem: any[];
  change: any[];
  choice: any[];
  search: any[];
}

interface Mounted {
  choices: Choices;
  select: HTMLSelectElement;
  form: HTMLFormElement;
  events: EventLog;
}

const instances: Choices[] = [];

function mount(config: Record<string, unknown> = {}): Mounted {
  document.body.innerHTML = MARKUP;
  const select = document.getElementById('replace-select') as HTMLSelectElement;
  const form = document.getElementById('replace-form') as HTMLFormElement;

  const events: EventLog = { addItem: [], removeItem: [], change: [], choice: [], search: [] };
  (Object.keys(events) as Array<keyof EventLog>).forEach((type) => {
    select.addEventListener(type, (event: Event) => {
      events[type].push((event as CustomEvent).detail);
    });
  });

  const choices = new Choices(select, {
    allowHTML: false,
    maxItemCount: 10,
    ...config,
  });
  instances.push(choices);

  return { choices, select, form, events };
}

const itemValues = (choices: Choices): string[] =>
  Array.from(choices.itemList.element.querySelectorAll<HTMLElement>('[data-item]')).map((el) => el.dataset.value || '');

const nativeValues = (select: HTMLSelectElement): string[] =>
  Array.from(select.selectedOptions).map((option) => option.value);

const activeChoiceValues = (choices: Choices): string[] =>
  choices._store.choices.filter((choice) => choice.active).map((choice) => choice.value);

const typeSearch = async (choices: Choices, value: string): Promise<void> => {
  choices.input.element.focus();
  choices.input.element.value = value;
  choices.input.element.dispatchEvent(new Event('input', { bubbles: true }));
  await Promise.resolve();
};

const expectReplaceError = (fn: () => unknown, code: string, value?: string): ReplaceSelectionError => {
  try {
    fn();
  } catch (err) {
    expect(err).toBeInstanceOf(ReplaceSelectionError);
    const error = err as ReplaceSelectionError;
    expect(error.code).toBe(code);
    if (value !== undefined) {
      expect(error.value).toBe(value);
    }

    return error;
  }
  throw new Error(`expected replaceSelection to throw ${code}`);
};

describe('replaceSelection', () => {
  afterEach(() => {
    instances.splice(0).forEach((instance) => instance.destroy());
    document.body.innerHTML = '';
    vi.restoreAllMocks();
  });

  describe('public API', () => {
    it('is a public chainable operation returning the instance', () => {
      const { choices } = mount();
      expect(typeof choices.replaceSelection).toBe('function');
      expect(choices.replaceSelection(['London'])).toBe(choices);
    });
  });

  describe('successful commit', () => {
    it('replaces the selection with the requested values', () => {
      const { choices, select } = mount();

      choices.replaceSelection(['London', 'Paris', 'Tokyo']);

      expect(choices.getValue(true)).toEqual(['London', 'Paris', 'Tokyo']);
      expect(itemValues(choices)).toEqual(['London', 'Paris', 'Tokyo']);
      expect(nativeValues(select)).toEqual(['London', 'Paris', 'Tokyo']);
    });

    it('preserves the stable identity and DOM node of kept items', () => {
      const { choices } = mount();
      const londonBefore = choices._store.items.find((item) => item.value === 'London') as ChoiceFull;
      const londonElementBefore = londonBefore.itemEl;

      choices.replaceSelection(['London', 'Paris']);

      const londonAfter = choices._store.items.find((item) => item.value === 'London') as ChoiceFull;
      expect(londonAfter).toBe(londonBefore);
      expect(londonAfter.id).toBe(londonBefore.id);
      expect(londonAfter.itemEl).toBe(londonElementBefore);
      expect(londonElementBefore?.isConnected).toBe(true);
      expect(itemValues(choices)[0]).toBe('London');
    });

    it('keeps the original order of retained items and appends new items in input order at the end', () => {
      const { choices } = mount();
      // Initial selection is [London, Paris] (group/DOM order). The request
      // reorders retained values and interleaves new values: the result must be
      // retained items in their old order followed by new items in request order.
      choices.replaceSelection(['Tokyo', 'Paris', 'London', 'Manchester']);

      expect(choices.getValue(true)).toEqual(['London', 'Paris', 'Tokyo', 'Manchester']);
      expect(itemValues(choices)).toEqual(['London', 'Paris', 'Tokyo', 'Manchester']);
    });

    it('clears the selection with an empty array and emits one change', () => {
      const { choices, events } = mount();

      choices.replaceSelection([]);

      expect(choices.getValue(true)).toEqual([]);
      expect(itemValues(choices)).toEqual([]);
      expect(nativeValues(choices.passedElement.element as HTMLSelectElement)).toEqual([]);
      expect(events.removeItem.map((detail) => detail.value)).toEqual(['London', 'Paris']);
      expect(events.addItem).toHaveLength(0);
      expect(events.change).toHaveLength(1);
      expect(events.change[0].value).toEqual([]);
    });

    it('emits exactly one removeItem event per removed item and one aggregated change', () => {
      const { choices, events } = mount();
      // Initial selection is already [London, Paris].
      expect(choices.getValue(true)).toEqual(['London', 'Paris']);
      events.removeItem.length = 0;
      events.addItem.length = 0;
      events.change.length = 0;

      choices.replaceSelection(['Tokyo']);

      expect(events.removeItem).toHaveLength(2);
      expect(events.removeItem.map((detail) => detail.value)).toEqual(['London', 'Paris']);
      expect(events.removeItem.every((detail) => detail && typeof detail.id === 'number')).toBe(true);

      expect(events.addItem).toHaveLength(1);
      expect(events.addItem.map((detail) => detail.value)).toEqual(['Tokyo']);

      // Programmatic replacement never emits the user-only `choice` event.
      expect(events.choice).toHaveLength(0);

      expect(events.change).toHaveLength(1);
      expect(events.change[0].value).toEqual(['Tokyo']);
    });

    it('matches values through the configured valueComparer', () => {
      const { choices } = mount();
      choices.config.valueComparer = (a: string, b: string) => a.toLowerCase() === b.toLowerCase();

      const londonBefore = choices._store.items.find((item) => item.value === 'London') as ChoiceFull;
      choices.replaceSelection(['LONDON', 'paRIS']);

      // Store values keep their canonical casing; matching used the comparer.
      expect(choices.getValue(true)).toEqual(['London', 'Paris']);
      const londonAfter = choices._store.items.find((item) => item.value === 'London') as ChoiceFull;
      expect(londonAfter).toBe(londonBefore);
    });
  });

  describe('atomic validation failures', () => {
    it('rejects a disabled choice and changes nothing', () => {
      const { choices, select, events } = mount();
      const beforeValues = choices.getValue(true);
      const beforeItems = itemValues(choices);
      const beforeNative = nativeValues(select);
      const removeSpy = vi.fn();
      select.addEventListener(EventType.removeItem, removeSpy);

      expectReplaceError(() => choices.replaceSelection(['London', 'Berlin']), 'choice-disabled', 'Berlin');
      expectReplaceError(() => choices.replaceSelection(['Berlin']), 'choice-disabled', 'Berlin');

      expect(choices.getValue(true)).toEqual(beforeValues);
      expect(itemValues(choices)).toEqual(beforeItems);
      expect(nativeValues(select)).toEqual(beforeNative);
      expect(events.removeItem).toHaveLength(0);
      expect(events.addItem).toHaveLength(0);
      expect(events.change).toHaveLength(0);
      expect(removeSpy).not.toHaveBeenCalled();
    });

    it('rejects a choice disabled inside a group', () => {
      const { choices } = mount();

      expectReplaceError(() => choices.replaceSelection(['Marseille']), 'choice-disabled', 'Marseille');
      expect(choices.getValue(true)).toEqual(['London', 'Paris']);
    });

    it('rejects duplicate values in the request', () => {
      const { choices, events } = mount();

      expectReplaceError(() => choices.replaceSelection(['London', 'London']), 'duplicate-value', 'London');
      expectReplaceError(() => choices.replaceSelection(['Tokyo', 'Tokyo']), 'duplicate-value', 'Tokyo');

      // A custom comparer can also make distinct raw entries compare equal.
      choices.config.valueComparer = (a: string, b: string) => a.toLowerCase() === b.toLowerCase();
      expectReplaceError(() => choices.replaceSelection(['Tokyo', 'TOKYO']), 'duplicate-value');

      expect(choices.getValue(true)).toEqual(['London', 'Paris']);
      expect(events.removeItem).toHaveLength(0);
      expect(events.change).toHaveLength(0);
    });

    it('rejects requests exceeding maxItemCount without touching state', () => {
      const { choices, events } = mount({ maxItemCount: 2 });
      const before = choices.getValue(true);

      expectReplaceError(() => choices.replaceSelection(['London', 'Paris', 'Tokyo']), 'max-item-count');

      expect(choices.getValue(true)).toEqual(before);
      expect(events.removeItem).toHaveLength(0);
      expect(events.change).toHaveLength(0);

      // Boundary value is accepted.
      choices.replaceSelection(['London', 'Tokyo']);
      expect(choices.getValue(true)).toEqual(['London', 'Tokyo']);
    });

    it('rejects values that do not match an existing choice', () => {
      const { choices, events } = mount();

      expectReplaceError(() => choices.replaceSelection(['London', 'Atlantis']), 'choice-not-found', 'Atlantis');
      expectReplaceError(() => choices.replaceSelection(['Atlantis']), 'choice-not-found', 'Atlantis');

      expect(choices.getValue(true)).toEqual(['London', 'Paris']);
      expect(events.removeItem).toHaveLength(0);
      expect(events.addItem).toHaveLength(0);
      expect(events.change).toHaveLength(0);
    });

    it('rejects a non-array argument', () => {
      const { choices } = mount();

      expectReplaceError(() => choices.replaceSelection('London' as unknown as string[]), 'invalid-values');
      expectReplaceError(() => choices.replaceSelection(null as unknown as string[]), 'invalid-values');
      expect(choices.getValue(true)).toEqual(['London', 'Paris']);
    });

    it('preserves the search input, filtered results and highlight position on failure', async () => {
      const { choices, events } = mount();

      await typeSearch(choices, 'l');

      expect(choices._isSearching).toBe(true);
      expect(choices.input.element.value).toBe('l');
      expect(activeChoiceValues(choices).sort()).toEqual(['Liverpool', 'London', 'Lyon']);

      const selectable = Array.from(
        choices.choiceList.element.querySelectorAll<HTMLElement>('[data-choice-selectable]'),
      );
      expect(selectable.length).toBeGreaterThan(1);
      // Move the highlight to the second rendered result.
      choices._highlightChoice(selectable[1]);
      const highlightedBefore = choices.choiceList.element.querySelector<HTMLElement>('.choices__item.is-highlighted');
      const highlightPositionBefore = choices._highlightPosition;
      const resultSnapshot = Array.from(choices.choiceList.element.querySelectorAll<HTMLElement>('[data-choice]')).map(
        (el) => el.dataset.value,
      );
      const itemSnapshot = itemValues(choices);
      const nativeSnapshot = nativeValues(choices.passedElement.element as HTMLSelectElement);

      expectReplaceError(() => choices.replaceSelection(['London', 'London']), 'duplicate-value');

      expect(choices.input.element.value).toBe('l');
      expect(choices._isSearching).toBe(true);
      expect(choices._highlightPosition).toBe(highlightPositionBefore);
      expect(choices.choiceList.element.querySelector<HTMLElement>('.choices__item.is-highlighted')).toBe(
        highlightedBefore,
      );
      expect(
        Array.from(choices.choiceList.element.querySelectorAll<HTMLElement>('[data-choice]')).map(
          (el) => el.dataset.value,
        ),
      ).toEqual(resultSnapshot);
      expect(itemValues(choices)).toEqual(itemSnapshot);
      expect(nativeValues(choices.passedElement.element as HTMLSelectElement)).toEqual(nativeSnapshot);
      expect(events.removeItem).toHaveLength(0);
      expect(events.change).toHaveLength(0);
    });
  });

  describe('search filtering', () => {
    it('replaces using choices hidden by the active filter and keeps the search state', async () => {
      const { choices } = mount();

      await typeSearch(choices, 'lo');

      expect(activeChoiceValues(choices)).toEqual(['London']);
      expect(choices._store.choices.find((c) => c.value === 'Paris')?.active).toBe(false);

      const londonBefore = choices._store.items.find((item) => item.value === 'London') as ChoiceFull;
      choices.replaceSelection(['London', 'Paris']);

      expect(choices.getValue(true)).toEqual(['London', 'Paris']);
      expect(itemValues(choices)).toEqual(['London', 'Paris']);
      expect(nativeValues(choices.passedElement.element as HTMLSelectElement)).toEqual(['London', 'Paris']);
      const londonAfter = choices._store.items.find((item) => item.value === 'London') as ChoiceFull;
      expect(londonAfter).toBe(londonBefore);

      // The search query and filter state are left intact by the batch.
      expect(choices.input.element.value).toBe('lo');
      expect(choices._isSearching).toBe(true);
      expect(activeChoiceValues(choices)).toEqual(['London']);
    });
  });

  describe('dynamically disabled choices', () => {
    it('honours a choice disabled at runtime via the backing option and refresh', () => {
      const { choices, select } = mount();

      const munichOption = choices.passedElement.element.querySelector('option[value="Munich"]') as HTMLOptionElement;
      expect(choices._store.choices.find((c) => c.value === 'Munich')?.disabled).toBe(false);

      munichOption.disabled = true;
      choices.refresh();

      expect(choices._store.choices.find((c) => c.value === 'Munich')?.disabled).toBe(true);
      expectReplaceError(() => choices.replaceSelection(['Munich']), 'choice-disabled', 'Munich');
      expect(choices.getValue(true)).toEqual(['London', 'Paris']);

      // Re-enabling the option makes the value usable again.
      munichOption.disabled = false;
      choices.refresh();
      expect(choices._store.choices.find((c) => c.value === 'Munich')?.disabled).toBe(false);

      // A replacement with a single value is a full replacement of the set.
      choices.replaceSelection(['Munich']);
      expect(choices.getValue(true)).toEqual(['Munich']);
      expect(itemValues(choices)).toEqual(['Munich']);
      expect(nativeValues(select)).toEqual(['Munich']);
    });
  });

  describe('reentrancy', () => {
    it('runs a nested replaceSelection from a removeItem handler against the committed state', () => {
      const { choices, select } = mount();

      const innerSees: string[][] = [];
      let nestedCalled = false;
      select.addEventListener(EventType.removeItem, (event: Event) => {
        const { detail } = event as CustomEvent;
        if (!nestedCalled && detail?.value === 'London') {
          nestedCalled = true;
          innerSees.push(choices.getValue(true) as string[]);
          choices.replaceSelection(['Tokyo', 'Lyon']);
        }
      });

      // Outer request keeps Paris, removes London, adds Manchester.
      choices.replaceSelection(['Paris', 'Manchester']);

      expect(nestedCalled).toBe(true);
      // The inner call ran after the outer commit: London is already gone and
      // the outer addition Manchester is already committed.
      expect(innerSees[0]).toEqual(['Paris', 'Manchester']);
      // The inner replacement is the final state and was not overwritten by any
      // outer render or stale continuation.
      expect(choices.getValue(true)).toEqual(['Tokyo', 'Lyon']);
      expect(itemValues(choices)).toEqual(['Tokyo', 'Lyon']);
      // selectedOptions follows the native option tree order (Lyon is inside a
      // group before the top-level Tokyo option), so compare as a set.
      expect(nativeValues(choices.passedElement.element as HTMLSelectElement).sort()).toEqual(['Lyon', 'Tokyo']);
    });

    it('supports setChoices called from a removeItem handler', () => {
      const { choices, select } = mount();

      let nestedCalled = false;
      select.addEventListener(EventType.removeItem, (event: Event) => {
        const { detail } = event as CustomEvent;
        if (!nestedCalled && detail?.value === 'London') {
          nestedCalled = true;
          choices.setChoices(
            [
              { value: 'Zürich', label: 'Zürich' },
              { value: 'Geneva', label: 'Geneva', selected: true },
            ],
            'value',
            'label',
            true,
          );
        }
      });

      expect(() => choices.replaceSelection(['Paris', 'Manchester'])).not.toThrow();

      expect(nestedCalled).toBe(true);
      const values = choices.getValue(true);
      // The reentrant setChoices replaced the catalogue and selected Geneva;
      // the outer batch's committed Paris item survived (clearChoices with
      // replaceItems=false preserves current items).
      expect(values).toContain('Geneva');
      expect(values).toContain('Paris');
      expect(choices._store.choices.some((c) => c.value === 'Zürich')).toBe(true);
      expect(choices._store.choices.some((c) => c.value === 'Geneva')).toBe(true);
    });
  });

  describe('form reset', () => {
    it('restores the initial selection after replaceSelection', () => {
      const { choices, form, select } = mount();

      expect(choices.getValue(true)).toEqual(['London', 'Paris']);
      choices.replaceSelection(['Tokyo', 'Munich']);
      expect(choices.getValue(true)).toEqual(['Tokyo', 'Munich']);
      expect(itemValues(choices)).toEqual(['Tokyo', 'Munich']);

      form.reset();

      expect(choices.getValue(true)).toEqual(['London', 'Paris']);
      expect(itemValues(choices)).toEqual(['London', 'Paris']);
      expect(nativeValues(select).sort()).toEqual(['London', 'Paris']);
    });
  });
});
