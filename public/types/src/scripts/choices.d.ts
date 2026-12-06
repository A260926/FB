import { Container, Dropdown, Input, List, WrappedInput, WrappedSelect } from './components';
import { InputChoice } from './interfaces/input-choice';
import { InputGroup } from './interfaces/input-group';
import { Options } from './interfaces/options';
import { StateChangeSet } from './interfaces/state';
import Store from './store/store';
import { ChoiceFull } from './interfaces/choice-full';
import { GroupFull } from './interfaces/group-full';
import { EventChoiceValueType, PassedElementType, ReplaceSelectionValues } from './interfaces';
import { EventChoice } from './interfaces/event-choice';
import { NoticeType, Templates } from './interfaces/templates';
import { Searcher } from './interfaces/search';
/**
 * Choices
 * @author Josh Johnson<josh@joshuajohnson.co.uk>
 */
declare class Choices {
    static version: string;
    static get defaults(): {
        options: Partial<Options>;
        allOptions: Options;
        templates: Templates;
    };
    initialised: boolean;
    initialisedOK?: boolean;
    config: Options;
    passedElement: WrappedInput | WrappedSelect;
    containerOuter: Container;
    containerInner: Container;
    choiceList: List;
    itemList: List;
    input: Input;
    dropdown: Dropdown;
    _elementType: PassedElementType;
    _isTextElement: boolean;
    _isSelectOneElement: boolean;
    _isSelectMultipleElement: boolean;
    _isSelectElement: boolean;
    _hasNonChoicePlaceholder: boolean;
    _canAddUserChoices: boolean;
    _store: Store<Options>;
    _templates: Templates;
    _lastAddedChoiceId: number;
    _lastAddedGroupId: number;
    _currentValue: string;
    _canSearch: boolean;
    _isScrollingOnIe: boolean;
    _highlightPosition: number;
    _wasTap: boolean;
    _isSearching: boolean;
    _placeholderValue: string | null;
    _baseId: string;
    _direction: HTMLElement['dir'];
    _idNames: {
        itemChoice: string;
    };
    _presetChoices: (ChoiceFull | GroupFull)[];
    _initialItems: string[];
    _searcher: Searcher<ChoiceFull>;
    _notice?: {
        type: NoticeType;
        text: string;
    };
    _docRoot: ShadowRoot | HTMLElement;
    constructor(element?: string | Element | HTMLInputElement | HTMLSelectElement, userConfig?: Partial<Options>);
    init(): void;
    destroy(): void;
    enable(): this;
    disable(): this;
    highlightItem(item: InputChoice | null, runEvent?: boolean): this;
    unhighlightItem(item: InputChoice | null, runEvent?: boolean): this;
    highlightAll(): this;
    unhighlightAll(): this;
    removeActiveItemsByValue(value: string): this;
    removeActiveItems(excludedId?: number): this;
    removeHighlightedItems(runEvent?: boolean): this;
    showDropdown(preventInputFocus?: boolean): this;
    hideDropdown(preventInputBlur?: boolean): this;
    getValue<B extends boolean = false>(valueOnly?: B): EventChoiceValueType<B> | EventChoiceValueType<B>[];
    setValue(items: string[] | InputChoice[]): this;
    setChoiceByValue(value: string | string[]): this;
    /**
     * Atomically replace the whole selection with an ordered set of **existing
     * choice values**. Unlike calling `removeActiveItemsByValue`/`removeItem` and
     * `setChoiceByValue` one by one, the request is validated in full before any
     * state is touched and committed as a single batch.
     *
     * **Matching:** every entry is resolved against a choice currently in the
     * store using the configured `valueComparer` — the same comparison used by
     * {@link Choices.setChoiceByValue}. Choices hidden by an active search
     * filter and choices nested inside groups are matched as well.
     *
     * **Validation (any failure throws {@link ReplaceSelectionError} and leaves
     * the instance completely untouched — no `removeItem`/`addItem`/`change`
     * events, and the text input value, search results, highlight position,
     * backing native select and rendered items all remain as before the call):**
     * - a non-array argument;
     * - a value that does not match an existing choice (`choice-not-found`);
     * - a matched choice that is disabled, including choices disabled by a
     *   disabled group (`choice-disabled`);
     * - duplicate entries judged by `valueComparer`, or entries resolving to the
     *   same choice (`duplicate-value`);
     * - more entries than `maxItemCount` (`max-item-count`); select-one and
     *   `singleModeForMultiSelect` are capped at one.
     *
     * Passing an empty array clears the current selection.
     *
     * **Commit order:** items already selected and still requested keep their
     * stable identity (same choice/item object and DOM node) and their original
     * order. Requested values that are not selected yet are added in input order
     * and appended at the end. Selected items not present in the request are
     * removed.
     *
     * **Events:** each removed item emits exactly one `removeItem` event (in
     * current item order), each added choice emits one `addItem` event (in input
     * order), and then a single aggregated `change` event is emitted whose
     * `detail.value` is the complete resulting value array in rendered order.
     * Events are dispatched after the batch transaction and its render have
     * completed, so an event handler that calls `setChoices` or `replaceSelection`
     * again runs against the fully committed new state; the outer call performs
     * no further render that could overwrite the inner operation's result.
     *
     * The original item-by-item methods (`setValue`, `setChoiceByValue`,
     * `removeActiveItems*`, `removeHighlightedItems`, …) keep their existing
     * behaviour and event granularity.
     *
     * **Input types affected:** `text`, `select-multiple` (and `select-one` /
     * `singleModeForMultiSelect` with a single value).
     *
     * @example
     * ```js
     * const choices = new Choices(element, { maxItemCount: 5 });
     *
     * // Keep 'London' (stable identity/order), remove 'Paris', append 'Tokyo'.
     * choices.replaceSelection(['London', 'Tokyo']);
     *
     * // Atomic failure: nothing changes and no removeItem event is fired.
     * try {
     *   choices.replaceSelection(['London', 'Disabled City']);
     * } catch (err) {
     *   console.error(err.code, err.message);
     * }
     * ```
     */
    replaceSelection(values: ReplaceSelectionValues): this;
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
    setChoices<T extends (InputChoice | InputGroup)[] | ((instance: Choices) => (InputChoice | InputGroup)[] | Promise<(InputChoice | InputGroup)[]>)>(choicesArrayOrFetcher: T, value?: string | null, label?: string, replaceChoices?: boolean, clearSearchFlag?: boolean, replaceItems?: boolean): T extends (InputChoice | InputGroup)[] ? this : Promise<this>;
    refresh(withEvents?: boolean, selectFirstOption?: boolean, deselectAll?: boolean): this;
    removeChoice(value: string): this;
    clearChoices(clearOptions?: boolean, clearItems?: boolean): this;
    clearStore(clearOptions?: boolean): this;
    clearInput(): this;
    _validateConfig(): void;
    _render(changes?: StateChangeSet): void;
    _renderChoices(): void;
    _renderItems(): void;
    _displayNotice(text: string, type: NoticeType, openDropdown?: boolean): void;
    _clearNotice(): void;
    _renderNotice(fragment?: DocumentFragment): void;
    /**
     * @deprecated Use utils.getChoiceForOutput
     */
    _getChoiceForOutput(choice: ChoiceFull, keyCode?: number): EventChoice;
    _triggerChange(value: any): void;
    _handleButtonAction(element: HTMLElement): void;
    _handleItemAction(element: HTMLElement, hasShiftKey?: boolean): void;
    _handleChoiceAction(element: HTMLElement): boolean;
    _handleBackspace(items: ChoiceFull[]): void;
    _loadChoices(): void;
    _handleLoadingState(setLoading?: boolean): void;
    _handleSearch(value?: string): void;
    _canAddItems(): boolean;
    _canCreateItem(value: string): boolean;
    _searchChoices(value: string): number | null;
    _stopSearch(): void;
    _addEventListeners(): void;
    _removeEventListeners(): void;
    _onKeyDown(event: KeyboardEvent): void;
    _onKeyUp(): void;
    _onInput(): void;
    _onSelectKey(event: KeyboardEvent, hasItems: boolean): void;
    _onEnterKey(event: KeyboardEvent, hasActiveDropdown: boolean): void;
    _onEscapeKey(event: KeyboardEvent, hasActiveDropdown: boolean): void;
    _onDirectionKey(event: KeyboardEvent, hasActiveDropdown: boolean): void;
    _onDeleteKey(event: KeyboardEvent, items: ChoiceFull[], hasFocusedInput: boolean): void;
    _onTouchMove(): void;
    _onTouchEnd(event: TouchEvent): void;
    /**
     * Handles mousedown event in capture mode for containetOuter.element
     */
    _onMouseDown(event: MouseEvent): void;
    /**
     * Handles mouseover event over this.dropdown
     * @param {MouseEvent} event
     */
    _onMouseOver({ target }: Pick<MouseEvent, 'target'>): void;
    _onClick({ target }: Pick<MouseEvent, 'target'>): void;
    _onFocus({ target }: Pick<FocusEvent, 'target'>): void;
    _onBlur({ target }: Pick<FocusEvent, 'target'>): void;
    _onFormReset(): void;
    _onChange(event: Event & {
        target: HTMLInputElement | HTMLSelectElement;
    }): void;
    _onInvalid(): void;
    /**
     * Removes any highlighted choice options
     */
    _removeHighlightedChoices(): void;
    _highlightChoice(el?: HTMLElement | null): void;
    _addItem(item: ChoiceFull, withEvents?: boolean, userTriggered?: boolean): void;
    _removeItem(item: ChoiceFull): void;
    /**
     * Applies the removal of an item to the store (and its backing option/DOM
     * bookkeeping via the items reducer) without emitting the `removeItem` event.
     * Used by {@link Choices.replaceSelection}, which emits every removal event
     * once after the whole batch has been committed.
     */
    _removeItemFromStore(item: ChoiceFull): void;
    _addChoice(choice: ChoiceFull, withEvents?: boolean, userTriggered?: boolean): void;
    _addGroup(group: GroupFull, withEvents?: boolean): void;
    _createTemplates(): void;
    _createElements(): void;
    _createStructure(): void;
    _initStore(): void;
    _addPredefinedChoices(choices: (ChoiceFull | GroupFull)[], selectFirstOption?: boolean, withEvents?: boolean): void;
    _findAndSelectChoiceByValue(value: string, userTriggered?: boolean): boolean;
    _generatePlaceholderValue(): string | null;
    _warnChoicesInitFailed(caller: string): void;
}
export default Choices;
