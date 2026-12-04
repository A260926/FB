import { createRef } from "react";
import { act, fireEvent, render, screen } from "@testing-library/react";
import { Tree } from "./tree.js";
import { TreeApi } from "../interfaces/tree-api.js";
import { NodeRendererProps } from "../types/renderers.js";

/* A folder-shaped layer tree keyed by a non-`id` accessor, like a design tool's
 * layer panel. A node with `visible: false` is not selectable. */
type Layer = {
  uuid: string;
  name: string;
  visible?: boolean;
  children?: Layer[];
};

const layers: Layer[] = [
  {
    uuid: "g1",
    name: "Group 1",
    children: [
      { uuid: "l1", name: "Layer 1" },
      { uuid: "l2", name: "Layer 2" },
    ],
  },
  {
    uuid: "g2",
    name: "Group 2",
    visible: false, // disableSelect: never joins a range
    children: [
      { uuid: "l3", name: "Layer 3" },
      { uuid: "l4", name: "Layer 4" },
    ],
  },
  { uuid: "l5", name: "Layer 5" },
  { uuid: "l6", name: "Layer 6" },
  { uuid: "l7", name: "Layer 7" },
];

/* The visible DFS order with every folder open. Folders are rows too: the
 * endpoint can land on g2 even though it is not selectable. */
const ORDER = ["g1", "l1", "l2", "g2", "l3", "l4", "l5", "l6", "l7"];

function cloneLayers(): Layer[] {
  return JSON.parse(JSON.stringify(layers));
}

type TreeOptions = {
  data?: Layer[];
  onSelect?: (nodes: any[]) => void;
  onFocus?: (node: any) => void;
  disableMultiSelection?: boolean;
  openByDefault?: boolean;
  height?: number;
  rowHeight?: number;
};

function renderSession(opts: TreeOptions = {}) {
  const ref = createRef<TreeApi<Layer> | undefined>();
  const props = {
    data: opts.data ?? layers,
    idAccessor: "uuid",
    rangeSelection: "session" as const,
    openByDefault: opts.openByDefault ?? true,
    disableSelect: (d: Layer) => d.visible === false,
    onSelect: opts.onSelect,
    onFocus: opts.onFocus,
    disableMultiSelection: opts.disableMultiSelection,
    height: opts.height,
    rowHeight: opts.rowHeight,
  };
  const utils = render(<Tree<Layer> {...props} ref={ref} />);
  const api = ref.current!;
  const treeEl = screen.getByRole("tree");
  const rerender = (next: Partial<typeof props>) =>
    utils.rerender(<Tree<Layer> {...props} {...next} ref={ref} />);
  return { api, treeEl, rerender, unmount: utils.unmount };
}

/* Numeric-aware so n2 sorts before n10 and g before l deterministically. */
function sel(api: TreeApi<Layer>) {
  return Array.from(api.selectedIds).sort((a, b) =>
    a.localeCompare(b, undefined, { numeric: true }),
  );
}

async function press(treeEl: HTMLElement, key: string, shiftKey = false) {
  await act(async () => {
    fireEvent.keyDown(treeEl, { key, shiftKey });
  });
}

async function releaseShift(treeEl: HTMLElement) {
  await act(async () => {
    fireEvent.keyUp(treeEl, { key: "Shift" });
  });
}

async function focusNode(api: TreeApi<Layer>, id: string) {
  await act(async () => {
    api.focus(id, { scroll: false });
  });
}

/* Rerender and let update()'s deferred session reconcile run inside act. */
async function commitRerender(rerender: (next: any) => void, next: any) {
  await act(async () => {
    rerender(next);
    await Promise.resolve();
    await Promise.resolve();
  });
}

