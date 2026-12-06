import { createRef } from "react";
import { act, fireEvent, render, screen } from "@testing-library/react";
import { Tree } from "./tree.js";
import { TreeApi } from "../interfaces/tree-api.js";
import { NodeApi } from "../interfaces/node-api.js";

/* A layer tree with a custom, non-`id` identity key: the range session has to
   track these uuids, never indices or `.id`. */
type Layer = {
  uuid: string;
  name: string;
  disabled?: boolean;
  layers?: Layer[];
};

function makeData(): Layer[] {
  return [
    {
      uuid: "group-a",
      name: "Group A",
      layers: [
        { uuid: "a-1", name: "A one" },
        { uuid: "a-2", name: "A two" },
        { uuid: "a-3", name: "A three" },
      ],
    },
    {
      uuid: "group-b",
      name: "Group B",
      layers: [
        { uuid: "b-1", name: "B one" },
        { uuid: "b-2", name: "B two" },
      ],
    },
    { uuid: "c-1", name: "C one" },
    { uuid: "c-2", name: "C two" },
    { uuid: "c-3", name: "C three" },
    { uuid: "c-4", name: "C four" },
    { uuid: "c-5", name: "C five" },
  ];
}

const ID_ACCESSOR = "uuid";
const CHILDREN_ACCESSOR = "layers";

type RenderOpts = {
  data?: Layer[];
  onSelect?: (nodes: NodeApi<Layer>[]) => void;
  selection?: string;
  searchTerm?: string;
  disableMultiSelection?: boolean;
  disableSelect?: string;
  height?: number;
  rowHeight?: number;
  rangeSelection?: "session";
  onRename?: () => void;
};

function treeProps(opts: RenderOpts = {}) {
  return {
    data: opts.data ?? makeData(),
    idAccessor: ID_ACCESSOR,
    childrenAccessor: CHILDREN_ACCESSOR,
    openByDefault: true,
    width: 300,
    height: opts.height ?? 500,
    rowHeight: opts.rowHeight,
    onSelect: opts.onSelect,
    selection: opts.selection,
    searchTerm: opts.searchTerm,
    disableMultiSelection: opts.disableMultiSelection,
    disableSelect: opts.disableSelect,
    onRename: opts.onRename,
    rangeSelection: opts.rangeSelection ?? ("session" as const),
  };
}

function renderTree(opts: RenderOpts = {}) {
  const ref = createRef<TreeApi<Layer> | undefined>();
  const view = render(
    <Tree<Layer> ref={ref} {...treeProps(opts)}>
      {({ node, dragHandle }) => (
        <div ref={dragHandle} data-testid={`row-${node.id}`}>
          {node.isEditing ? <input aria-label={`rename-${node.id}`} /> : node.data.name}
        </div>
      )}
    </Tree>,
  );
  return { ref, view };
}

function treeEl() {
  return screen.getByRole("tree");
}

/* A key press or release starts/ends async scroll work that resolves after
   act() closes, so every interaction is wrapped in an async act. */
async function press(el: Element, key: string, init: KeyboardEventInit = {}) {
  await act(async () => {
    fireEvent.keyDown(el, { key, ...init });
  });
}

async function release(el: Element, key: string, init: KeyboardEventInit = {}) {
  await act(async () => {
    fireEvent.keyUp(el, { key, ...init });
  });
}

async function focusNode(tree: TreeApi<Layer>, id: string) {
  await act(async () => {
    tree.focus(id, { scroll: false });
  });
}

function selectedIds(tree: TreeApi<Layer>) {
  return Array.from(tree.selectedIds).sort();
}

function focusedId(tree: TreeApi<Layer>) {
  return tree.state.nodes.focus.id;
}

/* The node list passed to the most recent onSelect call. */
function latestSelectCall(onSelect: jest.Mock) {
  const calls = onSelect.mock.calls;
  return calls[calls.length - 1][0] as NodeApi<Layer>[];
}

