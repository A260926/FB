/// <reference types="node" />
import { existsSync, readFileSync } from "fs";
import { join } from "path";

import flatpickr from "index";
import { Instance, DayElement } from "types/instance";
import { Options, BarrierNotice } from "types/options";
import {
  eachCalendarDay,
  calendarDayKey,
  compareCalendarDays,
} from "utils/dates";

flatpickr.defaultConfig.animate = false;

let input: HTMLInputElement;
let fp: Instance;
let notices: BarrierNotice[];
const originalTZ = process.env.TZ;

function makeInstance(config: Options = {}): Instance {
  if (fp) fp.destroy();

  input = document.createElement("input");
  document.body.appendChild(input);
  notices = [];

  // Every instance reports barrier decisions through the same hook so
  // tests can assert the consistent callback contract.
  const withRecorder: Options = {
    ...config,
    onBarrier: [
      (_dates, _value, _self, data) => {
        notices.push(data as BarrierNotice);
      },
    ],
  };

  fp = flatpickr(input, withRecorder) as Instance;
  return fp;
}

function destroyInstance() {
  if (fp) {
    fp.destroy();
  }
  if (input && input.parentNode) input.parentNode.removeChild(input);
}

function calKey(year: number, month: number, day: number): string {
  return calendarDayKey(new Date(year, month - 1, day));
}

function cellFor(year: number, month: number, day: number): DayElement {
  const key = calKey(year, month, day);
  const cells = Array.prototype.slice.call(
    fp.daysContainer!.querySelectorAll(".flatpickr-day")
  ) as DayElement[];
  const cell = cells.find((c) => calendarDayKey(c.dateObj) === key);
  if (!cell) throw new Error(`day cell ${key} not rendered`);
  return cell;
}

function dispatch(
  el: Node,
  type: string,
  options: Record<string, unknown> = {},
  Ctor: any = CustomEvent
) {
  const evt = new Ctor(type, { bubbles: true, ...options });
  try {
    Object.assign(evt, options);
  } catch (e) {
    /* jsdom may reject assigning some readonly fields */
  }
  el.dispatchEvent(evt);
}

const mouseover = (el: Node) => dispatch(el, "mouseover");
const clickDay = (el: Node) => dispatch(el, "click", { which: 1 }, MouseEvent);

function pressKey(
  el: Node,
  keyCode: number,
  extra: Record<string, unknown> = {}
) {
  dispatch(el, "keydown", { keyCode, which: keyCode, ...extra }, KeyboardEvent);
}

function focusedDay(): DayElement | undefined {
  const active = document.activeElement as DayElement | null;
  return active &&
    active.classList &&
    active.classList.contains("flatpickr-day")
    ? active
    : undefined;
}

function lastNotice(): BarrierNotice | undefined {
  return notices[notices.length - 1];
}

afterEach(() => {
  destroyInstance();
  if (originalTZ === undefined) delete process.env.TZ;
  else process.env.TZ = originalTZ;
});