describe("rangeSelection='session': a Shift+Arrow run", () => {
  test("each Shift+Arrow previews live from the focus; releasing Shift commits", async () => {
    const onSelect = jest.fn();
    const { api, treeEl } = renderSession({ onSelect });
    await focusNode(api, "l1");

    await press(treeEl, "ArrowDown", true); // endpoint l2
    expect(sel(api)).toEqual(["l1", "l2"]);
    expect(api.focusedNode?.id).toBe("l2");
    expect(api.rangeSelectionActive).toBe(true);

    await press(treeEl, "ArrowDown", true); // endpoint g2 (not selectable, not added)
    expect(sel(api)).toEqual(["l1", "l2"]);
    expect(api.focusedNode?.id).toBe("g2");

    await press(treeEl, "ArrowDown", true); // endpoint l3
    expect(sel(api)).toEqual(["l1", "l2", "l3"]);
    expect(api.focusedNode?.id).toBe("l3");

    await releaseShift(treeEl);
    expect(api.rangeSelectionActive).toBe(false);
    expect(sel(api)).toEqual(["l1", "l2", "l3"]);
    expect(onSelect).toHaveBeenLastCalledWith(
      expect.arrayContaining([expect.objectContaining({ id: "l1" })]),
    );
  });

  test("reversing the direction drops only the rows this run added", async () => {
    const { api, treeEl } = renderSession();
    await focusNode(api, "l2");

    await press(treeEl, "ArrowDown", true); // -> g2 (skipped in the selection)
    expect(sel(api)).toEqual(["l2"]);
    await press(treeEl, "ArrowDown", true); // -> l3
    await press(treeEl, "ArrowDown", true); // -> l4
    expect(sel(api)).toEqual(["l2", "l3", "l4"]);
    expect(api.focusedNode?.id).toBe("l4");

    await press(treeEl, "ArrowUp", true); // back to l3
    expect(sel(api)).toEqual(["l2", "l3"]);
    await press(treeEl, "ArrowUp", true); // back to g2, endpoint l2
    expect(sel(api)).toEqual(["l2"]);
    await press(treeEl, "ArrowUp", true); // back to the anchor l2
    expect(sel(api)).toEqual(["l2"]);
    await press(treeEl, "ArrowUp", true); // one past the anchor: l1
    expect(sel(api)).toEqual(["l1", "l2"]);
    expect(api.focusedNode?.id).toBe("l1");
  });

  test("a pre-existing selection outside the range is kept; shrinking drops only this run's rows", async () => {
    const { api, treeEl } = renderSession();
    await act(async () => api.select("l5"));
    await focusNode(api, "l1");

    await press(treeEl, "ArrowDown", true);
    await press(treeEl, "ArrowDown", true); // endpoint g2
    expect(sel(api)).toEqual(["l1", "l2", "l5"]); // l5 was selected before entry
    expect(api.focusedNode?.id).toBe("g2");

    await press(treeEl, "ArrowUp", true); // back to l2, then l1
    await press(treeEl, "ArrowUp", true);
    expect(sel(api)).toEqual(["l1", "l5"]);
    expect(api.focusedNode?.id).toBe("l1");
  });
});