describe("rangeSelection=session builds a live preview", () => {
  test("Shift+ArrowDown previews a range from the focused row and Shift-release commits", async () => {
    const onSelect = jest.fn();
    const { ref } = renderTree({ onSelect });
    const tree = ref.current!;
    await focusNode(tree, "a-1");
    onSelect.mockClear();

    await press(treeEl(), "ArrowDown", { shiftKey: true });
    await press(treeEl(), "ArrowDown", { shiftKey: true });

    expect(selectedIds(tree)).toEqual(["a-1", "a-2", "a-3"]);
    expect(focusedId(tree)).toBe("a-3");
    // One onSelect per logical change (two moves), no second notification for
    // the commit itself.
    expect(onSelect).toHaveBeenCalledTimes(2);

    await release(treeEl(), "Shift");
    expect(tree.isRangeSessionActive).toBe(false);
    expect(onSelect).toHaveBeenCalledTimes(2);
    expect(selectedIds(tree)).toEqual(["a-1", "a-2", "a-3"]);
  });

  test("shrinking the range only removes the rows this round added", async () => {
    const { ref } = renderTree();
    const tree = ref.current!;
    // Pre-select an unrelated row so the snapshot has something outside the
    // range, then move focus to where the range starts.
    await act(async () => tree.selectMulti("b-2"));
    await focusNode(tree, "c-2");

    await press(treeEl(), "ArrowDown", { shiftKey: true });
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    expect(selectedIds(tree)).toEqual(["b-2", "c-2", "c-3", "c-4", "c-5"]);

    // Reverse back to the anchor: the rows this round added are removed and
    // the pre-existing b-2 survives.
    for (let i = 0; i < 3; i++) await press(treeEl(), "ArrowUp", { shiftKey: true });
    expect(selectedIds(tree)).toEqual(["b-2", "c-2"]);

    // One step past the anchor grows the range the other way.
    await press(treeEl(), "ArrowUp", { shiftKey: true });
    expect(selectedIds(tree)).toEqual(["b-2", "c-1", "c-2"]);

    await release(treeEl(), "Shift");
    expect(selectedIds(tree)).toEqual(["b-2", "c-1", "c-2"]);
  });

  test("disabled nodes are skipped by the range but selected nodes outside it survive", async () => {
    const data = makeData();
    data[3].disabled = true; // c-2
    const { ref } = renderTree({ data, disableSelect: "disabled" });
    const tree = ref.current!;
    // Select c-1 (outside the range) first.
    await focusNode(tree, "c-1");
    await act(async () => tree.select("c-1"));
    // Also make a disabled node selected so the "keep existing selection"
    // rule is exercised for a row the range would refuse to add.
    await act(async () => {
      // Bypass select()'s isSelectable guard the way an initial selection prop
      // would: write the id straight into the store.
      tree.setSelection({ ids: ["c-2"], anchor: "c-2", mostRecent: "c-2" });
    });
    await act(async () => tree.selectMulti("c-1"));
    await focusNode(tree, "b-2");
    expect(selectedIds(tree)).toEqual(["c-1", "c-2"]);

    // b-2 -> c-1 -> c-2: c-2 is disabled and never *added* by the range, but
    // its pre-existing selection survives.
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    expect(selectedIds(tree)).toEqual(["b-2", "c-1", "c-2"]);

    await release(treeEl(), "Shift");
    expect(selectedIds(tree)).toEqual(["b-2", "c-1", "c-2"]);
  });

  test("disabling multi selection prevents a session", async () => {
    const { ref } = renderTree({ disableMultiSelection: true });
    const tree = ref.current!;
    await focusNode(tree, "a-1");
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    expect(tree.isRangeSessionActive).toBe(false);
    expect(focusedId(tree)).toBe("a-2");
    expect(tree.selectedIds.size).toBe(0);
  });

  test("without rangeSelection the original Shift behavior is untouched", async () => {
    const ref = createRef<TreeApi<Layer> | undefined>();
    render(
      <Tree<Layer>
        ref={ref}
        data={makeData()}
        idAccessor={ID_ACCESSOR}
        childrenAccessor={CHILDREN_ACCESSOR}
        openByDefault
      />,
    );
    const tree = ref.current!;
    await focusNode(tree, "a-2");
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    expect(tree.isRangeSessionActive).toBe(false);
    // Legacy behavior: an unselected focused row reaches selectMulti(next), so
    // only the destination joins the selection.
    expect(selectedIds(tree)).toEqual(["a-3"]);
    expect(focusedId(tree)).toBe("a-3");
  });
});

