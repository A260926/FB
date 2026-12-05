import { describe, it, expect, vi } from "vitest";
import { useState, useRef, useEffect, type ReactNode } from "react";
import { VList, type VListProps } from "./VList.js";
import { Virtualizer } from "./Virtualizer.js";
import { setupResizeJsDom } from "../../spec/jsdom/dom.js";
import { render } from "../../spec/jsdom/react.js";
import { delay } from "../../spec/utils.js";

const ITEM_HEIGHT = 50;
const ITEM_WIDTH = 100;
const VIEWPORT_HEIGHT = ITEM_HEIGHT * 10;

setupResizeJsDom({
  itemSize: { width: ITEM_WIDTH, height: ITEM_HEIGHT },
  viewportSize: { width: ITEM_WIDTH, height: VIEWPORT_HEIGHT },
});

// Focus follows the DOM's insertion order, matching the real browser enough
// for jsdom, while every test still asserts `document.activeElement`.
// jsdom does not implement Tab, so this emulates the browser for the cases
// where our handler did not (and must not) take over.
const TABBABLE_SELECTOR = [
  "input:not([type=hidden])",
  "select",
  "textarea",
  "button",
  "a[href]",
  "[tabindex='0']",
  "[contenteditable]",
].join(",");

const getTabbables = (): HTMLElement[] =>
  Array.from(document.querySelectorAll<HTMLElement>(TABBABLE_SELECTOR)).filter(
    (el) => !(el as HTMLInputElement).disabled && el.getClientRects,
  );

const tabOn = (el: HTMLElement, shiftKey = false) => {
  const ev = new KeyboardEvent("keydown", {
    key: "Tab",
    shiftKey,
    bubbles: true,
    cancelable: true,
  });
  el.dispatchEvent(ev);
  if (!ev.defaultPrevented) {
    const tabbables = getTabbables();
    const index = tabbables.indexOf(el);
    const next = tabbables[index + (shiftKey ? -1 : 1)];
    if (next) {
      next.focus();
      return next;
    }
  }
  return document.activeElement as HTMLElement | null;
};

const pressEscape = (target: Element) => {
  target.dispatchEvent(
    new KeyboardEvent("keydown", {
      key: "Escape",
      bubbles: true,
      cancelable: true,
    }),
  );
};

const getRowEl = (id: string) => {
  const row = document.querySelector<HTMLElement>(`[data-row="${id}"]`);
  return row!;
};

const getInput = (row: HTMLElement, field = "input") =>
  row?.querySelector<HTMLInputElement>(`[data-field="${field}"]`) ??
  row?.querySelector<HTMLInputElement>("input")!;

// Wait until the microtask-driven measurement and rerenders settle.
const settle = async () => {
  for (let i = 0; i < 5; i++) {
    vi.runAllTicks();
    await delay(20);
  }
};

const MAX_MOUNTED = 24;

const countMountedRows = (list: HTMLElement) =>
  list.querySelectorAll("[data-row]").length;

/**
 * A long settings page with a shortcut input and a reset button per row.
 * `enabled` decides whether a row is logically enabled, and `withInput`
 * removes the input to simulate a row that actually has no focusable control.
 */
const ShortcutList = ({
  ids,
  enabled = () => true,
  withInput = () => true,
  withButton = () => true,
  listProps,
}: {
  ids: string[];
  enabled?: (id: string) => boolean;
  withInput?: (id: string) => boolean;
  withButton?: (id: string) => boolean;
  listProps?: Partial<VListProps>;
}) => {
  const [value, setValue] = useState<Record<string, string>>({});
  // A stable reader over the latest props, so the config object passed to
  // VList does not change on every render and does not create a render loop.
  const sourceRef = useRef({
    ids,
    enabled,
  });
  useEffect(() => {
    sourceRef.current = { ids, enabled };
  });
  return (
    <VList
      {...listProps}
      className="vlist"
      style={{ height: VIEWPORT_HEIGHT, width: ITEM_WIDTH }}
      tabNavigation={{
        isRowEnabled: (index: number) =>
          index >= 0 &&
          index < sourceRef.current.ids.length &&
          sourceRef.current.enabled(sourceRef.current.ids[index]!),
      }}
    >
      {ids.map((id) => (
        <div key={id} data-row={id} style={{ height: ITEM_HEIGHT }}>
          {withInput(id) && (
            <input
              data-field="input"
              data-id={`input-${id}`}
              value={value[id] ?? ""}
              onChange={(ev) =>
                setValue((v) => ({ ...v, [id]: ev.target.value }))
              }
            />
          )}
          {withButton(id) && (
            <button
              data-id={`reset-${id}`}
              onClick={() => setValue((v) => ({ ...v, [id]: "" }))}
            >
              reset
            </button>
          )}
        </div>
      ))}
    </VList>
  );
};