describe("rangeSelection='session': external data updates mid-preview", () => {
  test("a reorder shifts rows but keeps the range anchored on node identity", async () => {
    const onSelect = jest.fn();
    const { api, treeEl, rerender } = renderSession({ onSelect });
    await focusNode(api, "l2");
    await press(treeEl, "ArrowDown", true);
    await press(treeEl, "ArrowDown", true);
    await press(treeEl, "ArrowDown", true); // endpoint l4
    expect(sel(api)).toEqual(["l2", "l3", "l4"]);
    expect(api.focusedNode?.id).toBe("l4");

    // Move l7 from the end to the front: every row index shifts by one, but
    // the anchor (l2) and endpoint (l4) are the same nodes.
    const reordered = [layers[4], layers[0], layers[1], layers[2], layers[3]];
    await commitRerender(rerender, { data: reordered });

    expect(sel(api)).toEqual(["l2", "l3", "l4"]); // same ids after the shift
    expect(api.focusedNode?.id).toBe("l4");
    expect(api.rangeSelectionActive).toBe(true);

    // No extra key was needed: the rows already reflect the new selection.
    const l4Row = screen
      .getAllByRole("treeitem")
      .find((r) => r.textContent?.includes("Layer 4"))!;
    expect(l4Row.getAttribute("aria-selected")).toBe("true");

    // Extending still works from the identity-tracked endpoint (l4 -> l5).
    await press(treeEl, "ArrowDown", true);
    expect(sel(api)).toEqual(["l2", "l3", "l4", "l5"]);
  });

  test("replacing data with fresh objects keeps the range", async () => {
    const { api, treeEl, rerender } = renderSession();
    await focusNode(api, "l2");
    await press(treeEl, "ArrowDown", true);
    await press(treeEl, "ArrowDown", true);
    await press(treeEl, "ArrowDown", true); // endpoint l4
    expect(sel(api)).toEqual(["l2", "l3", "l4"]);

    await commitRerender(rerender, { data: cloneLayers() });
    expect(sel(api)).toEqual(["l2", "l3", "l4"]);
    expect(api.focusedNode?.id).toBe("l4");
  });

  test("collapsing the endpoint's folder projects it to the visible ancestor and re-expands back to the node", async () => {
    const { api, treeEl } = renderSession();
    await focusNode(api, "l2");
    await press(treeEl, "ArrowDown", true);
    await press(treeEl, "ArrowDown", true);
    await press(treeEl, "ArrowDown", true); // endpoint l4
    expect(sel(api)).toEqual(["l2", "l3", "l4"]);
    expect(api.focusedNode?.id).toBe("l4");

    // Collapse g2: l3/l4 hidden, so the endpoint projects up to g2.
    await act(async () => {
      api.close("g2");
      await Promise.resolve();
    });
    expect(api.focusedNode?.id).toBe("g2");
    expect(sel(api)).toEqual(["l2"]); // l3/l4 hidden; g2 not selectable

    // Expanding recognises l4 by identity: the preview returns to l2..l4.
    await act(async () => {
      api.open("g2");
      await Promise.resolve();
    });
    expect(api.focusedNode?.id).toBe("l4");
    expect(sel(api)).toEqual(["l2", "l3", "l4"]);
  });

  test("deleting the anchor cancels the run and does not resurrect the deleted node", async () => {
    const { api, treeEl, rerender } = renderSession();
    await focusNode(api, "l1");
    await press(treeEl, "ArrowDown", true);
    await press(treeEl, "ArrowDown", true); // endpoint g2; range l1..g2
    expect(sel(api)).toEqual(["l1", "l2"]);

    // Delete Group 1, taking the anchor l1 with it.
    await commitRerender(rerender, { data: removeLayer(layers, "g1") });

    expect(api.rangeSelectionActive).toBe(false);
    expect(sel(api)).toEqual([]); // pre-entry selection was empty
    expect(sel(api)).not.toContain("l1"); // never restored from the snapshot
    expect(api.focusedNode?.id).toBe("l3"); // first surviving selectable row
  });

  test("deleting the endpoint falls back to the anchor without reviving it", async () => {
    const { api, treeEl, rerender } = renderSession();
    await focusNode(api, "l1");
    await press(treeEl, "ArrowDown", true);
    await press(treeEl, "ArrowDown", true);
    await press(treeEl, "ArrowDown", true); // endpoint l3
    expect(api.focusedNode?.id).toBe("l3");

    await commitRerender(rerender, { data: removeLayer(layers, "l3") });

    expect(api.rangeSelectionActive).toBe(true); // anchor survives, session lives
    expect(api.focusedNode?.id).toBe("l1"); // endpoint collapses back to the anchor
    expect(sel(api)).toEqual(["l1"]); // range is just the anchor
    expect(sel(api)).not.toContain("l3"); // deleted endpoint not restored
  });
});

