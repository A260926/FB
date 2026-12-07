import { ChoiceFull } from '../interfaces/choice-full';
import { ActionType } from '../interfaces';
import { AnyAction } from '../interfaces/store';

export type ItemActions = AddItemAction | RemoveItemAction | HighlightItemAction | ReplaceItemsAction;

export interface AddItemAction extends AnyAction<typeof ActionType.ADD_ITEM> {
  item: ChoiceFull;
}

/**
 * Internal action used by the choice-source directory to reconcile the whole
 * item list without emitting selection events.
 */
export interface ReplaceItemsAction extends AnyAction<typeof ActionType.REPLACE_ITEMS> {
  items: ChoiceFull[];
}

export interface RemoveItemAction extends AnyAction<typeof ActionType.REMOVE_ITEM> {
  item: ChoiceFull;
}

export interface HighlightItemAction extends AnyAction<typeof ActionType.HIGHLIGHT_ITEM> {
  item: ChoiceFull;
  highlighted: boolean;
}

export const addItem = (item: ChoiceFull): AddItemAction => ({
  type: ActionType.ADD_ITEM,
  item,
});

export const replaceItems = (items: ChoiceFull[]): ReplaceItemsAction => ({
  type: ActionType.REPLACE_ITEMS,
  items,
});

export const removeItem = (item: ChoiceFull): RemoveItemAction => ({
  type: ActionType.REMOVE_ITEM,
  item,
});

export const highlightItem = (item: ChoiceFull, highlighted: boolean): HighlightItemAction => ({
  type: ActionType.HIGHLIGHT_ITEM,
  item,
  highlighted,
});
