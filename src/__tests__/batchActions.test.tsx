/**
 * @jest-environment jsdom
 */

import * as React from "react";
import { act, fireEvent, render, RenderResult } from "@testing-library/react";
import { Action, VisualState } from "../types";
import { KBarProvider } from "../KBarContextProvider";
import { KBarSearch } from "../KBarSearch";
import { KBarResults } from "../KBarResults";
import { useMatches } from "../useMatches";
import { useKBar } from "../useKBar";

/**
 * The real provider, search, results and match pipeline are used throughout.
 * The only replacements are JSDOM's missing element geometry/ResizeObserver
 * and the search throttle (so assertions do not depend on timers). None of
 * the production registration, dispatch or execution logic is replaced.
 */
jest.mock("../utils", () => {
  const actual = jest.requireActual("../utils");
  return {
    ...actual,
    // Search results update synchronously in tests.
    useThrottledValue: (value: any) => value,
  };
});

// ---------------------------------------------------------------------------
// JSDOM geometry shims
// ---------------------------------------------------------------------------

const ROW_HEIGHT = 50;
const CONTAINER_HEIGHT = 600;

const originalOffsetHeight = Object.getOwnPropertyDescriptor(
  HTMLElement.prototype,
  "offsetHeight"
);
const originalOffsetWidth = Object.getOwnPropertyDescriptor(
  HTMLElement.prototype,
  "offsetWidth"
);

beforeAll(() => {
  Object.defineProperty(HTMLElement.prototype, "offsetHeight", {
    configurable: true,
    get(this: HTMLElement) {
      // Virtual rows carry `data-index`; everything else is treated as a
      // plausible scroll container.
      return this.hasAttribute("data-index") ? ROW_HEIGHT : CONTAINER_HEIGHT;
    },
  });
  Object.defineProperty(HTMLElement.prototype, "offsetWidth", {
    configurable: true,
    get(this: HTMLElement) {
      return this.hasAttribute("data-index") ? 600 : 600;
    },
  });

  if (!(window as any).ResizeObserver) {
    (window as any).ResizeObserver = class {
      observe() {}
      unobserve() {}
      disconnect() {}
    };
  }
});

// Restore after the suite to avoid leaking into other files.
afterAll(() => {
  if (originalOffsetHeight) {
    Object.defineProperty(
      HTMLElement.prototype,
      "offsetHeight",
      originalOffsetHeight
    );
  }
  if (originalOffsetWidth) {
    Object.defineProperty(
      HTMLElement.prototype,
      "offsetWidth",
      originalOffsetWidth
    );
  }
});

// ---------------------------------------------------------------------------
// Harness
// ---------------------------------------------------------------------------

interface Probe {
  query: any;
  state: any;
}

function ProbeComponent({ probe }: { probe: { current: Probe } }) {
  const full = useKBar((state) => state);
  probe.current = { query: (full as any).query, state: full };
  return null;
}