describe("rangeSelection='session': cancellation and cleanup", () => {
  test("Escape restores the pre-entry selection and focus", async () => {
    const onSelect = jest.fn();
    const { api, treeEl } = renderSession({ onSelect });
    await act(async () => {
      api.select("l5");
      api.selectMulti("l6");
    });
    await focusNode(api, "l1");

    await press(treeEl, "ArrowDown", true);
    await press(treeEl, "ArrowDown", true); // endpoint g2
    expect(sel(api)).toEqual(["l1", "l2", "l5", "l6"]);

    onSelect.mockClear();
    await act(async () => {
      fireEvent.keyDown(treeEl, { key: "Escape" });
    });

    expect(api.rangeSelectionActive).toBe(false);
    expect(sel(api)).toEqual(["l5", "l6"]);
    expect(api.focusedNode?.id).toBe("l1");
    expect(onSelect).toHaveBeenCalledTimes(1);
  });

  test("Escape restores only surviving ids; a deleted pre-entry row stays gone", async () => {
    const { api, treeEl, rerender } = renderSession();
    await act(async () => {
      api.select("l5");
      api.selectMulti("l6");
    });
    await focusNode(api, "l2");
    await press(treeEl, "ArrowDown", true);

    await commitRerender(rerender, { data: removeLayer(layers, "l6") });
    await act(async () => {
      fireEvent.keyDown(treeEl, { key: "Escape" });
    });

    expect(sel(api)).toEqual(["l5"]); // l6 not revived
    expect(api.focusedNode?.id).toBe("l2");
  });

  test("focus leaving the whole tree cancels and restores logical focus without stealing DOM focus", async () => {
    const { api, treeEl } = renderSession();
    await focusNode(api, "l1");
    await press(treeEl, "ArrowDown", true);
    await press(treeEl, "ArrowDown", true); // endpoint g2
    expect(api.focusedNode?.id).toBe("g2");

    const outside = document.createElement("button");
    document.body.appendChild(outside);
    await act(async () => {
      outside.focus();
      fireEvent.blur(treeEl, { relatedTarget: outside });
    });

    expect(api.rangeSelectionActive).toBe(false);
    expect(api.focusedNode?.id).toBe("l1"); // logical focus restored
    expect(sel(api)).toEqual([]); // pre-entry selection was empty
    expect(document.activeElement).toBe(outside); // DOM focus not stolen
  });

  test("unmounting discards an open session without error", async () => {
    const { api, treeEl, unmount } = renderSession();
    await focusNode(api, "l1");
    await press(treeEl, "ArrowDown", true);
    expect(api.rangeSelectionActive).toBe(true);

    await act(async () => {
      unmount();
    });
    expect(api.rangeSelectionActive).toBe(false);
  });

  test("an external selection prop wins: the preview ends and the new value is adopted", async () => {
    const { api, treeEl, rerender } = renderSession();
    await focusNode(api, "l1");
    await press(treeEl, "ArrowDown", true);
    await press(treeEl, "ArrowDown", true);
    expect(api.rangeSelectionActive).toBe(true);

    await commitRerender(rerender, { selection: "l7" } as any);

    expect(api.rangeSelectionActive).toBe(false);
    expect(sel(api)).toEqual(["l7"]);
  });

  test("turning the mode off mid-run cancels the preview instead of leaving it committed", async () => {
    const { api, treeEl, rerender } = renderSession();
    await focusNode(api, "l1");
    await press(treeEl, "ArrowDown", true);
    await press(treeEl, "ArrowDown", true);
    expect(api.rangeSelectionActive).toBe(true);
    expect(sel(api)).toEqual(["l1", "l2"]);

    await commitRerender(rerender, { rangeSelection: undefined } as any);

    expect(api.rangeSelectionActive).toBe(false);
    expect(sel(api)).toEqual([]); // restored to the (empty) pre-entry selection
    expect(api.focusedNode?.id).toBe("l1");
  });

  test("deleting a hidden pre-selected row while the visible list is unchanged drops it", async () => {
    const { api, treeEl, rerender } = renderSession();
    // Select a hidden row, then collapse its folder so it is off-screen.
    await act(async () => {
      api.select("l4");
      api.close("g2");
    });
    await focusNode(api, "l2");
    await press(treeEl, "ArrowDown", true); // endpoint g2; range l2..g2
    expect(sel(api)).toEqual(["l2", "l4"]); // l4 was selected before entry

    // Remove the hidden l4 from the data. The visible id list is identical
    // (l4 was already collapsed away), yet the session must notice it is gone.
    await commitRerender(rerender, { data: removeLayer(layers, "l4") });
    expect(api.rangeSelectionActive).toBe(true);
    expect(sel(api)).toEqual(["l2"]); // deleted hidden id dropped, not revived
  });

  test("a searchTerm change cancels the preview, restoring the surviving pre-entry selection and logical focus", async () => {
    const { api, treeEl, rerender } = renderSession();
    await act(async () => api.select("l1"));
    await focusNode(api, "l2");
    await press(treeEl, "ArrowDown", true); // endpoint g2
    await press(treeEl, "ArrowDown", true); // endpoint l3
    expect(api.rangeSelectionActive).toBe(true);
    expect(sel(api)).toEqual(["l1", "l2", "l3"]);

    // Filtering to Layer 5 hides the pre-entry focus l2. The preview's added
    // rows (l2, l3) must NOT be committed; only the surviving pre-selection
    // (l1) is restored, and focus falls back to the first visible selectable row.
    await commitRerender(rerender, { searchTerm: "Layer 5" } as any);

    expect(api.rangeSelectionActive).toBe(false);
    expect(sel(api)).toEqual(["l1"]); // l1 still exists in the data
    expect(api.visibleNodes.map((n) => n.id)).toEqual(["l5"]);
    expect(api.focusedNode?.id).toBe("l5"); // post-filter focus rule
    expect(sel(api)).not.toContain("l2"); // preview rows not committed
    expect(sel(api)).not.toContain("l3");
  });
});

