/* Types */

export type FocusState = { id: string | null; treeFocused: boolean };

export const initialFocusState = (): FocusState => ({ id: null, treeFocused: false });

/* Actions */

export function focus(id: string | null) {
  return { type: "FOCUS" as const, id };
}

export function treeBlur() {
  return { type: "TREE_BLUR" } as const;
}

/* Restore the logical focus without bringing the DOM focus back into the tree.
   Used when a range-selection preview is cancelled by focus leaving the tree:
   the focused row is remembered for the next time the tree is focused, but a
   control outside the tree keeps the DOM focus it just took. */
export function restoreFocus(id: string | null) {
  return { type: "FOCUS_RESTORE" as const, id };
}

/* Reducer */

export type FocusAction =
  | ReturnType<typeof focus>
  | ReturnType<typeof treeBlur>
  | ReturnType<typeof restoreFocus>;

export function reducer(state: FocusState = initialFocusState(), action: FocusAction) {
  if (action.type === "FOCUS") {
    return { ...state, id: action.id, treeFocused: true };
  } else if (action.type === "FOCUS_RESTORE") {
    return { ...state, id: action.id };
  } else if (action.type === "TREE_BLUR") {
    return { ...state, treeFocused: false };
  } else {
    return state;
  }
}