describe("Escape and focus loss restore the pre-session state", () => {
  test("Escape restores the selection and focus captured before the first move", async () => {
    const { ref } = renderTree();
    const tree = ref.current!;
    await act(async () => tree.select("a-1"));
    await focusNode(tree, "a-1");

    await press(treeEl(), "ArrowDown", { shiftKey: true });
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    expect(selectedIds(tree)).toEqual(["a-1", "a-2", "a-3"]);
    expect(focusedId(tree)).toBe("a-3");

    await press(treeEl(), "Escape");
    expect(tree.isRangeSessionActive).toBe(false);
    expect(selectedIds(tree)).toEqual(["a-1"]);
    expect(focusedId(tree)).toBe("a-1");
  });

  test("focus leaving the tree restores logical focus but keeps DOM focus outside", async () => {
    const ref = createRef<TreeApi<Layer> | undefined>();
    render(
      <>
        <button data-testid="outside">outside</button>
        <Tree<Layer> ref={ref} {...treeProps({ onSelect: jest.fn() })} />
      </>,
    );
    const tree = ref.current!;
    const treeContainer = screen.getByRole("tree");
    const outside = screen.getByTestId("outside");
    await focusNode(tree, "a-1");
    await press(treeContainer, "ArrowDown", { shiftKey: true });
    expect(focusedId(tree)).toBe("a-2");

    // Move DOM focus out of the tree while the blur handler runs, all inside
    // act so the session cancel's dispatch is accounted for.
    await act(async () => {
      outside.focus();
      fireEvent.blur(treeContainer, { relatedTarget: outside });
    });
    expect(tree.isRangeSessionActive).toBe(false);
    expect(focusedId(tree)).toBe("a-1");
    expect(selectedIds(tree)).toEqual([]);
    expect(tree.hasFocus).toBe(false);
    expect(document.activeElement).toBe(outside);
  });

  test("Escape inside a nested input is not taken over by the tree", async () => {
    const ref = createRef<TreeApi<Layer> | undefined>();
    render(
      <Tree<Layer> ref={ref} {...treeProps()}>
        {({ node, dragHandle }) => (
          <div ref={dragHandle}>
            <input aria-label={`input-${node.id}`} />
            {node.data.name}
          </div>
        )}
      </Tree>,
    );
    const tree = ref.current!;
    const treeContainer = screen.getByRole("tree");
    await focusNode(tree, "a-1");
    await press(treeContainer, "ArrowDown", { shiftKey: true });
    expect(tree.isRangeSessionActive).toBe(true);

    const input = screen.getByLabelText("input-a-2");
    input.focus();
    let escapeNotPrevented = true;
    await act(async () => {
      escapeNotPrevented = fireEvent.keyDown(input, { key: "Escape" });
      fireEvent.keyDown(input, { key: "ArrowDown", shiftKey: true });
      fireEvent.keyUp(input, { key: "Shift" });
    });
    expect(escapeNotPrevented).toBe(true);
    expect(tree.isRangeSessionActive).toBe(true);
    expect(focusedId(tree)).toBe("a-2");
    expect(document.activeElement).toBe(input);
  });

  test("Escape and Shift inside a rename input are not taken over by the tree", async () => {
    const { ref } = renderTree({ onRename: () => {} });
    const tree = ref.current!;
    await focusNode(tree, "a-1");
    // A preview is open; Enter is an ordinary command, so it commits the preview
    // before starting the rename.
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    expect(tree.isRangeSessionActive).toBe(true);

    await press(treeEl(), "Enter");
    await act(async () => {
      await new Promise((resolve) => setTimeout(resolve, 20));
    });
    expect(tree.isEditing).toBe(true);
    const input = screen.queryByLabelText("rename-a-2");
    expect(input).not.toBeNull();

    // The tree ignores both keys while a rename is open, so the input keeps
    // them: Escape is not preventDefaulted and Shift does not commit anything.
    let escapeNotPrevented = true;
    await act(async () => {
      escapeNotPrevented = fireEvent.keyDown(input!, { key: "Shift", shiftKey: true });
      fireEvent.keyUp(input!, { key: "Shift" });
      escapeNotPrevented = fireEvent.keyDown(input!, { key: "Escape" }) && escapeNotPrevented;
    });
    expect(escapeNotPrevented).toBe(true);
    expect(tree.isEditing).toBe(true);
    expect(tree.isRangeSessionActive).toBe(false);
  });
});