describe("rangeSelection='session': not intercepted by nested inputs or editing", () => {
  test("Shift and Escape typed in a nested input are not handled by the tree", async () => {
    const ref = createRef<TreeApi<Layer> | undefined>();
    render(
      <Tree<Layer>
        data={layers}
        idAccessor="uuid"
        ref={ref}
        rangeSelection="session"
        openByDefault
        disableSelect={(d) => d.visible === false}
      >
        {({ node }: NodeRendererProps<Layer>) => (
          <div>
            {node.data.name}
            <input aria-label={`input-${node.id}`} />
          </div>
        )}
      </Tree>,
    );
    const api = ref.current!;
    const input = screen.getAllByLabelText("input-l1")[0];

    await act(async () => api.focus("l1", { scroll: false }));
    const prevented = fireEvent.keyDown(input, { key: "ArrowDown", shiftKey: true });
    expect(prevented).toBe(true); // not preventDefault'd by the tree
    expect(api.rangeSelectionActive).toBe(false);

    const escPrevented = fireEvent.keyDown(input, { key: "Escape" });
    expect(escPrevented).toBe(true);
    expect(api.rangeSelectionActive).toBe(false);
  });

  test("Shift+Arrow and Escape while renaming are left to the editor", async () => {
    const ref = createRef<TreeApi<Layer> | undefined>();
    render(
      <Tree<Layer>
        data={layers}
        idAccessor="uuid"
        ref={ref}
        rangeSelection="session"
        openByDefault
        disableSelect={(d) => d.visible === false}
      />,
    );
    const api = ref.current!;
    const treeEl = screen.getByRole("tree");

    await act(async () => {
      api.edit("l1");
    });
    expect(api.isEditing).toBe(true);
    const editInput = document.querySelector("input")!;

    const prevented = fireEvent.keyDown(editInput, { key: "ArrowDown", shiftKey: true });
    expect(prevented).toBe(true);
    expect(api.rangeSelectionActive).toBe(false);

    const escPrevented = fireEvent.keyDown(editInput, { key: "Escape" });
    expect(escPrevented).toBe(true); // the editor owns Escape
    expect(api.rangeSelectionActive).toBe(false);

    // A Shift keyup bubbling from the editor must not commit anything either.
    fireEvent.keyUp(treeEl, { key: "Shift" });
    expect(api.rangeSelectionActive).toBe(false);
  });
});