/**
 * Shared list used by most tests: 150 rows with a shortcut input and a reset
 * button, plus a button before and after the list to verify leaving it.
 */
const Harness = ({
  ids,
  enabled,
  withInput,
  withButton,
  listProps,
}: {
  ids: string[];
  enabled?: (id: string) => boolean;
  withInput?: (id: string) => boolean;
  withButton?: (id: string) => boolean;
  listProps?: Partial<VListProps>;
}) => {
  const [before] = useState<ReactNode>(
    <button data-id="before">before</button>,
  );
  return (
    <div>
      {before}
      <ShortcutList
        ids={ids}
        enabled={enabled}
        withInput={withInput}
        withButton={withButton}
        listProps={listProps}
      />
      <button data-id="after">after</button>
    </div>
  );
};

const makeIds = (n: number) => Array.from({ length: n }, (_, i) => `r${i}`);

describe("tabNavigation", () => {
  describe("contract", () => {
    it("should mount only the rendered range plus the focused row by default", async () => {
      const ids = makeIds(100);
      const { container } = await render(
        <VList
          className="vlist"
          style={{ height: VIEWPORT_HEIGHT, width: ITEM_WIDTH }}
        >
          {ids.map((id) => (
            <div key={id} data-row={id} style={{ height: ITEM_HEIGHT }}>
              <input />
            </div>
          ))}
        </VList>,
      );
      const list = container.querySelector<HTMLElement>(".vlist")!;
      await settle();
      list.scrollTop = ITEM_HEIGHT * 50;
      list.dispatchEvent(new Event("scroll"));
      await settle();
      const input = getInput(getRowEl("r50"));
      input.focus();
      await settle();
      expect(document.activeElement).toBe(input);
      list.scrollTop = ITEM_HEIGHT * 80;
      list.dispatchEvent(new Event("scroll"));
      await settle();
      // Without tabNavigation the focused row is released with the window.
      expect(input.isConnected).toBe(false);
      expect(countMountedRows(list)).toBeLessThanOrEqual(MAX_MOUNTED);
    });

    it("should keep the same configuration shape on Virtualizer", async () => {
      const ids = makeIds(20);
      await render(
        <div style={{ overflowY: "auto", height: VIEWPORT_HEIGHT }}>
          <Virtualizer
            data={ids}
            tabNavigation={{ isRowEnabled: (i) => i % 2 === 0 }}
          >
            {(id) => (
              <div key={id} data-row={id} style={{ height: ITEM_HEIGHT }}>
                <input data-field="input" />
              </div>
            )}
          </Virtualizer>
        </div>,
      );
      await settle();
      const first = getRowEl("r0");
      const input = getInput(first);
      input.focus();
      tabOn(input);
      await settle();
      // r1 is disabled, so the handoff lands on r2.
      expect(document.activeElement).toBe(getInput(getRowEl("r2")));
    });
  });

  describe("forward and backward across the window", () => {
    it("should scroll and focus across the virtual window in both directions", async () => {
      const ids = makeIds(100);
      const { container } = await render(<Harness ids={ids} />);
      const list = container.querySelector<HTMLElement>(".vlist")!;
      await settle();

      // Tab leaves the first control of a row, going to its own reset button.
      const firstInput = getInput(getRowEl("r0"));
      firstInput.focus();
      tabOn(firstInput);
      expect(document.activeElement).toBe(
        getRowEl("r0").querySelector("button"),
      );

      // Tab leaves the last control and hands off to the next row's input.
      // Rows beyond the window are unmounted, so this exercises the scroll.
      // Each row has two controls, so 20 tabs from r0's reset reach r10's reset.
      for (let i = 0; i < 20; i++) {
        tabOn(document.activeElement as HTMLElement);
        await settle();
      }
      expect(document.activeElement).toBe(
        getRowEl("r10").querySelector("button"),
      );
      expect(list.querySelector('[data-row="r10"]')).toBeTruthy();
      // Only the visible range plus the focused row and the target are mounted.
      expect(countMountedRows(list)).toBeLessThanOrEqual(MAX_MOUNTED);

      // Backwards from the last control of a row lands on the previous row's
      // last control (the reset button). 10 steps back from r10's reset.
      for (let i = 0; i < 10; i++) {
        tabOn(document.activeElement as HTMLElement, true);
        await settle();
      }
      expect(document.activeElement).toBe(
        getRowEl("r5").querySelector("button"),
      );
    });

    it("should keep the DOM instance and its input while it is out of the window", async () => {
      const ids = makeIds(100);
      const { container } = await render(<Harness ids={ids} />);
      const list = container.querySelector<HTMLElement>(".vlist")!;
      await settle();

      const input = getInput(getRowEl("r2"));
      input.value = "hello";
      input.setSelectionRange(2, 4);
      input.focus();
      expect(document.activeElement).toBe(input);

      // Move far away by scrolling the container directly.
      list.scrollTop = ITEM_HEIGHT * 50;
      list.dispatchEvent(new Event("scroll"));
      await settle();

      // Exactly one extra row (the focused one) is kept, and it is still
      // mounted far outside the rendered range.
      expect(input.isConnected).toBe(true);
      expect(getRowEl("r2").contains(input)).toBe(true);
      expect(input.value).toBe("hello");
      expect(input.selectionStart).toBe(2);
      expect(input.selectionEnd).toBe(4);
      expect(document.activeElement).toBe(input);
      // The focused row stays mounted while the window is far away, and the
      // list is not fully mounted to achieve it.
      expect(list.querySelector('[data-row="r2"]')).toBeTruthy();
      expect(countMountedRows(list)).toBeLessThanOrEqual(MAX_MOUNTED);
    });
  });

  describe("rapid Tab", () => {
    it("should accumulate the logical target without focusing the rows passed through", async () => {
      const ids = makeIds(100);
      await render(<Harness ids={ids} />);
      await settle();
      const input = getInput(getRowEl("r0"));
      input.focus();
      tabOn(input); // reset of r0
      expect(document.activeElement).toBe(
        getRowEl("r0").querySelector("button"),
      );

      // Three fast Tab presses without waiting for the mount: r1, r2, r3.
      let active = document.activeElement as HTMLElement;
      active = tabOn(active)!;
      active = tabOn(active)!;
      active = tabOn(active)!;
      await settle();

      // The focus goes directly to the final logical target, never r1 or r2.
      expect(document.activeElement).toBe(getInput(getRowEl("r3")));
    });
  });

  describe("rows without controls and disabled rows", () => {
    it("should skip an empty row and a disabled row", async () => {
      const ids = makeIds(20);
      await render(
        <Harness
          ids={ids}
          enabled={(id) => id !== "r1"}
          withInput={(id) => id !== "r2"}
        />,
      );
      await settle();
      const input = getInput(getRowEl("r0"));
      input.focus();
      tabOn(input); // r0 reset
      tabOn(document.activeElement as HTMLElement);
      await settle();
      // r1 is disabled and r2 has only a reset button but is a row with a
      // focusable control, so the handoff goes to the reset button of r2.
      expect(document.activeElement).toBe(
        getRowEl("r2").querySelector("button"),
      );
    });

    it("should continue searching past a row that actually has no control", async () => {
      const ids = makeIds(20);
      await render(
        <Harness
          ids={ids}
          withInput={(id) => id !== "r2"}
          withButton={(id) => id !== "r2"}
        />,
      );
      await settle();
      // Start from the last control of r1, whose next logical row (r2)
      // actually has no focusable control.
      const input = getInput(getRowEl("r1"));
      input.focus();
      tabOn(input); // r1 reset
      tabOn(document.activeElement as HTMLElement);
      await settle();
      expect(document.activeElement).toBe(getInput(getRowEl("r3")));
    });
  });

  describe("key reorder and deletion", () => {
    it("should track the focused row by key after prepending", async () => {
      const initial = makeIds(100);
      const { rerender, container } = await render(<Harness ids={initial} />);
      const list = container.querySelector<HTMLElement>(".vlist")!;
      await settle();

      const input = getInput(getRowEl("r0"));
      input.focus();
      const before = input;

      // Prepend a row; indexes shift, but the key must keep the instance.
      const ids = ["new", ...initial];
      rerender(<Harness ids={ids} />);
      await settle();

      const sameRow = getRowEl("r0");
      expect(sameRow.contains(before)).toBe(true);
      expect(before.isConnected).toBe(true);
      expect(document.activeElement).toBe(before);
      expect(countMountedRows(list)).toBeLessThanOrEqual(MAX_MOUNTED);
    });

    it("should not keep the wrong row after reordering by index", async () => {
      const initial = makeIds(100);
      const { rerender } = await render(<Harness ids={initial} />);
      await settle();
      const input = getInput(getRowEl("r0"));
      input.focus();

      // Move r0 to a different position. The same instance must follow its
      // key, not the old index.
      const ids = ["r1", "r0", ...initial.slice(2)];
      rerender(<Harness ids={ids} />);
      await settle();
      expect(getRowEl("r0").contains(input)).toBe(true);
      expect(document.activeElement).toBe(input);
    });

    it("should hand the focus to the origin row's first control after the target is deleted", async () => {
      const ids = makeIds(20);
      const { rerender } = await render(<Harness ids={ids} />);
      await settle();
      const input = getInput(getRowEl("r0"));
      input.focus();
      // Leave the input (handoff to r1) but remove r1 before it mounts.
      let removed = false;
      const removeTarget = () => {
        if (removed) return;
        removed = true;
        rerender(<Harness ids={ids.filter((id) => id !== "r1")} />);
      };
      // Put the rerender in the next microtask so the handoff is pending.
      tabOn(input);
      void Promise.resolve().then(removeTarget);
      await settle();
      // Nothing to hand off to; the focus stays where it was.
      expect(getRowEl("r0").contains(document.activeElement!)).toBe(true);
    });

    it("should keep the accumulated steps when the target is deleted", async () => {
      const ids = makeIds(20);
      const { rerender } = await render(<Harness ids={ids} />);
      await settle();
      const input = getInput(getRowEl("r0"));
      input.focus();
      tabOn(input); // r0 reset
      // Accumulate three logical steps to r3, then delete r3 before the
      // handoff completes.
      let active = document.activeElement as HTMLElement;
      active = tabOn(active)!;
      active = tabOn(active)!;
      active = tabOn(active)!;
      rerender(<Harness ids={ids.filter((id) => id !== "r3")} />);
      await settle();
      // The target is re-searched from the origin with the same step count,
      // in the latest order: 3 enabled rows after r0 is now r4 (the deleted
      // r3 no longer occupies a step).
      expect(document.activeElement).toBe(getInput(getRowEl("r4")));
    });

    it("should fall back to the list container when the focused row is deleted", async () => {
      const ids = makeIds(20);
      const { rerender } = await render(<Harness ids={ids} />);
      await settle();
      const input = getInput(getRowEl("r0"));
      input.focus();
      expect(document.activeElement).toBe(input);
      // Delete the whole focused row. The focus must not be lost to the body
      // silently; it is given to the list container instead.
      rerender(<Harness ids={ids.filter((id) => id !== "r0")} />);
      await settle();
      expect(document.activeElement).not.toBe(document.body);
      expect(document.activeElement).not.toBe(input);
      // The container carrying the surviving focus contains the remaining rows.
      const active = document.activeElement as HTMLElement;
      expect(active.contains(getRowEl("r1"))).toBe(true);
    });
  });

  describe("empty list", () => {
    it("should give the focus to the container when the list becomes empty", async () => {
      const ids = makeIds(20);
      const { rerender } = await render(<Harness ids={ids} />);
      await settle();
      const input = getInput(getRowEl("r0"));
      input.focus();
      rerender(<Harness ids={[]} />);
      await settle();
      expect(document.activeElement).not.toBe(document.body);
      expect(
        (document.activeElement as HTMLElement).classList.contains("vlist"),
      ).toBe(true);
    });
  });

  describe("focus cancellation", () => {
    it("should release the pending target when focus moves elsewhere", async () => {
      const ids = makeIds(100);
      await render(<Harness ids={ids} />);
      await settle();
      const input = getInput(getRowEl("r0"));
      input.focus();
      tabOn(input); // r0 reset
      // Start a handoff to the next row, then move the focus elsewhere before
      // the target mounts. Moving the focus invalidates the old handoff.
      tabOn(document.activeElement as HTMLElement);
      (document.querySelector('[data-id="after"]') as HTMLElement).focus();
      await settle();
      expect(document.activeElement).toBe(
        document.querySelector('[data-id="after"]'),
      );
    });

    it("should cancel the handoff on Escape", async () => {
      const ids = makeIds(100);
      await render(<Harness ids={ids} />);
      await settle();
      const input = getInput(getRowEl("r0"));
      input.focus();
      tabOn(input);
      const active = document.activeElement!;
      tabOn(active as HTMLElement); // pending handoff to r1's input
      pressEscape(active);
      (document.querySelector('[data-id="after"]') as HTMLElement).focus();
      await settle();
      expect(document.activeElement).toBe(
        document.querySelector('[data-id="after"]'),
      );
    });
  });

  describe("leaving the list at the edges", () => {
    it("should leave to the button after the list and never trap the focus", async () => {
      const ids = makeIds(100);
      const { container } = await render(<Harness ids={ids} />);
      const list = container.querySelector<HTMLElement>(".vlist")!;
      await settle();
      // Jump to the last row and its reset button.
      list.scrollTop = ITEM_HEIGHT * 90;
      list.dispatchEvent(new Event("scroll"));
      await settle();
      const lastInput = getInput(getRowEl("r99"));
      lastInput.focus();
      tabOn(lastInput); // reset of r99
      tabOn(document.activeElement as HTMLElement);
      await settle();
      expect(document.activeElement).toBe(
        document.querySelector('[data-id="after"]'),
      );
    });

    it("should leave to the button before the list with Shift+Tab", async () => {
      const ids = makeIds(100);
      await render(<Harness ids={ids} />);
      await settle();
      const firstInput = getInput(getRowEl("r0"));
      firstInput.focus();
      tabOn(firstInput, true);
      await settle();
      expect(document.activeElement).toBe(
        document.querySelector('[data-id="before"]'),
      );
    });

    it("should still leave the list when all rows are disabled", async () => {
      const ids = makeIds(30);
      await render(<Harness ids={ids} enabled={() => false} />);
      await settle();
      const firstInput = getInput(getRowEl("r0"));
      firstInput.focus();
      tabOn(firstInput);
      tabOn(document.activeElement as HTMLElement);
      await settle();
      expect(document.activeElement).toBe(
        document.querySelector('[data-id="after"]'),
      );
    });
  });

  describe("late variable measurement", () => {
    it("should still focus the target after rows get taller than estimated", async () => {
      const ids = makeIds(100);
      const { container } = await render(<Harness ids={ids} />);
      const list = container.querySelector<HTMLElement>(".vlist")!;
      await settle();
      // Grow every visible row after mount; the store will re-measure.
      for (const row of list.querySelectorAll<HTMLElement>("[data-row]")) {
        row.style.height = `${ITEM_HEIGHT * 3}px`;
      }
      await settle();
      const input = getInput(getRowEl("r0"));
      input.focus();
      tabOn(input);
      tabOn(document.activeElement as HTMLElement);
      await settle();
      // The estimate changed the offset of r1, but it is still the logical
      // next row.
      expect(document.activeElement).toBe(getInput(getRowEl("r1")));
    });

    it("should hand off across an off-window row whose size is measured late", async () => {
      const ids = makeIds(100);
      const { container } = await render(<Harness ids={ids} />);
      const list = container.querySelector<HTMLElement>(".vlist")!;
      await settle();

      // Start from the last control of the last mounted row, so the target
      // is outside the current window and is measured only after mounting.
      const visible = Array.from(
        list.querySelectorAll<HTMLElement>("[data-row]"),
      );
      const lastRow = visible[visible.length - 1]!;
      const lastRowId = lastRow.getAttribute("data-row")!;
      const index = Number(lastRowId.slice(1));
      const reset = lastRow.querySelector<HTMLElement>("button")!;
      reset.focus();
      tabOn(reset);
      await settle();

      const targetRow = getRowEl(`${ids[index + 1]}`);
      // The target's real height is larger than the estimate.
      targetRow.style.height = `${ITEM_HEIGHT * 4}px`;
      await settle();
      expect(document.activeElement).toBe(getInput(targetRow));
    });

    it("should scroll backwards to an off-window previous row", async () => {
      const ids = makeIds(100);
      const { container } = await render(<Harness ids={ids} />);
      const list = container.querySelector<HTMLElement>(".vlist")!;
      await settle();
      // Move into the middle, then Shift+Tab out of the first control of
      // the first mounted row, targeting the previous row outside the window.
      list.scrollTop = ITEM_HEIGHT * 40;
      list.dispatchEvent(new Event("scroll"));
      await settle();
      const visible = Array.from(
        list.querySelectorAll<HTMLElement>("[data-row]"),
      );
      const firstRowId = visible[0]!.getAttribute("data-row")!;
      const firstRowIndex = Number(firstRowId.slice(1));
      const firstInput = getInput(visible[0]!);
      firstInput.focus();
      tabOn(firstInput, true);
      await settle();
      expect(document.activeElement).toBe(
        getRowEl(`${ids[firstRowIndex - 1]}`).querySelector("button"),
      );
    });
  });

  describe("handoff invalidation", () => {
    it("should invalidate the pending handoff on a wheel scroll", async () => {
      const ids = makeIds(100);
      const { container } = await render(<Harness ids={ids} />);
      const list = container.querySelector<HTMLElement>(".vlist")!;
      await settle();
      const input = getInput(getRowEl("r0"));
      input.focus();
      tabOn(input); // r0 reset
      tabOn(document.activeElement as HTMLElement); // pending handoff to r1
      list.dispatchEvent(new Event("wheel"));
      // Simulate the user scrolling to a different place.
      list.scrollTop = ITEM_HEIGHT * 60;
      list.dispatchEvent(new Event("scroll"));
      await settle();
      // The old handoff target must not steal the focus back.
      expect(document.activeElement).toBe(
        getRowEl("r0").querySelector("button"),
      );
    });

    it("should cancel the pending handoff on pointerdown outside the list", async () => {
      const ids = makeIds(100);
      await render(<Harness ids={ids} />);
      await settle();
      const input = getInput(getRowEl("r0"));
      input.focus();
      tabOn(input);
      const active = document.activeElement!;
      tabOn(active as HTMLElement); // pending handoff
      document.body.dispatchEvent(new Event("pointerdown", { bubbles: true }));
      await settle();
      // Focus stays where it was; the pending target is released.
      expect(document.activeElement).toBe(active);
    });

    it("should keep the DOM of a row focused before the handoff", async () => {
      const ids = makeIds(100);
      await render(<Harness ids={ids} />);
      await settle();
      const input = getInput(getRowEl("r0"));
      input.value = "Ctrl+K";
      input.setSelectionRange(1, 3);
      input.focus();
      // Tab within the row keeps the browser behavior and the same input.
      tabOn(input);
      expect(input.value).toBe("Ctrl+K");
      expect(input.selectionStart).toBe(1);
      expect(input.selectionEnd).toBe(3);
      expect(input.isConnected).toBe(true);
    });
  });

  describe("unmount", () => {
    it("should stop listening and release every extra row", async () => {
      const ids = makeIds(100);
      const { unmount } = await render(<Harness ids={ids} />);
      await settle();
      const input = getInput(getRowEl("r5"));
      input.focus();
      await settle();
      unmount();
      expect(input.isConnected).toBe(false);
      expect(document.activeElement).toBe(document.body);
    });

    it("should release the kept row when the config is turned off", async () => {
      const ids = makeIds(100);
      // Enable, focus a row, then rerender the same list without the config.
      const rows = ids.map((id) => (
        <div key={id} data-row={id} style={{ height: ITEM_HEIGHT }}>
          <input />
        </div>
      ));
      const { container, rerender } = await render(
        <VList
          className="vlist"
          tabNavigation
          style={{ height: VIEWPORT_HEIGHT, width: ITEM_WIDTH }}
        >
          {rows}
        </VList>,
      );
      const list = container.querySelector<HTMLElement>(".vlist")!;
      await settle();
      const input = getInput(getRowEl("r2"));
      input.focus();
      expect(document.activeElement).toBe(input);
      rerender(
        <VList
          className="vlist"
          style={{ height: VIEWPORT_HEIGHT, width: ITEM_WIDTH }}
        >
          {rows}
        </VList>,
      );
      await settle();
      list.scrollTop = ITEM_HEIGHT * 50;
      list.dispatchEvent(new Event("scroll"));
      await settle();
      expect(input.isConnected).toBe(false);
    });
  });
});