describe("data updates while a preview is open", () => {
  test("a reorder between Shift moves is followed by identity, not old row index", async () => {
    const { ref, view } = renderTree();
    const tree = ref.current!;
    await focusNode(tree, "c-1");
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    expect(selectedIds(tree)).toEqual(["c-1", "c-2"]);

    // The app pushes a new tree with c-4 inserted before c-3.
    const reordered = makeData();
    reordered.splice(2, 5, { uuid: "c-1", name: "C one" }, { uuid: "c-2", name: "C two" }, { uuid: "c-4", name: "C four" }, { uuid: "c-3", name: "C three" }, { uuid: "c-5", name: "C five" });
    await act(async () => {
      view.rerender(<Tree<Layer> ref={ref} {...treeProps({ data: reordered })}>
        {({ node, dragHandle }) => (
          <div ref={dragHandle} data-testid={`row-${node.id}`}>
            {node.data.name}
          </div>
        )}
      </Tree>);
    });

    // The endpoint c-2 is still the endpoint, and the preview is unchanged.
    expect(selectedIds(tree)).toEqual(["c-1", "c-2"]);
    expect(focusedId(tree)).toBe("c-2");

    // Walking the new order includes the inserted c-4; the range follows the
    // identities the user passed through, not the old row numbers.
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    expect(selectedIds(tree)).toEqual(["c-1", "c-2", "c-3", "c-4"]);
    expect(focusedId(tree)).toBe("c-3");
    await release(treeEl(), "Shift");
    expect(selectedIds(tree)).toEqual(["c-1", "c-2", "c-3", "c-4"]);
  });

  test("a collapsed folder hides the anchor but it is recognized on re-expand", async () => {
    const { ref } = renderTree();
    const tree = ref.current!;
    await focusNode(tree, "a-2");

    // Collapse the group containing the anchor, then extend down: the hidden
    // anchor projects onto the group row.
    await act(async () => tree.close("group-a"));
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    expect(tree.isRangeSessionActive).toBe(true);
    expect(selectedIds(tree)).toEqual(["group-a", "group-b"]);
    expect(focusedId(tree)).toBe("group-b");

    // Re-expand and move back up: the stored anchor identity is visible again,
    // so the range is computed from a-2, not from the projected group row.
    await act(async () => tree.open("group-a"));
    await press(treeEl(), "ArrowUp", { shiftKey: true });
    expect(selectedIds(tree)).toEqual(["a-2", "a-3"]);
    expect(focusedId(tree)).toBe("a-3");
    await release(treeEl(), "Shift");
  });

  test("a collapsed endpoint projects to its ancestor and is recovered on re-expand", async () => {
    const { ref } = renderTree();
    const tree = ref.current!;
    await focusNode(tree, "group-b");
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    expect(selectedIds(tree)).toEqual(["b-1", "b-2", "group-b"]);
    expect(focusedId(tree)).toBe("b-2");

    // Collapsing the endpoint's folder reconciles without another keypress:
    // b-2 projects onto group-b.
    await act(async () => tree.close("group-b"));
    expect(selectedIds(tree)).toEqual(["group-b"]);
    expect(focusedId(tree)).toBe("group-b");

    // Re-expanding reconciles again and recognizes b-2.
    await act(async () => tree.open("group-b"));
    expect(selectedIds(tree)).toEqual(["b-1", "b-2", "group-b"]);
    expect(focusedId(tree)).toBe("b-2");
    await release(treeEl(), "Shift");
  });

  test("a deleted anchor cancels the preview and never restores the deleted node", async () => {
    const onSelect = jest.fn();
    const { ref, view } = renderTree({ onSelect });
    const tree = ref.current!;
    await act(async () => tree.select("a-1"));
    await focusNode(tree, "a-1");
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    expect(selectedIds(tree)).toEqual(["a-1", "a-2", "a-3"]);

    // Delete the anchor from the outside: it disappears from the next tree.
    const withoutAnchor = makeData();
    withoutAnchor[0].layers = withoutAnchor[0].layers!.filter((l) => l.uuid !== "a-1");
    onSelect.mockClear();
    await act(async () => {
      view.rerender(<Tree<Layer> ref={ref} {...treeProps({ data: withoutAnchor, onSelect })}>
        {({ node, dragHandle }) => (
          <div ref={dragHandle}>{node.data.name}</div>
        )}
      </Tree>);
    });

    expect(tree.isRangeSessionActive).toBe(false);
    // Only the surviving part of the pre-session snapshot comes back.
    expect(selectedIds(tree)).toEqual([]);
    expect(tree.isSelected("a-1")).toBe(false);
    // The deleted focus falls back to the first visible selectable row.
    expect(focusedId(tree)).toBe("group-a");
    expect(onSelect).toHaveBeenCalledTimes(1);
  });

  test("a deleted endpoint falls back to the anchor without ending the preview", async () => {
    const { ref, view } = renderTree();
    const tree = ref.current!;
    await focusNode(tree, "a-1");
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    expect(focusedId(tree)).toBe("a-3");

    const withoutEndpoint = makeData();
    withoutEndpoint[0].layers = withoutEndpoint[0].layers!.filter((l) => l.uuid !== "a-3");
    await act(async () => {
      view.rerender(<Tree<Layer> ref={ref} {...treeProps({ data: withoutEndpoint })}>
        {({ node, dragHandle }) => (
          <div ref={dragHandle}>{node.data.name}</div>
        )}
      </Tree>);
    });

    expect(tree.isRangeSessionActive).toBe(true);
    // Endpoint a-3 is gone: it falls back to the anchor, so only a-1 remains.
    expect(selectedIds(tree)).toEqual(["a-1"]);
    expect(focusedId(tree)).toBe("a-1");
    await release(treeEl(), "Shift");
  });

  test("the callback reports hidden pre-existing selections during the preview and on restore", async () => {
    const onSelect = jest.fn();
    const { ref } = renderTree({ onSelect });
    const tree = ref.current!;
    // Select c-1, add b-2, then collapse group-b so b-2 is only a hidden row.
    await act(async () => tree.select("c-1"));
    await act(async () => tree.selectMulti("b-2"));
    await act(async () => tree.close("group-b"));
    await focusNode(tree, "c-1");
    onSelect.mockClear();

    await press(treeEl(), "ArrowDown", { shiftKey: true });
    const previewed = latestSelectCall(onSelect);
    expect(previewed.map((n) => n.id).sort()).toEqual(["b-2", "c-1", "c-2"]);

    await press(treeEl(), "Escape");
    const restored = latestSelectCall(onSelect);
    expect(restored.map((n) => n.id).sort()).toEqual(["b-2", "c-1"]);
  });

  test("an external selection update wins over a preview and applies its value", async () => {
    const { ref, view } = renderTree();
    const tree = ref.current!;
    await focusNode(tree, "a-1");
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    expect(tree.isRangeSessionActive).toBe(true);

    await act(async () => {
      view.rerender(<Tree<Layer> ref={ref} {...treeProps({ selection: "c-1" })}>
        {({ node, dragHandle }) => (
          <div ref={dragHandle}>{node.data.name}</div>
        )}
      </Tree>);
    });

    expect(tree.isRangeSessionActive).toBe(false);
    expect(selectedIds(tree)).toEqual(["c-1"]);
  });

  test("changing the search cancels the preview before the new filter applies", async () => {
    const onSelect = jest.fn();
    const { ref, view } = renderTree({ onSelect });
    const tree = ref.current!;
    await act(async () => tree.select("a-1"));
    await focusNode(tree, "a-1");
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    expect(selectedIds(tree)).toEqual(["a-1", "a-2", "a-3"]);
    onSelect.mockClear();

    await act(async () => {
      view.rerender(<Tree<Layer> ref={ref} {...treeProps({ searchTerm: "C one", onSelect })}>
        {({ node, dragHandle }) => (
          <div ref={dragHandle}>{node.data.name}</div>
        )}
      </Tree>);
    });

    expect(tree.isRangeSessionActive).toBe(false);
    // The pre-session selection is restored, not the preview's extra rows.
    expect(selectedIds(tree)).toEqual(["a-1"]);
    // The restored focus a-1 is filtered out with no visible ancestor, so it
    // falls to the first visible row under the new filter.
    expect(focusedId(tree)).toBe("c-1");
    expect(onSelect).toHaveBeenCalled();
  });

  test("the session is per tree instance and never shared", async () => {
    const refA = createRef<TreeApi<Layer> | undefined>();
    const refB = createRef<TreeApi<Layer> | undefined>();
    render(
      <>
        <Tree<Layer> ref={refA} {...treeProps()} />
        <Tree<Layer> ref={refB} {...treeProps()} />
      </>,
    );
    const treeA = refA.current!;
    const treeB = refB.current!;
    const [elA, elB] = screen.getAllByRole("tree");
    await focusNode(treeA, "a-1");
    await press(elA, "ArrowDown", { shiftKey: true });
    expect(treeA.isRangeSessionActive).toBe(true);
    await press(elB, "ArrowDown", { shiftKey: true });
    expect(treeB.isRangeSessionActive).toBe(false);
    expect(treeB.selectedIds.size).toBe(0);
    await release(elA, "Shift");
    expect(treeA.isRangeSessionActive).toBe(false);
    expect(selectedIds(treeA)).toEqual(["a-1", "a-2"]);
  });

  test("unmounting mid-preview clears the session without calling onSelect", async () => {
    const onSelect = jest.fn();
    const { ref, view } = renderTree({ onSelect });
    const tree = ref.current!;
    await focusNode(tree, "a-1");
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    onSelect.mockClear();
    view.unmount();
    expect(tree.isRangeSessionActive).toBe(false);
    expect(onSelect).not.toHaveBeenCalled();
  });
});