describe("rangeSelection='session': ordinary actions commit the preview first", () => {
  test("a plain click commits the preview before selecting the clicked row", async () => {
    const { api, treeEl } = renderSession();
    await focusNode(api, "l1");
    await press(treeEl, "ArrowDown", true);
    await press(treeEl, "ArrowDown", true);
    expect(api.rangeSelectionActive).toBe(true);

    const l5Row = screen
      .getAllByRole("treeitem")
      .find((r) => r.textContent?.includes("Layer 5"))!;
    await act(async () => {
      fireEvent.click(l5Row);
    });

    expect(api.rangeSelectionActive).toBe(false);
    expect(sel(api)).toEqual(["l5"]);
  });

  test("a non-Shift arrow commits the preview before moving focus", async () => {
    const { api, treeEl } = renderSession();
    await focusNode(api, "l1");
    await press(treeEl, "ArrowDown", true);
    const previewed = sel(api);

    await press(treeEl, "ArrowDown", false);
    expect(api.rangeSelectionActive).toBe(false);
    expect(api.focusedNode?.id).toBe("g2");
    expect(sel(api)).toEqual(previewed);
  });

  test("ArrowLeft (fold only) commits the preview before running", async () => {
    const { api, treeEl } = renderSession();
    await focusNode(api, "l2");
    await press(treeEl, "ArrowDown", true); // endpoint g2 (an open folder)
    expect(api.focusedNode?.id).toBe("g2");
    expect(api.rangeSelectionActive).toBe(true);
    const previewed = sel(api);

    // ArrowLeft on the open folder g2 folds it without changing focus.
    await press(treeEl, "ArrowLeft", false);
    expect(api.rangeSelectionActive).toBe(false);
    expect(api.get("g2")?.isOpen).toBe(false);
    expect(sel(api)).toEqual(previewed); // committed, not reverted
  });

  test("repeated Shift keydowns while holding Shift do not end the run", async () => {
    const { api, treeEl } = renderSession();
    await focusNode(api, "l1");
    await press(treeEl, "ArrowDown", true);
    expect(api.rangeSelectionActive).toBe(true);
    const previewed = sel(api);

    // Holding Shift fires repeated Shift keydowns; each must be ignored.
    await press(treeEl, "Shift", true);
    await press(treeEl, "Shift", true);
    expect(api.rangeSelectionActive).toBe(true);
    expect(sel(api)).toEqual(previewed);

    // The run can still be extended after those repeats.
    await press(treeEl, "ArrowDown", true);
    expect(api.rangeSelectionActive).toBe(true);
    expect(api.focusedNode?.id).toBe("g2");
  });

  test("a public select() commits the preview before replacing the selection", async () => {
    const { api, treeEl } = renderSession();
    await focusNode(api, "l1");
    await press(treeEl, "ArrowDown", true);
    expect(api.rangeSelectionActive).toBe(true);

    await act(async () => api.select("l7"));
    expect(api.rangeSelectionActive).toBe(false);
    expect(sel(api)).toEqual(["l7"]);
  });
});

describe("rangeSelection='session': options and invariants", () => {
  test("disableMultiSelection keeps the original behavior and starts no session", async () => {
    const { api, treeEl } = renderSession({ disableMultiSelection: true });
    await focusNode(api, "l1");
    await press(treeEl, "ArrowDown", true);

    expect(api.rangeSelectionActive).toBe(false);
    expect(sel(api)).toEqual([]);
    expect(api.focusedNode?.id).toBe("l2"); // plain navigation
  });

  test("the mode is opt-in: without it, Shift+Arrow uses the original contiguous selection", async () => {
    const ref = createRef<TreeApi<Layer> | undefined>();
    render(
      <Tree<Layer>
        data={layers}
        idAccessor="uuid"
        ref={ref}
        openByDefault
        disableSelect={(d) => d.visible === false}
      />,
    );
    const api = ref.current!;
    const treeEl = screen.getByRole("tree");
    await act(async () => api.focus("l1", { scroll: false }));
    await press(treeEl, "ArrowDown", true);
    expect(api.rangeSelectionActive).toBe(false);
    expect(sel(api)).toEqual(["l2"]); // selectMulti path, no session
  });

  test("onSelect fires once per logical change and includes still-selected hidden rows", async () => {
    const onSelect = jest.fn();
    const { api, treeEl } = renderSession({ onSelect });
    await act(async () => {
      api.select("l4");
      api.close("g2");
    });
    expect(sel(api)).toEqual(["l4"]);

    await focusNode(api, "l6");
    onSelect.mockClear();
    await press(treeEl, "ArrowDown", true); // l6 => l7
    expect(onSelect).toHaveBeenCalledTimes(1);
    expect(sel(api)).toEqual(["l4", "l6", "l7"]);
    expect(onSelect.mock.calls[0][0].map((n: any) => n.id).sort()).toEqual(["l4", "l6", "l7"]);

    // A key at the end of the list changes nothing, so it must not re-fire.
    await press(treeEl, "ArrowDown", true);
    expect(onSelect).toHaveBeenCalledTimes(1);
  });

  test("two tree instances do not share a session", async () => {
    const refA = createRef<TreeApi<Layer> | undefined>();
    const refB = createRef<TreeApi<Layer> | undefined>();
    render(
      <>
        <Tree<Layer> data={layers} idAccessor="uuid" ref={refA} rangeSelection="session" openByDefault />
        <Tree<Layer> data={layers} idAccessor="uuid" ref={refB} rangeSelection="session" openByDefault />
      </>,
    );
    const a = refA.current!;
    const b = refB.current!;
    const [treeA] = screen.getAllByRole("tree");

    await act(async () => a.focus("l1", { scroll: false }));
    await press(treeA, "ArrowDown", true);
    expect(a.rangeSelectionActive).toBe(true);
    expect(b.rangeSelectionActive).toBe(false);

    await releaseShift(treeA);
    expect(a.rangeSelectionActive).toBe(false);
    expect(b.rangeSelectionActive).toBe(false);
  });
});