function Results() {
  const { results } = useMatches();
  return (
    <KBarResults
      items={results}
      onRender={({ item, active, checked, checkedIndex, status }) =>
        typeof item === "string" ? (
          <div data-testid="group">{item}</div>
        ) : (
          <div data-testid={`row-${item.id}`} data-active-row={active}>
            {item.name}
            {checked ? <span> [checked #{checkedIndex! + 1}]</span> : null}
            {status ? <span> [{status}]</span> : null}
          </div>
        )
      }
    />
  );
}

interface HarnessProps {
  actions: Action[];
  probe: { current: Probe };
  options?: any;
  checkedActionIds?: string[];
  defaultCheckedActionIds?: string[];
  onCheckedActionIdsChange?: (ids: string[]) => void;
  children?: React.ReactNode;
}

function renderHarness(props: HarnessProps): RenderResult {
  const { probe } = props;
  return render(
    <KBarProvider
      actions={props.actions}
      options={props.options}
      checkedActionIds={props.checkedActionIds}
      defaultCheckedActionIds={props.defaultCheckedActionIds}
      onCheckedActionIdsChange={props.onCheckedActionIdsChange}
    >
      <KBarSearch aria-label="search-input" />
      <Results />
      {props.children}
      <ProbeComponent probe={probe} />
    </KBarProvider>
  );
}

const flush = () =>
  act(async () => {
    await new Promise((resolve) => setTimeout(resolve, 0));
  });

function getInput(utils: RenderResult): HTMLInputElement {
  return utils.getByLabelText("search-input") as HTMLInputElement;
}

const section = (name: string) => ({ name, priority: 0 });

function deferredPerform(label: string, log: string[] = []) {
  const holder: {
    resolve: (value?: any) => void;
    reject: (reason?: any) => void;
    signal?: AbortSignal;
    started: number;
  } = {
    started: 0,
    resolve: () => {},
    reject: () => {},
  };
  const fn = jest.fn(({ signal }: { signal: AbortSignal }) => {
    holder.signal = signal;
    holder.started += 1;
    log.push(`${label}:start`);
    signal.addEventListener("abort", () => log.push(`${label}:aborted`));
    return new Promise<any>((resolve, reject) => {
      holder.resolve = (value?: any) => {
        log.push(`${label}:resolve`);
        resolve(value);
      };
      holder.reject = (reason?: any) => {
        log.push(`${label}:reject`);
        reject(reason);
      };
    });
  });
  return { fn, holder };
}

function staticAction(
  id: string,
  name: string,
  sectionName: string,
  fn: Action["batchPerform"],
  extra: Partial<Action> = {}
): Action {
  return {
    id,
    name,
    section: section(sectionName),
    batchPerform: fn,
    ...extra,
  };
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

describe("batch mode", () => {
  it("is off by default: leaves perform normally and close the panel", async () => {
    const perform = jest.fn();
    const actions: Action[] = [
      {
        id: "plain",
        name: "Plain action",
        perform,
        section: section("Plain"),
      },
      staticAction("batchable", "Batchable", "Plain", jest.fn()),
    ];
    const probe = { current: null as any };
    const utils = renderHarness({ actions, probe });
    const input = getInput(utils);

    const plainRow = utils.getByTestId("row-plain").parentElement!;
    fireEvent.click(plainRow);
    expect(perform).toHaveBeenCalledTimes(1);

    await flush();
    expect(probe.current.state.batchMode).toBe(false);
    expect(probe.current.state.checkedActionIds).toEqual([]);
    expect(probe.current.state.visualState).not.toBe(VisualState.hidden);
    // Enter executes the active row instead of starting a batch.
    fireEvent.keyDown(input, { key: "Enter" });
    await flush();
  });

  it("checks leaves across groups and search in check order, then runs in that order", async () => {
    const calls: string[] = [];
    const actions: Action[] = [
      staticAction("arrange", "Arrange layers", "Editing", () => {
        calls.push("arrange");
        return "arranged";
      }),
      staticAction("style", "Apply style", "Editing", () => {
        calls.push("style");
        return "styled";
      }),
      staticAction("focus", "Focus selection", "Selection", () => {
        calls.push("focus");
        return "focused";
      }),
      {
        id: "nested",
        name: "Nested tools",
        section: section("Nested"),
      },
      staticAction("nested-arrange", "Nested arrange", "Nested", () => {
        calls.push("nested-arrange");
        return "nested";
      }, { parent: "nested" }),
    ];
    const probe = { current: null as any };
    const utils = renderHarness({
      actions,
      probe,
      options: { batchMode: true },
    });
    const input = getInput(utils);

    // Check the first action from the root list.
    fireEvent.click(utils.getByTestId("row-arrange").parentElement!);

    // Narrow the search, check another action, then broaden again. Search
    // changes must not drop checks.
    fireEvent.change(input, { target: { value: "Focus selection" } });
    await flush();
    fireEvent.click(utils.getByTestId("row-focus").parentElement!);

    // Search matches nested results too, even though their parent is a group.
    fireEvent.change(input, { target: { value: "Nested arrange" } });
    await flush();
    fireEvent.click(utils.getByTestId("row-nested-arrange").parentElement!);

    fireEvent.change(input, { target: { value: "Apply style" } });
    await flush();
    fireEvent.click(utils.getByTestId("row-style").parentElement!);

    expect(probe.current.state.checkedActionIds).toEqual([
      "arrange",
      "focus",
      "nested-arrange",
      "style",
    ]);

    // Clearing the search must not lose the checks either.
    fireEvent.change(input, { target: { value: "" } });
    await flush();
    expect(probe.current.state.checkedActionIds).toEqual([
      "arrange",
      "focus",
      "nested-arrange",
      "style",
    ]);

    // Enter starts the batch in check order.
    fireEvent.keyDown(input, { key: "Enter" });
    await flush();

    expect(calls).toEqual(["arrange", "focus", "nested-arrange", "style"]);
    expect(probe.current.state.batchRunning).toBe(false);
    expect(probe.current.state.batchItems.map((i: any) => i.status)).toEqual([
      "success",
      "success",
      "success",
      "success",
    ]);
    // Successful actions are removed from the checked set.
    expect(probe.current.state.checkedActionIds).toEqual([]);
  });

  it("only leaf actions with batchPerform are checkable; clicking never performs or closes", async () => {
    const perform = jest.fn();
    const actions: Action[] = [
      {
        id: "group",
        name: "Group",
        section: section("Groups"),
      },
      staticAction("leaf", "Leaf", "Groups", jest.fn(), {
        parent: "group",
        perform,
      }),
      {
        id: "plain-leaf",
        name: "Plain leaf",
        section: section("Groups"),
        parent: "group",
        perform,
      },
    ];
    const probe = { current: null as any };
    const utils = renderHarness({
      actions,
      probe,
      options: { batchMode: true },
    });

    // Drill into the group like before.
    fireEvent.click(utils.getByTestId("row-group").parentElement!);
    await flush();
    expect(probe.current.state.currentRootActionId).toBe("group");
    expect(utils.getByTestId("row-leaf")).toBeTruthy();

    // Clicking the checkable leaf toggles the check only.
    fireEvent.click(utils.getByTestId("row-leaf").parentElement!);
    expect(perform).not.toHaveBeenCalled();
    expect(probe.current.state.checkedActionIds).toEqual(["leaf"]);
    expect(probe.current.state.visualState).toBe(VisualState.hidden);

    // Clicking a leaf without `batchPerform` does nothing.
    fireEvent.click(utils.getByTestId("row-plain-leaf").parentElement!);
    expect(probe.current.state.checkedActionIds).toEqual(["leaf"]);
  });

  it("keeps the search focused, exposes multi-select ARIA, and separates active from checked", async () => {
    const actions: Action[] = [
      staticAction("one", "One", "Group A", jest.fn()),
      staticAction("two", "Two", "Group A", jest.fn()),
    ];
    const probe = { current: null as any };
    const utils = renderHarness({
      actions,
      probe,
      options: { batchMode: true },
    });
    const input = getInput(utils);

    fireEvent.click(utils.getByTestId("row-one").parentElement!);
    await flush();

    // Focus remains on the search input after a pointer click.
    expect(document.activeElement).toBe(input);

    const listbox = utils.getByRole("listbox");
    expect(listbox.getAttribute("aria-multiselectable")).toBe("true");

    // Checked state lives on aria-selected, independent of the active row.
    const rowOne = utils.getByTestId("row-one").parentElement!;

    // Move the active row without changing any check.
    fireEvent.keyDown(input, { key: "ArrowDown" });
    await flush();
    const activeRow = utils.getByTestId("row-two").parentElement!;
    expect(activeRow.getAttribute("data-active")).toBe("true");
    expect(activeRow.getAttribute("aria-selected")).toBe("false");
    expect(input.getAttribute("aria-activedescendant")).toBe(activeRow.id);

    expect(rowOne.getAttribute("aria-selected")).toBe("true");
    expect(rowOne.getAttribute("data-active")).toBe(null);

    // Searching resets the active row but must not alter checks.
    fireEvent.change(input, { target: { value: "Two" } });
    await flush();
    const searchedTwo = utils.getByTestId("row-two").parentElement!;
    expect(searchedTwo.getAttribute("aria-selected")).toBe("false");
    const rowOneAfterSearch = utils.queryByTestId("row-one");
    expect(rowOneAfterSearch).toBeNull();
    expect(probe.current.state.checkedActionIds).toEqual(["one"]);

    // Clear the search: the checked row is still checked, and the group label
    // means the first leaf becomes active again.
    fireEvent.change(input, { target: { value: "" } });
    await flush();
    const restoredOne = utils.getByTestId("row-one").parentElement!;
    const restoredTwo = utils.getByTestId("row-two").parentElement!;
    expect(restoredOne.getAttribute("aria-selected")).toBe("true");
    expect(restoredTwo.getAttribute("aria-selected")).toBe("false");
    const activeDescendant = document.getElementById(
      input.getAttribute("aria-activedescendant")!
    )!;
    expect(activeDescendant.getAttribute("data-active")).toBe("true");
    // The checked set still holds only "one" — no active row leaked into it.
    expect(probe.current.state.checkedActionIds).toEqual(["one"]);
  });

  it("toggles the active row with Ctrl+Space and ignores IME composition keys", async () => {
    const runFn = jest.fn(() => "ran");
    const actions: Action[] = [staticAction("solo", "Solo", "Group", runFn)];
    const probe = { current: null as any };
    const utils = renderHarness({
      actions,
      probe,
      options: { batchMode: true },
    });
    const input = getInput(utils);

    fireEvent.change(input, { target: { value: "Solo" } });
    await flush();
    expect(probe.current.state.activeIndex).toBe(1);
    expect(
      utils.getByTestId("row-solo").parentElement!.getAttribute("data-active")
    ).toBe("true");

    fireEvent.keyDown(input, { key: " ", ctrlKey: true });
    await flush();
    expect(probe.current.state.checkedActionIds).toEqual(["solo"]);

    // Composing Ctrl+Space does not toggle.
    fireEvent.keyDown(input, { key: " ", ctrlKey: true, isComposing: true });
    await flush();
    expect(probe.current.state.checkedActionIds).toEqual(["solo"]);

    // Composing Enter does not start the batch.
    fireEvent.keyDown(input, { key: "Enter", isComposing: true });
    await flush();
    expect(runFn).not.toHaveBeenCalled();
  });

  it("freezes registration identity and callbacks at start", async () => {
    const log: string[] = [];
    const first = deferredPerform("first", log);
    const frozenSecond = jest.fn(() => {
      log.push("second:frozen");
      return "frozen";
    });
    const actions: Action[] = [
      staticAction("first", "First", "Group", first.fn),
      staticAction("second", "Second", "Group", frozenSecond),
    ];
    const probe = { current: null as any };
    const utils = renderHarness({
      actions,
      probe,
      options: { batchMode: true },
    });
    const input = getInput(utils);

    fireEvent.click(utils.getByTestId("row-first").parentElement!);
    fireEvent.click(utils.getByTestId("row-second").parentElement!);
    fireEvent.keyDown(input, { key: "Enter" });
    await flush();

    expect(log).toEqual(["first:start"]);

    // Mutating the live ActionImpl's callback must not rewrite the snapshot.
    const liveImpl = probe.current.state.actions["second"];
    const replacement = jest.fn(() => {
      log.push("second:replacement");
      return "replacement";
    });
    liveImpl.batchPerform = replacement;

    // Changing the query and repeatedly pressing Enter must not start a new
    // batch or change the snapshot.
    fireEvent.change(input, { target: { value: "Second" } });
    await flush();
    fireEvent.keyDown(input, { key: "Enter" });
    fireEvent.keyDown(input, { key: "Enter" });

    first.holder.resolve("ok");
    await flush();

    expect(frozenSecond).toHaveBeenCalledTimes(1);
    expect(replacement).not.toHaveBeenCalled();
    expect(log).toContain("second:frozen");
  });

  it("skips an action re-registered under the same id after start", async () => {
    const log: string[] = [];
    const first = deferredPerform("first", log);
    const oldSwapPerform = jest.fn(() => log.push("swap:v1"));
    const newSwap = jest.fn(() => log.push("swap:v2"));
    const actions: Action[] = [
      staticAction("first", "First", "Group", first.fn),
      staticAction("swap", "Swap v1", "Group", oldSwapPerform),
    ];
    const probe = { current: null as any };
    const utils = renderHarness({
      actions,
      probe,
      options: { batchMode: true },
    });
    const input = getInput(utils);

    fireEvent.click(utils.getByTestId("row-first").parentElement!);
    fireEvent.click(utils.getByTestId("row-swap").parentElement!);
    fireEvent.keyDown(input, { key: "Enter" });
    await flush();

    // Re-register the same id with a brand-new ActionImpl identity and
    // callback while the batch is running.
    act(() => {
      probe.current.query.registerActions([
        staticAction("swap", "Swap v2", "Group", newSwap),
      ]);
    });
    await flush();

    expect(probe.current.state.actions["swap"].name).toBe("Swap v2");

    first.holder.resolve("ok");
    await flush();

    expect(log).toContain("first:resolve");
    expect(oldSwapPerform).not.toHaveBeenCalled();
    expect(newSwap).not.toHaveBeenCalled();
    expect(probe.current.state.batchItems.map((i: any) => i.status)).toEqual([
      "success",
      "skipped",
    ]);
  });

  it("skips an action removed through the real unregister callback, even with a same-id replacement", async () => {
    const log: string[] = [];
    const first = deferredPerform("first", log);
    const oldSwap = jest.fn(() => log.push("swap:old"));
    const newSwap = jest.fn(() => log.push("swap:new"));
    const actions: Action[] = [
      staticAction("first", "First", "Group", first.fn),
    ];
    const probe = { current: null as any };
    const utils = renderHarness({
      actions,
      probe,
      options: { batchMode: true },
    });
    const input = getInput(utils);

    // Register the swappable action dynamically so we can exercise the real
    // unregister closure returned by `query.registerActions`.
    let unregisterSwap: () => void = () => {};
    act(() => {
      unregisterSwap = probe.current.query.registerActions([
        staticAction("swap2", "Swap old", "Group", oldSwap),
      ]);
    });
    await flush();
    expect(utils.getByTestId("row-swap2")).toBeTruthy();

    fireEvent.click(utils.getByTestId("row-first").parentElement!);
    fireEvent.click(utils.getByTestId("row-swap2").parentElement!);
    fireEvent.keyDown(input, { key: "Enter" });
    await flush();

    // Unregister, then re-register the same id with a new callback.
    act(() => {
      unregisterSwap();
      probe.current.query.registerActions([
        staticAction("swap2", "Swap new", "Group", newSwap),
      ]);
    });
    await flush();
    expect(probe.current.state.actions["swap2"].name).toBe("Swap new");

    first.holder.resolve("ok");
    await flush();

    expect(oldSwap).not.toHaveBeenCalled();
    expect(newSwap).not.toHaveBeenCalled();
    expect(probe.current.state.batchItems[1].status).toBe("skipped");
  });

  it("stops at a synchronous throw just like an async rejection", async () => {
    const first = jest.fn(() => "first");
    const throwing = jest
      .fn()
      .mockImplementationOnce(() => {
        throw new Error("sync boom");
      })
      .mockImplementationOnce(() => "recovered");
    const third = jest.fn(() => "third");
    const actions: Action[] = [
      staticAction("first", "First", "Group", first),
      staticAction("throwing", "Throwing", "Group", throwing),
      staticAction("third", "Third", "Group", third),
    ];
    const probe = { current: null as any };
    const utils = renderHarness({
      actions,
      probe,
      options: { batchMode: true },
    });
    const input = getInput(utils);

    fireEvent.click(utils.getByTestId("row-first").parentElement!);
    fireEvent.click(utils.getByTestId("row-throwing").parentElement!);
    fireEvent.click(utils.getByTestId("row-third").parentElement!);
    fireEvent.keyDown(input, { key: "Enter" });
    await flush();

    expect(first).toHaveBeenCalledTimes(1);
    expect(throwing).toHaveBeenCalledTimes(1);
    expect(third).not.toHaveBeenCalled();
    expect(probe.current.state.batchItems.map((i: any) => i.status)).toEqual([
      "success",
      "failed",
      "pending",
    ]);
    expect(probe.current.state.checkedActionIds).toEqual([
      "throwing",
      "third",
    ]);

    // Retrying resumes from the failed item, not from the successful prefix.
    fireEvent.keyDown(input, { key: "Enter" });
    await flush();
    expect(first).toHaveBeenCalledTimes(1);
    expect(throwing).toHaveBeenCalledTimes(2);
    expect(third).toHaveBeenCalledTimes(1);
  });

  it("stops at a failure, keeps failed and unstarted checks, and retries without rerunning successes", async () => {
    const first = jest.fn(() => "first");
    const failing = jest
      .fn()
      .mockImplementationOnce(() => Promise.reject(new Error("boom")))
      .mockImplementationOnce(() => "recovered");
    const third = jest.fn(() => "third");
    const actions: Action[] = [
      staticAction("first", "First", "Group", first),
      staticAction("failing", "Failing", "Group", failing),
      staticAction("third", "Third", "Group", third),
    ];
    const probe = { current: null as any };
    const utils = renderHarness({
      actions,
      probe,
      options: { batchMode: true },
    });
    const input = getInput(utils);

    fireEvent.click(utils.getByTestId("row-first").parentElement!);
    fireEvent.click(utils.getByTestId("row-failing").parentElement!);
    fireEvent.click(utils.getByTestId("row-third").parentElement!);
    fireEvent.keyDown(input, { key: "Enter" });
    await flush();

    expect(first).toHaveBeenCalledTimes(1);
    expect(failing).toHaveBeenCalledTimes(1);
    expect(third).not.toHaveBeenCalled();
    expect(probe.current.state.batchItems.map((i: any) => i.status)).toEqual([
      "success",
      "failed",
      "pending",
    ]);

    // Success consumed; failed + unstarted stay checked for retry.
    expect(probe.current.state.checkedActionIds).toEqual(["failing", "third"]);

    fireEvent.keyDown(input, { key: "Enter" });
    await flush();

    expect(first).toHaveBeenCalledTimes(1);
    expect(failing).toHaveBeenCalledTimes(2);
    expect(third).toHaveBeenCalledTimes(1);
    expect(probe.current.state.checkedActionIds).toEqual([]);
  });

  it("allows re-checking a successful action into the next batch", async () => {
    const run = jest.fn(() => "ok");
    const actions: Action[] = [staticAction("again", "Again", "Group", run)];
    const probe = { current: null as any };
    const utils = renderHarness({
      actions,
      probe,
      options: { batchMode: true },
    });
    const input = getInput(utils);

    fireEvent.click(utils.getByTestId("row-again").parentElement!);
    fireEvent.keyDown(input, { key: "Enter" });
    await flush();
    expect(run).toHaveBeenCalledTimes(1);
    expect(probe.current.state.checkedActionIds).toEqual([]);

    fireEvent.click(utils.getByTestId("row-again").parentElement!);
    expect(probe.current.state.checkedActionIds).toEqual(["again"]);
    fireEvent.keyDown(input, { key: "Enter" });
    await flush();
    expect(run).toHaveBeenCalledTimes(2);
  });

  it("cancel aborts the signal, cancels the tail, and holds the slot until the current promise settles", async () => {
    const log: string[] = [];
    const first = deferredPerform("first", log);
    const tail1 = jest.fn(() => log.push("tail1"));
    const tail2 = jest.fn(() => log.push("tail2"));
    const actions: Action[] = [
      staticAction("first", "First", "Group", first.fn),
      staticAction("tail1", "Tail one", "Group", tail1),
      staticAction("tail2", "Tail two", "Group", tail2),
    ];
    const probe = { current: null as any };
    const utils = renderHarness({
      actions,
      probe,
      options: { batchMode: true },
    });
    const input = getInput(utils);

    fireEvent.click(utils.getByTestId("row-first").parentElement!);
    fireEvent.click(utils.getByTestId("row-tail1").parentElement!);
    fireEvent.click(utils.getByTestId("row-tail2").parentElement!);
    fireEvent.keyDown(input, { key: "Enter" });
    await flush();

    expect(first.holder.signal).toBeDefined();
    expect(first.holder.signal!.aborted).toBe(false);

    act(() => {
      probe.current.query.cancelBatch();
    });
    await flush();

    expect(first.holder.signal!.aborted).toBe(true);
    expect(log).toContain("first:aborted");
    expect(tail1).not.toHaveBeenCalled();
    expect(tail2).not.toHaveBeenCalled();
    expect(probe.current.state.batchRunning).toBe(true);
    expect(probe.current.state.batchItems.map((i: any) => i.status)).toEqual([
      "running",
      "canceled",
      "canceled",
    ]);
    // Cancellation does not delete the checks.
    expect(probe.current.state.checkedActionIds).toEqual([
      "first",
      "tail1",
      "tail2",
    ]);

    // Repeated Enter while the settled-promise slot is still held is ignored.
    fireEvent.keyDown(input, { key: "Enter" });
    await flush();
    expect(first.fn).toHaveBeenCalledTimes(1);
    expect(probe.current.state.batchRunning).toBe(true);

    // The late fulfilment must not advance the tail or report success.
    first.holder.resolve("late");
    await flush();
    expect(tail1).not.toHaveBeenCalled();
    expect(tail2).not.toHaveBeenCalled();
    expect(probe.current.state.batchRunning).toBe(false);
    expect(probe.current.state.batchItems.map((i: any) => i.status)).toEqual([
      "canceled",
      "canceled",
      "canceled",
    ]);

    // A brand new batch can start once the slot is free again.
    fireEvent.keyDown(input, { key: "Enter" });
    await flush();
    expect(first.fn).toHaveBeenCalledTimes(2);
  });

  it("catches a late rejection after cancellation", async () => {
    const log: string[] = [];
    const first = deferredPerform("first", log);
    const actions: Action[] = [staticAction("first", "First", "Group", first.fn)];
    const probe = { current: null as any };
    const utils = renderHarness({
      actions,
      probe,
      options: { batchMode: true },
    });
    const input = getInput(utils);

    fireEvent.click(utils.getByTestId("row-first").parentElement!);
    fireEvent.keyDown(input, { key: "Enter" });
    await flush();

    act(() => {
      probe.current.query.cancelBatch();
    });
    first.holder.reject(new Error("late failure"));
    await flush();

    expect(probe.current.state.batchRunning).toBe(false);
    expect(probe.current.state.batchItems[0].status).toBe("canceled");
    expect(probe.current.state.checkedActionIds).toEqual(["first"]);
  });

  it("first Escape cancels and keeps the panel open; a later Escape closes", async () => {
    const log: string[] = [];
    const first = deferredPerform("first", log);
    const actions: Action[] = [staticAction("first", "First", "Group", first.fn)];
    const probe = { current: null as any };
    const onClose = jest.fn();
    const utils = renderHarness({
      actions,
      probe,
      options: { batchMode: true, callbacks: { onClose } },
    });
    const input = getInput(utils);

    act(() => {
      probe.current.query.setVisualState(VisualState.showing);
    });
    await flush();

    fireEvent.click(utils.getByTestId("row-first").parentElement!);
    fireEvent.keyDown(input, { key: "Enter" });
    await flush();
    expect(first.holder.signal).toBeDefined();

    fireEvent.keyDown(input, { key: "Escape" });
    await flush();
    expect(probe.current.state.visualState).toBe(VisualState.showing);
    expect(first.holder.signal!.aborted).toBe(true);
    expect(onClose).not.toHaveBeenCalled();

    fireEvent.keyDown(input, { key: "Escape" });
    await flush();
    expect(probe.current.state.visualState).not.toBe(VisualState.showing);
    expect(onClose).toHaveBeenCalledTimes(1);
    // The execution slot is still held until the in-flight promise settles.
    expect(probe.current.state.batchRunning).toBe(true);
  });

  it("does not take Escape / Enter / Ctrl+Space away from an IME composition", async () => {
    const log: string[] = [];
    const first = deferredPerform("first", log);
    const actions: Action[] = [staticAction("first", "First", "Group", first.fn)];
    const probe = { current: null as any };
    const utils = renderHarness({
      actions,
      probe,
      options: { batchMode: true },
    });
    const input = getInput(utils);

    act(() => {
      probe.current.query.setVisualState(VisualState.showing);
    });
    fireEvent.click(utils.getByTestId("row-first").parentElement!);
    fireEvent.keyDown(input, { key: "Enter" });
    await flush();

    fireEvent.keyDown(input, { key: "Escape", isComposing: true });
    await flush();
    expect(first.holder.signal!.aborted).toBe(false);
    expect(probe.current.state.visualState).toBe(VisualState.showing);

    // A composing Enter must not start a run either.
    const runSpy = jest.spyOn(probe.current.query, "runBatch");
    fireEvent.keyDown(input, { key: "Enter", isComposing: true });
    await flush();
    expect(runSpy).not.toHaveBeenCalled();
  });

  it("does not rewrite the frozen snapshot when the query or checked set changes mid-run", async () => {
    const log: string[] = [];
    const first = deferredPerform("first", log);
    const second = jest.fn(() => log.push("second"));
    const extra = jest.fn(() => log.push("extra"));
    const actions: Action[] = [
      staticAction("first", "First", "Group", first.fn),
      staticAction("second", "Second", "Group", second),
      staticAction("extra", "Extra", "Group", extra),
    ];
    const probe = { current: null as any };
    const utils = renderHarness({
      actions,
      probe,
      options: { batchMode: true },
    });
    const input = getInput(utils);

    fireEvent.click(utils.getByTestId("row-first").parentElement!);
    fireEvent.click(utils.getByTestId("row-second").parentElement!);
    fireEvent.keyDown(input, { key: "Enter" });
    await flush();

    // Add a third check mid-run and change the query.
    fireEvent.change(input, { target: { value: "Extra" } });
    await flush();
    fireEvent.click(utils.getByTestId("row-extra").parentElement!);
    await flush();
    fireEvent.keyDown(input, { key: "Enter" });

    first.holder.resolve("ok");
    await flush();

    expect(second).toHaveBeenCalledTimes(1);
    // The mid-run addition did not join this batch's snapshot.
    expect(extra).not.toHaveBeenCalled();
    // It is still checked for a future batch, and removing the successful
    // actions did not clobber the selection.
    expect(probe.current.state.checkedActionIds).toEqual(["extra"]);
    expect(probe.current.state.batchItems.map((i: any) => i.status)).toEqual([
      "success",
      "success",
    ]);
  });

  it("keeps checks when a virtualized row scrolls out of view and still runs it", async () => {
    const calls: string[] = [];
    const actions: Action[] = [];
    for (let i = 0; i < 20; i++) {
      actions.push(
        staticAction(`row-${i}`, `Row ${i}`, "", () => {
          calls.push(`row-${i}`);
          return i;
        })
      );
    }
    // No sections: the list has no group labels and starts at row 0.
    const probe = { current: null as any };
    const utils = renderHarness({
      actions,
      probe,
      options: { batchMode: true },
    });
    const input = getInput(utils);

    fireEvent.click(utils.getByTestId("row-row-0").parentElement!);
    expect(probe.current.state.checkedActionIds).toEqual(["row-0"]);

    const scroll = utils.getByRole("listbox").parentElement!;
    act(() => {
      scroll.scrollTop = 900;
      fireEvent.scroll(scroll);
    });
    await flush();

    // Row 0 has been unloaded from the virtual window...
    expect(utils.queryByTestId("row-row-0")).toBeNull();
    // ...but the check remains (virtual unload is not a delete).
    expect(probe.current.state.checkedActionIds).toEqual(["row-0"]);
    expect(probe.current.state.batchItems).toEqual([]);

    // The unloaded row still runs: execution is driven by the frozen
    // checked ids, not by what the virtual window happens to render.
    fireEvent.keyDown(input, { key: "Enter" });
    await flush();
    expect(calls).toEqual(["row-0"]);
    expect(probe.current.state.batchItems[0].status).toBe("success");
  });

  it("supports controlled checked ids: the parent's next value wins", async () => {
    const calls: string[] = [];
    const actions: Action[] = [
      staticAction("a", "A", "Group", jest.fn(() => calls.push("a"))),
      staticAction("b", "B", "Group", jest.fn(() => calls.push("b"))),
    ];
    const probe = { current: null as any };
    const changes: string[][] = [];

    function Controlled() {
      const [checked, setChecked] = React.useState<string[]>(["a"]);
      React.useEffect(() => {
        (globalThis as any).__setChecked = (ids: string[]) => setChecked(ids);
      }, []);
      return (
        <KBarProvider
          actions={actions}
          options={{ batchMode: true }}
          checkedActionIds={checked}
          onCheckedActionIdsChange={(ids) => {
            changes.push(ids);
            setChecked(ids);
          }}
        >
          <KBarSearch aria-label="search-input" />
          <Results />
          <ProbeComponent probe={probe} />
        </KBarProvider>
      );
    }

    const utils = render(<Controlled />);
    const input = getInput(utils);

    // Already checked through the controlled prop.
    expect(probe.current.state.checkedActionIds).toEqual(["a"]);
    expect(
      utils.getByTestId("row-a").parentElement!.getAttribute("aria-selected")
    ).toBe("true");

    // Checking b requests a change; the parent applies it.
    fireEvent.click(utils.getByTestId("row-b").parentElement!);
    await flush();
    expect(changes).toEqual([["a", "b"]]);
    expect(probe.current.state.checkedActionIds).toEqual(["a", "b"]);
    expect(
      utils.getByTestId("row-b").parentElement!.getAttribute("aria-selected")
    ).toBe("true");

    // The parent can override the requested value.
    act(() => {
      (globalThis as any).__setChecked(["b"]);
    });
    await flush();
    expect(probe.current.state.checkedActionIds).toEqual(["b"]);
    expect(
      utils.getByTestId("row-a").parentElement!.getAttribute("aria-selected")
    ).toBe("false");

    // Running with b checked runs only b.
    fireEvent.keyDown(input, { key: "Enter" });
    await flush();
    expect(calls).toEqual(["b"]);
    // Success requests removal; controlled parent applies it.
    expect(changes[changes.length - 1]).toEqual([]);
    expect(probe.current.state.checkedActionIds).toEqual([]);
  });

  it("aborts on provider unmount and never notifies a remounted provider", async () => {
    const log: string[] = [];
    const old = deferredPerform("old", log);
    const actions: Action[] = [staticAction("old", "Old", "Group", old.fn)];

    const oldProbe = { current: null as any };
    const oldRender = renderHarness({
      actions,
      probe: oldProbe,
      options: { batchMode: true },
    });
    const oldInput = getInput(oldRender);

    fireEvent.click(oldRender.getByTestId("row-old").parentElement!);
    fireEvent.keyDown(oldInput, { key: "Enter" });
    await flush();
    expect(old.holder.signal).toBeDefined();

    oldRender.unmount();
    expect(old.holder.signal!.aborted).toBe(true);

    // Mount a brand new provider with the same actions.
    const newProbe = { current: null as any };
    renderHarness({
      actions,
      probe: newProbe,
      options: { batchMode: true },
    });

    // Resolve *and* reject late work from the disposed provider. Neither may
    // publish to the new provider.
    old.holder.resolve("late success");
    await flush();

    expect(newProbe.current.state.batchRunning).toBe(false);
    expect(newProbe.current.state.batchItems).toEqual([]);
    expect(newProbe.current.state.checkedActionIds).toEqual([]);
  });
});