describe("virtualized window", () => {
  const LONG = Array.from({ length: 200 }, (_, i) => ({
    uuid: `n-${i}`,
    name: `Node ${i}`,
  }));

  test("an endpoint that leaves the virtual window is highlighted when scrolled back into view", async () => {
    const { ref, view } = renderTree({ data: LONG, height: 120, rowHeight: 24 });
    const tree = ref.current!;
    const el = screen.getByRole("tree");
    await focusNode(tree, "n-0");
    await press(el, "ArrowDown", { shiftKey: true });
    await press(el, "ArrowDown", { shiftKey: true });
    expect(selectedIds(tree)).toEqual(["n-0", "n-1", "n-2"]);

    // Walk the endpoint far beyond the five rendered rows.
    for (let i = 3; i <= 150; i++) {
      await press(el, "ArrowDown", { shiftKey: true });
    }
    expect(focusedId(tree)).toBe("n-150");
    expect(tree.selectedIds.size).toBe(151);
    await release(el, "Shift");
    // Let the commit's scroll settle before driving the viewport by hand.
    await act(async () => {
      await new Promise((resolve) => setTimeout(resolve, 30));
    });

    const rows = () =>
      Array.from(document.querySelectorAll<HTMLElement>('[role="treeitem"]'));
    const rowFor = (id: string) =>
      (screen.queryByTestId(`row-${id}`)?.closest('[role="treeitem"]') ?? undefined) as
        | HTMLElement
        | undefined;
    const selectedRows = () =>
      rows().filter((row) => row.getAttribute("aria-selected") === "true");

    // Scroll directly to the endpoint (jsdom does not dispatch a scroll event
    // for react-window's own scrollToItem).
    await act(async () => {
      tree.list.current!.scrollTo(150 * 24);
    });
    // The endpoint's row is rendered and highlighted after returning to view.
    const endpointRow = rowFor("n-150");
    expect(endpointRow?.getAttribute("aria-selected")).toBe("true");

    // Scroll the window far away so the endpoint leaves the rendered range; the
    // logical selection is unaffected, and rendered rows are still highlighted
    // from the same selection set.
    await act(async () => {
      tree.list.current!.scrollTo(0);
    });
    expect(rowFor("n-150")).toBeUndefined();
    expect(tree.isSelected("n-150")).toBe(true);
    expect(selectedRows().length).toBeGreaterThan(0);
    for (const row of selectedRows()) {
      const id = row.querySelector("[data-testid]")?.getAttribute("data-testid")!.slice(4);
      expect(tree.isSelected(id)).toBe(true);
    }

    // Scroll back: the endpoint returns with the correct highlight.
    await act(async () => {
      tree.list.current!.scrollTo(150 * 24);
    });
    expect(rowFor("n-150")?.getAttribute("aria-selected")).toBe("true");
    expect(tree.selectedIds.size).toBe(151);

    // Now open a fresh preview, scroll the endpoint out of view, and reload the
    // tree while it is off-screen. The structural update re-derives the range
    // and a new Shift keypress resumes from the endpoint once it is visible.
    await focusNode(tree, "n-0");
    await press(el, "ArrowDown", { shiftKey: true });
    await press(el, "ArrowDown", { shiftKey: true });
    for (let i = 3; i <= 150; i++) {
      await press(el, "ArrowDown", { shiftKey: true });
    }
    expect(tree.isRangeSessionActive).toBe(true);
    expect(focusedId(tree)).toBe("n-150");

    const reloaded = LONG.map((node) => ({ ...node }));
    await act(async () => {
      view.rerender(<Tree<Layer> ref={ref} {...treeProps({ data: reloaded })}>
        {({ node, dragHandle }) => (
          <div ref={dragHandle} data-testid={`row-${node.id}`}>
            {node.data.name}
          </div>
        )}
      </Tree>);
    });
    // The preview was reconciled against the new tree without a keypress.
    expect(tree.isRangeSessionActive).toBe(true);
    expect(focusedId(tree)).toBe("n-150");
    expect(tree.selectedIds.size).toBe(151);

    // Scroll to the endpoint: it is visible and highlighted, and the next
    // Shift move continues from it rather than from a stale index.
    await act(async () => {
      tree.list.current!.scrollTo(150 * 24);
    });
    expect(rowFor("n-150")?.getAttribute("aria-selected")).toBe("true");
    await press(el, "ArrowDown", { shiftKey: true });
    expect(focusedId(tree)).toBe("n-151");
    expect(tree.isSelected("n-151")).toBe(true);
    await release(el, "Shift");

    view.unmount();
  });
});