describe("rangeSelection='session': recompute is deferred out of update()", () => {
  test("a structural update never calls onSelect synchronously", async () => {
    const { createStore } = await import("redux");
    const { rootReducer } = await import("../state/root-reducer.js");
    const onSelect = jest.fn();
    const api = new TreeApi<Layer>(
      createStore(rootReducer),
      {
        data: layers,
        idAccessor: "uuid",
        rangeSelection: "session",
        disableSelect: (d) => d.visible === false,
        onSelect,
      },
      { current: null },
      { current: null },
    );

    api.focus("l1");
    api.extendRangeSelection("down"); // l1, l2
    api.extendRangeSelection("down"); // endpoint g2
    expect(Array.from(api.selectedIds).sort()).toEqual(["l1", "l2"]);
    onSelect.mockClear();

    // Deleting the endpoint (l2) changes the computed selection; update() runs
    // during render, so the callback must be deferred to a microtask instead.
    api.update({ ...api.props, data: removeLayer(layers, "l2") });
    expect(onSelect).not.toHaveBeenCalled();

    await Promise.resolve();
    await Promise.resolve();
    expect(onSelect).toHaveBeenCalledTimes(1);
  });
});

describe("rangeSelection='session': long virtualized tree", () => {
  test("an endpoint outside the virtual window stays selected and highlights on return", async () => {
    const longData: Layer[] = Array.from({ length: 120 }, (_, i) => ({
      uuid: `n${i}`,
      name: `Node ${i}`,
    }));
    const ref = createRef<TreeApi<Layer> | undefined>();
    render(
      <Tree<Layer>
        data={longData}
        idAccessor="uuid"
        ref={ref}
        rangeSelection="session"
        rowHeight={24}
        height={96} // only a few rows are rendered at a time
        openByDefault
      />,
    );
    const api = ref.current!;
    const treeEl = screen.getByRole("tree");

    await act(async () => api.focus("n2", { scroll: false }));
    for (let i = 0; i < 38; i++) {
      await act(async () => {
        fireEvent.keyDown(treeEl, { key: "ArrowDown", shiftKey: true });
      });
    }
    expect(api.focusedNode?.id).toBe("n40");
    expect(sel(api)).toEqual(
      Array.from({ length: 39 }, (_, i) => `n${i + 2}`),
    );
    expect(api.selectedIds.has("n40")).toBe(true);

    // Scroll back to the top so the endpoint's row is unrendered — it has left
    // the virtual window. The selection still holds it by id.
    await act(async () => {
      await api.scrollTo("n0");
      await new Promise((r) => setTimeout(r, 30));
    });
    const noN40 = screen
      .getAllByRole("treeitem")
      .find((r) => r.textContent?.includes("Node 40"));
    expect(noN40).toBeUndefined();
    expect(api.selectedIds.has("n40")).toBe(true);

    // Bring n40's row back into view: its highlight must follow the id, not a
    // stale row index.
    await act(async () => {
      await api.scrollTo("n40");
      await new Promise((r) => setTimeout(r, 30));
    });
    const n40Row = screen
      .getAllByRole("treeitem")
      .find((r) => r.textContent?.includes("Node 40"));
    expect(n40Row).toBeDefined();
    expect(n40Row!.getAttribute("aria-selected")).toBe("true");

    await releaseShift(treeEl);
    expect(sel(api)).toHaveLength(39);
  });
});

/* Remove a node (and so its whole subtree) by uuid. */
function removeLayer(list: Layer[], uuid: string): Layer[] {
  return list
    .filter((l) => l.uuid !== uuid)
    .map((l) => (l.children ? { ...l, children: removeLayer(l.children, uuid) } : l));
}