describe("range barrier", () => {
  describe("configuration", () => {
    it("parses barrier rules with the same grammar as disable", () => {
      makeInstance({
        mode: "range",
        barrier: [
          "2016-01-20",
          new Date(2016, 0, 21),
          { from: "2016-01-22", to: "2016-01-24" },
        ],
      });

      expect(fp.config._barrier).toHaveLength(3);
      expect(fp.config._barrier[0] instanceof Date).toBe(true);
      expect(calendarDayKey(fp.config._barrier[0] as Date)).toBe("2016-01-20");
      expect(calendarDayKey(fp.config._barrier[1] as Date)).toBe("2016-01-21");
      expect(
        calendarDayKey((fp.config._barrier[2] as { from: Date }).from)
      ).toBe("2016-01-22");
      expect(fp.isBarrier(new Date(2016, 0, 20))).toBe(true);
      expect(fp.isBarrier(new Date(2016, 0, 23))).toBe(true);
      expect(fp.isBarrier(new Date(2016, 0, 19))).toBe(false);
    });

    it("updates barrier at runtime via fp.set and re-parses rules", () => {
      makeInstance({ mode: "range" });

      expect(fp.config._barrier).toHaveLength(0);
      fp.set("barrier", ["2016-02-01"]);
      expect(fp.config._barrier).toHaveLength(1);
      expect(fp.isBarrier(new Date(2016, 1, 1))).toBe(true);

      fp.set({ barrier: [{ from: "2016-02-10", to: "2016-02-12" }] });
      expect(fp.config._barrier).toHaveLength(1);
      expect(fp.isBarrier(new Date(2016, 1, 11))).toBe(true);
      expect(fp.isBarrier(new Date(2016, 1, 1))).toBe(false);
    });

    it("keeps barrier inert outside range mode", () => {
      makeInstance({ mode: "single", barrier: ["2016-01-20"] });
      expect(fp.isBarrier(new Date(2016, 0, 20))).toBe(false);

      fp.set("mode", "multiple");
      expect(fp.isBarrier(new Date(2016, 0, 20))).toBe(false);
    });

    it("honors barrier supplied through flatpickr.setDefaults", () => {
      const savedDefaults = { ...flatpickr.defaultConfig };
      try {
        flatpickr.setDefaults({ barrier: ["2016-03-03"] });
        makeInstance({ mode: "range" });
        expect(fp.config._barrier).toHaveLength(1);
        expect(fp.isBarrier(new Date(2016, 2, 3))).toBe(true);

        // Per-instance config overrides the global default.
        makeInstance({ mode: "range", barrier: ["2016-04-04"] });
        expect(fp.config._barrier).toHaveLength(1);
        expect(fp.isBarrier(new Date(2016, 3, 4))).toBe(true);
        expect(fp.isBarrier(new Date(2016, 2, 3))).toBe(false);
      } finally {
        flatpickr.defaultConfig = savedDefaults;
      }
    });
  });

  describe("mouse preview", () => {
    it("clamps forward preview at the last selectable day before the barrier", () => {
      makeInstance({ mode: "range", barrier: ["2016-01-20"] });
      fp.setDate("2016-01-17");

      const wall = cellFor(2016, 1, 20);
      const limit = cellFor(2016, 1, 19);
      const beyond = cellFor(2016, 1, 28);

      mouseover(beyond);

      expect(wall.classList.contains("flatpickr-barrier")).toBe(true);
      expect(wall.classList.contains("flatpickr-disabled")).toBe(true);
      expect(wall.classList.contains("endRange")).toBe(false);

      expect(limit.classList.contains("endRange")).toBe(true);
      expect(limit.classList.contains("notAllowed")).toBe(false);

      expect(beyond.classList.contains("notAllowed")).toBe(true);
      expect(beyond.classList.contains("barrier-blocked")).toBe(true);
      expect(beyond.classList.contains("endRange")).toBe(false);

      expect(notices).toHaveLength(1);
      expect(lastNotice()).toMatchObject({
        source: "mouse",
        outcome: "clamped",
        reason: "barrier-crossed",
        barrierDate: "2016-01-20",
        start: "2016-01-17",
      });
      expect(lastNotice()!.message).toContain("2016-01-20");

      // Clicking the clamped last-allowed day commits a valid window.
      clickDay(limit);
      expect(fp.selectedDates.map((d) => calendarDayKey(d))).toEqual([
        "2016-01-17",
        "2016-01-19",
      ]);
      expect(fp.input.value).toBe("2016-01-17 to 2016-01-19");
    });

    it("supports reverse selection and clamps on the anchor side", () => {
      makeInstance({ mode: "range", barrier: ["2016-01-20"] });
      fp.setDate("2016-01-28");

      const wall = cellFor(2016, 1, 20);
      const limit = cellFor(2016, 1, 21);
      const hovered = cellFor(2016, 1, 13);

      mouseover(hovered);

      expect(wall.classList.contains("flatpickr-barrier")).toBe(true);
      expect(limit.classList.contains("startRange")).toBe(true);
      expect(limit.classList.contains("notAllowed")).toBe(false);
      expect(hovered.classList.contains("notAllowed")).toBe(true);
      expect(hovered.classList.contains("startRange")).toBe(false);

      expect(lastNotice()).toMatchObject({
        source: "mouse",
        outcome: "clamped",
        barrierDate: "2016-01-20",
        start: "2016-01-28",
        end: "2016-01-13",
      });

      clickDay(limit);
      expect(fp.selectedDates.map((d) => calendarDayKey(d))).toEqual([
        "2016-01-21",
        "2016-01-28",
      ]);
      expect(fp.input.value).toBe("2016-01-21 to 2016-01-28");
    });

    it("treats barrier ranges and predicate rules as walls", () => {
      makeInstance({
        mode: "range",
        barrier: [{ from: "2016-01-20", to: "2016-01-22" }],
      });
      fp.setDate("2016-01-17");

      mouseover(cellFor(2016, 1, 25));

      // First wall day is 2016-01-20; clamp lands on 2016-01-19.
      expect(cellFor(2016, 1, 20).classList.contains("flatpickr-barrier")).toBe(
        true
      );
      expect(cellFor(2016, 1, 21).classList.contains("flatpickr-barrier")).toBe(
        true
      );
      expect(cellFor(2016, 1, 19).classList.contains("endRange")).toBe(true);
      expect(cellFor(2016, 1, 23).classList.contains("notAllowed")).toBe(true);
      expect(lastNotice()!.barrierDate).toBe("2016-01-20");
    });

    it("reports a blocked click directly on a barrier cell", () => {
      makeInstance({ mode: "range", barrier: ["2016-01-20"] });
      fp.setDate("2016-01-17");

      clickDay(cellFor(2016, 1, 20));

      expect(fp.selectedDates).toHaveLength(1);
      expect(lastNotice()).toMatchObject({
        source: "mouse",
        outcome: "blocked",
        reason: "barrier-endpoint",
        barrierDate: "2016-01-20",
      });
    });

    it("keeps the historical disable-only preview behavior without barrier", () => {
      // Guards the calendar-day rewrite of the old ms-step scan.
      makeInstance({ mode: "range", disable: ["2016-01-12", "2016-01-20"] });
      fp.setDate("2016-01-17");

      mouseover(cellFor(2016, 1, 28));

      expect(
        cellFor(2016, 1, 20).classList.contains("flatpickr-disabled")
      ).toBe(true);
      expect(cellFor(2016, 1, 21).classList.contains("notAllowed")).toBe(true);
      expect(notices).toHaveLength(0);
    });
  });

  describe("keyboard movement", () => {
    it("stops arrow movement at the last allowed day and Enter commits it", () => {
      makeInstance({ mode: "range", barrier: ["2016-01-20"] });
      fp.setDate("2016-01-17");

      cellFor(2016, 1, 17).focus();

      // Right: 18 -> 19 -> 20(wall, redirected to 19) -> stays at 19.
      for (let i = 0; i < 4; i++) pressKey(document.activeElement as Node, 39);

      const focused = focusedDay();
      expect(focused).toBeDefined();
      expect(calendarDayKey(focused!.dateObj)).toBe("2016-01-19");

      expect(
        notices.some(
          (n) =>
            n.source === "keyboard" &&
            n.outcome === "clamped" &&
            n.barrierDate === "2016-01-20"
        )
      ).toBe(true);

      pressKey(document.activeElement as Node, 13);

      expect(fp.selectedDates.map((d) => calendarDayKey(d))).toEqual([
        "2016-01-17",
        "2016-01-19",
      ]);
      expect(fp.input.value).toBe("2016-01-17 to 2016-01-19");
    });

    it("works across two month panels with arrow keys", () => {
      makeInstance({
        mode: "range",
        showMonths: 2,
        barrier: ["2016-02-10"],
      });
      fp.setDate("2016-01-25");

      expect(fp.currentYear).toBe(2016);
      expect(fp.currentMonth).toBe(0);
      expect(fp.daysContainer!.children).toHaveLength(2);

      cellFor(2016, 1, 25).focus();

      // Walk from Jan 25 across the Jan/Feb panel boundary to Feb 9
      // (the last selectable day before the Feb 10 wall).
      for (let i = 0; i < 20; i++) pressKey(document.activeElement as Node, 39);

      const focused = focusedDay();
      expect(focused).toBeDefined();
      expect(calendarDayKey(focused!.dateObj)).toBe("2016-02-09");

      expect(
        notices.some(
          (n) =>
            n.source === "keyboard" &&
            n.outcome === "clamped" &&
            n.barrierDate === "2016-02-10"
        )
      ).toBe(true);

      pressKey(document.activeElement as Node, 13);

      expect(fp.selectedDates.map((d) => calendarDayKey(d))).toEqual([
        "2016-01-25",
        "2016-02-09",
      ]);
      expect(fp.input.value).toBe("2016-01-25 to 2016-02-09");
    });

    it("handles Ctrl+arrow month/year navigation with barriers", () => {
      makeInstance({ mode: "range", barrier: ["2023-12-31"] });
      fp.setDate("2023-12-28");

      cellFor(2023, 12, 28).focus();

      // Ctrl+Right switches to January 2024; the first available cell
      // there is the barrier (Dec 31 filler). Focus must be redirected
      // to Dec 30 and the view brought back to December.
      pressKey(document.activeElement as Node, 39, { ctrlKey: true });

      expect(fp.currentYear).toBe(2023);
      expect(fp.currentMonth).toBe(11);

      const focused = focusedDay();
      expect(focused).toBeDefined();
      expect(calendarDayKey(focused!.dateObj)).toBe("2023-12-30");

      pressKey(document.activeElement as Node, 13);

      expect(fp.selectedDates.map((d) => calendarDayKey(d))).toEqual([
        "2023-12-28",
        "2023-12-30",
      ]);
    });
  });

  describe("calendar edge dates", () => {
    it("iterates local calendar days correctly across a DST spring-forward", () => {
      process.env.TZ = "America/New_York";

      const keys: string[] = [];
      eachCalendarDay(new Date(2024, 2, 8), new Date(2024, 2, 12), (day) =>
        keys.push(calendarDayKey(day))
      );

      expect(keys).toEqual([
        "2024-03-08",
        "2024-03-09",
        "2024-03-10", // DST transition day (23-hour day)
        "2024-03-11",
        "2024-03-12",
      ]);

      expect(
        compareCalendarDays(new Date(2024, 2, 10), new Date(2024, 2, 10))
      ).toBe(0);
    });

    it("clamps across the DST transition without a one-day drift", () => {
      process.env.TZ = "America/New_York";

      makeInstance({ mode: "range", barrier: ["2024-03-10"] });
      fp.setDate("2024-03-08");

      // March 2024: Mar 1 is Friday (grid offset 5 with Sunday first).
      const wall = cellFor(2024, 3, 10);
      const limit = cellFor(2024, 3, 9);
      const far = cellFor(2024, 3, 13);

      mouseover(far);

      expect(wall.classList.contains("flatpickr-barrier")).toBe(true);
      expect(limit.classList.contains("endRange")).toBe(true);
      expect(far.classList.contains("notAllowed")).toBe(true);
      expect(lastNotice()!.barrierDate).toBe("2024-03-10");

      clickDay(limit);
      expect(fp.input.value).toBe("2024-03-08 to 2024-03-09");
    });

    it("crosses a leap day correctly", () => {
      makeInstance({ mode: "range", barrier: ["2024-02-29"] });
      fp.setDate("2024-02-27");

      const wall = cellFor(2024, 2, 29);
      const limit = cellFor(2024, 2, 28);
      const afterLeap = cellFor(2024, 3, 2);

      mouseover(afterLeap);

      expect(wall.classList.contains("flatpickr-barrier")).toBe(true);
      expect(limit.classList.contains("endRange")).toBe(true);
      expect(afterLeap.classList.contains("notAllowed")).toBe(true);
      expect(lastNotice()!.barrierDate).toBe("2024-02-29");

      clickDay(limit);
      expect(fp.input.value).toBe("2024-02-27 to 2024-02-28");
    });

    it("handles a barrier on New Year's Eve across the year boundary", () => {
      makeInstance({ mode: "range", barrier: ["2023-12-31"] });
      fp.setDate("2023-12-28");

      const wall = cellFor(2023, 12, 31);
      const limit = cellFor(2023, 12, 30);
      const nextYear = cellFor(2024, 1, 3);

      mouseover(nextYear);

      expect(wall.classList.contains("flatpickr-barrier")).toBe(true);
      expect(limit.classList.contains("endRange")).toBe(true);
      expect(nextYear.classList.contains("notAllowed")).toBe(true);
      expect(lastNotice()).toMatchObject({
        barrierDate: "2023-12-31",
        start: "2023-12-28",
        end: "2024-01-03",
      });
    });
  });

  describe("programmatic and typed input", () => {
    it("rejects a crossing setDate by default and restores the previous value", () => {
      makeInstance({ mode: "range", barrier: ["2016-01-20"] });

      fp.setDate(["2016-01-13", "2016-01-17"]);
      expect(fp.input.value).toBe("2016-01-13 to 2016-01-17");
      notices.length = 0;

      fp.setDate(["2016-01-17", "2016-01-28"], true);

      // Previous committed range is untouched and the input is synced.
      expect(fp.selectedDates.map((d) => calendarDayKey(d))).toEqual([
        "2016-01-13",
        "2016-01-17",
      ]);
      expect(fp.input.value).toBe("2016-01-13 to 2016-01-17");

      expect(notices).toHaveLength(1);
      expect(lastNotice()).toMatchObject({
        source: "setDate",
        outcome: "rejected",
        reason: "barrier-crossed",
        barrierDate: "2016-01-20",
        start: "2016-01-17",
        end: "2016-01-28",
      });
    });

    it("clears the field when a rejected setDate has no previous value", () => {
      makeInstance({ mode: "range", barrier: ["2016-01-20"] });

      fp.setDate("2016-01-17 to 2016-01-28");

      expect(fp.selectedDates).toEqual([]);
      expect(fp.input.value).toBe("");
      expect(lastNotice()!.outcome).toBe("rejected");
    });

    it("truncates a crossing setDate when barrierAction is truncate", () => {
      makeInstance({
        mode: "range",
        barrier: ["2016-01-20"],
        barrierAction: "truncate",
      });

      fp.setDate(["2016-01-17", "2016-01-28"], true);

      expect(fp.selectedDates.map((d) => calendarDayKey(d))).toEqual([
        "2016-01-17",
        "2016-01-19",
      ]);
      expect(fp.input.value).toBe("2016-01-17 to 2016-01-19");

      expect(lastNotice()).toMatchObject({
        source: "setDate",
        outcome: "truncated",
        barrierDate: "2016-01-20",
      });
      expect(
        lastNotice()!.acceptedDates!.map((d) => calendarDayKey(d))
      ).toEqual(["2016-01-17", "2016-01-19"]);
    });

    it("applies the same rule to typed range entry on blur", () => {
      makeInstance({
        mode: "range",
        allowInput: true,
        barrier: ["2016-01-20"],
      });

      fp.input.focus();
      fp.input.value = "2016-01-17 to 2016-01-28";
      dispatch(fp.input, "blur");

      expect(fp.selectedDates).toEqual([]);
      expect(fp.input.value).toBe("");
      expect(lastNotice()).toMatchObject({
        source: "input",
        outcome: "rejected",
      });

      // Truncate policy for typed input.
      fp.destroy();
      input = document.createElement("input");
      document.body.appendChild(input);
      notices = [];
      fp = flatpickr(input, {
        mode: "range",
        allowInput: true,
        barrier: ["2016-01-20"],
        barrierAction: "truncate",
        onBarrier: [(_d, _v, _s, data) => notices.push(data as BarrierNotice)],
      }) as Instance;

      fp.input.focus();
      fp.input.value = "2016-01-17 to 2016-01-28";
      dispatch(fp.input, "blur");

      expect(fp.input.value).toBe("2016-01-17 to 2016-01-19");
      expect(lastNotice()).toMatchObject({
        source: "input",
        outcome: "truncated",
      });
    });

    it("validates preloaded defaultDate through the barrier rule", () => {
      makeInstance({
        mode: "range",
        defaultDate: ["2016-01-13", "2016-01-17"],
        barrier: ["2016-01-15"],
        barrierAction: "truncate",
      });

      expect(fp.selectedDates.map((d) => calendarDayKey(d))).toEqual([
        "2016-01-13",
        "2016-01-14",
      ]);
      expect(fp.input.value).toBe("2016-01-13 to 2016-01-14");
      expect(lastNotice()!.outcome).toBe("truncated");
    });
  });

  describe("runtime barrier updates", () => {
    it("rejects an existing range invalidated by a new barrier and syncs the input", () => {
      makeInstance({
        mode: "range",
        defaultDate: ["2016-01-13", "2016-01-17"],
      });
      expect(fp.input.value).toBe("2016-01-13 to 2016-01-17");

      fp.set("barrier", ["2016-01-15"]);

      expect(fp.selectedDates).toEqual([]);
      // The old input value must not survive the invalidation.
      expect(fp.input.value).toBe("");
      expect(
        fp.calendarContainer.querySelectorAll(".flatpickr-barrier")
      ).not.toHaveLength(0);
      expect(lastNotice()).toMatchObject({
        source: "config",
        outcome: "rejected",
        barrierDate: "2016-01-15",
      });
    });

    it("truncates an existing range when the barrier changes under truncate policy", () => {
      makeInstance({
        mode: "range",
        barrierAction: "truncate",
        defaultDate: ["2016-01-13", "2016-01-17"],
      });

      fp.set("barrier", ["2016-01-15"]);

      expect(fp.selectedDates.map((d) => calendarDayKey(d))).toEqual([
        "2016-01-13",
        "2016-01-14",
      ]);
      expect(fp.input.value).toBe("2016-01-13 to 2016-01-14");
      expect(lastNotice()).toMatchObject({
        source: "config",
        outcome: "truncated",
        barrierDate: "2016-01-15",
      });
    });

    it("leaves a valid range untouched when the new barrier is outside the path", () => {
      makeInstance({
        mode: "range",
        defaultDate: ["2016-01-13", "2016-01-17"],
      });

      fp.set({ barrier: ["2016-01-20", "2016-02-01"] });

      expect(fp.input.value).toBe("2016-01-13 to 2016-01-17");
      expect(notices).toHaveLength(0);
    });

    it("redraws multi-panel calendars after a runtime barrier change", () => {
      makeInstance({ mode: "range", showMonths: 2 });
      fp.setDate("2016-01-25");

      fp.set("barrier", ["2016-02-10"]);

      const wall = cellFor(2016, 2, 10);
      expect(wall.classList.contains("flatpickr-barrier")).toBe(true);
      expect(fp.daysContainer!.children).toHaveLength(2);
    });
  });

  describe("demo", () => {
    it("ships a barrier calendar demo page", () => {
      const demoPath = join(__dirname, "../../barrier-demo.html");
      expect(existsSync(demoPath)).toBe(true);
      const html = readFileSync(demoPath, "utf8");
      expect(html).toContain("barrier");
      expect(html).toContain("flatpickr.css");
      expect(html).toContain("flatpickr.js");
    });
  });
});