describe("normal actions inside a preview", () => {
  test("a plain click commits the preview before selecting the clicked row", async () => {
    const { ref } = renderTree();
    const tree = ref.current!;
    await focusNode(tree, "a-1");
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    expect(tree.isRangeSessionActive).toBe(true);

    await act(async () => {
      fireEvent.click(screen.getByTestId("row-c-1"));
    });
    expect(tree.isRangeSessionActive).toBe(false);
    expect(selectedIds(tree)).toEqual(["c-1"]);
    expect(focusedId(tree)).toBe("c-1");
  });

  test("a public selection API call commits the preview then runs", async () => {
    const { ref } = renderTree();
    const tree = ref.current!;
    await focusNode(tree, "a-1");
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    expect(tree.isRangeSessionActive).toBe(true);

    await act(async () => {
      tree.select("c-2");
    });
    expect(tree.isRangeSessionActive).toBe(false);
    expect(selectedIds(tree)).toEqual(["c-2"]);
  });

  test("a non-Shift arrow commits the preview before moving focus", async () => {
    const { ref } = renderTree();
    const tree = ref.current!;
    await focusNode(tree, "a-1");
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    await press(treeEl(), "ArrowDown", { shiftKey: true });
    expect(selectedIds(tree)).toEqual(["a-1", "a-2", "a-3"]);
    expect(focusedId(tree)).toBe("a-3");

    await press(treeEl(), "ArrowDown");
    expect(tree.isRangeSessionActive).toBe(false);
    expect(selectedIds(tree)).toEqual(["a-1", "a-2", "a-3"]);
    expect(focusedId(tree)).toBe("group-b");
  });
});
