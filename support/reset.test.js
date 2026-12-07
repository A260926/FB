/*
 * Tests for the opt-in `respectFormReset` option.
 *
 * Runs under `node support/run.mjs support/reset.test.js` inside the real
 * jsdom window with the production-transpiled flatpickr + rangePlugin.
 * Every scenario uses real DOM reset events (form.reset() and reset buttons),
 * the browser's default reset action, real clicks on calendar day cells and
 * live form ownership (input.form / moving nodes).
 */
(async function () {
  const check = window.check;
  const tick = (ms = 0) => new Promise((resolve) => setTimeout(resolve, ms));
  const ymd = (fp, d) => fp.formatDate(d, "Y-m-d");
  const pair = (fp) => fp.selectedDates.map((d) => ymd(fp, d));

  function dayCell(fp, year, month, day) {
    return Array.from(
      fp.daysContainer.querySelectorAll(".flatpickr-day")
    ).find(
      (el) =>
        el.dateObj &&
        el.dateObj.getFullYear() === year &&
        el.dateObj.getMonth() === month &&
        el.dateObj.getDate() === day
    );
  }

  function eventSpy(el) {
    const counts = { change: 0, input: 0 };
    const handler = (e) => {
      counts[e.type] += 1;
    };
    el.addEventListener("change", handler);
    el.addEventListener("input", handler);
    return {
      counts,
      detach() {
        el.removeEventListener("change", handler);
        el.removeEventListener("input", handler);
      },
    };
  }

  function makeForm(withResetButton) {
    const form = document.createElement("form");
    let resetBtn = null;
    if (withResetButton) {
      resetBtn = document.createElement("button");
      resetBtn.type = "reset";
      resetBtn.textContent = "Reset";
      form.appendChild(resetBtn);
    }
    document.body.appendChild(form);
    return { form, resetBtn };
  }

  function makeInput(name) {
    const input = document.createElement("input");
    if (name) input.name = name;
    return input;
  }

  // -----------------------------------------------------------------------
  // 1. Single picker: reset restores the init snapshot; later setDate and
  //    repeated resets never overwrite that snapshot; reset is silent.
  // -----------------------------------------------------------------------
  {
    const { form } = makeForm();
    const input = makeInput();
    form.appendChild(input);

    let changes = 0;
    const fp = flatpickr(input, {
      respectFormReset: true,
      animate: false,
      disableMobile: true,
      dateFormat: "Y-m-d",
      defaultDate: "2024-01-10",
      onChange: () => changes++,
    });

    check(input.value === "2024-01-10", "single reset: initial input value");
    check(
      fp.selectedDates.length === 1 && ymd(fp, fp.selectedDates[0]) === "2024-01-10",
      "single reset: initial selectedDates snapshot"
    );

    const spy = eventSpy(input);
    fp.setDate("2024-01-22", true);
    check(input.value === "2024-01-22" && changes === 1, "single reset: setDate updates value and emits once");
    spy.counts.change = 0;
    spy.counts.input = 0;

    form.reset();
    await tick(20);

    check(input.value === "2024-01-10", "single reset: input text restored to init snapshot");
    check(
      fp.selectedDates.length === 1 && ymd(fp, fp.selectedDates[0]) === "2024-01-10",
      "single reset: selectedDates restored"
    );
    check(
      fp.latestSelectedDateObj && ymd(fp, fp.latestSelectedDateObj) === "2024-01-10",
      "single reset: latestSelectedDateObj restored"
    );
    check(changes === 1, "single reset: no onChange fired during reset");
    check(
      spy.counts.change === 0 && spy.counts.input === 0,
      "single reset: no native change/input events during reset"
    );
    spy.detach();

    // The snapshot is fixed at initialization: a later edit and another
    // reset must still return to the original date.
    fp.setDate("2024-12-31", true);
    form.reset();
    await tick(20);
    check(input.value === "2024-01-10", "single reset: repeated reset still returns to the original snapshot");
    check(ymd(fp, fp.selectedDates[0]) === "2024-01-10", "single reset: snapshot never overwritten by setDate");

    fp.destroy();
    form.remove();
  }

  // -----------------------------------------------------------------------
  // 2. Empty initial value: reset restores the empty state as well.
  // -----------------------------------------------------------------------
  {
    const { form } = makeForm();
    const input = makeInput();
    form.appendChild(input);

    const fp = flatpickr(input, {
      respectFormReset: true,
      animate: false,
      disableMobile: true,
      dateFormat: "Y-m-d",
    });

    check(input.value === "" && fp.selectedDates.length === 0, "empty reset: starts empty");

    fp.setDate("2024-02-02", true);
    check(input.value === "2024-02-02", "empty reset: value changed");

    form.reset();
    await tick(20);

    check(input.value === "", "empty reset: input restored to empty");
    check(
      fp.selectedDates.length === 0 && fp.latestSelectedDateObj === undefined,
      "empty reset: selectedDates and latestSelectedDateObj cleared"
    );

    fp.destroy();
    form.remove();
  }

  // -----------------------------------------------------------------------
  // 3. rangePlugin pair, canonical 10..20 -> 12..25 via real day clicks,
  //    then form.reset(): both inputs, submit value state, selection,
  //    highlights and view position return to the initial pair; no events,
  //    no focus steal, no stale caches/timers.
  // -----------------------------------------------------------------------
  {
    const { form } = makeForm(true);
    const start = makeInput("rangeStart");
    const end = makeInput("rangeEnd");
    form.appendChild(start);
    form.appendChild(end);

    let changes = 0;
    const fp = flatpickr(start, {
      plugins: [rangePlugin({ input: end })],
      respectFormReset: true,
      animate: false,
      disableMobile: true,
      dateFormat: "Y-m-d",
      defaultDate: ["2024-01-10", "2024-01-20"],
      minDate: "2024-01-01",
      maxDate: "2024-03-31",
      onChange: () => changes++,
    });

    const initView = { year: fp.currentYear, month: fp.currentMonth };
    check(start.value === "2024-01-10" && end.value === "2024-01-20", "range reset: initial two endpoints");
    check(JSON.stringify(pair(fp)) === JSON.stringify(["2024-01-10", "2024-01-20"]), "range reset: initial pair state");

    // Real mouse-style selection: focus the first input and click Jan 12,
    // which adjusts the start while keeping the cached end (Jan 20).
    start.focus();
    await tick(0);
    check(fp.isOpen === true, "range reset: first input opens the shared calendar");
    const d12 = dayCell(fp, 2024, 0, 12);
    check(!!d12 && !d12.classList.contains("flatpickr-disabled"), "range reset: Jan 12 cell is available");
    d12.click();
    await tick(20);
    check(start.value === "2024-01-12" && end.value === "2024-01-20", "range reset: click Jan 12 moves start only");

    // Focus the second input and click Jan 25 to move the end.
    end.focus();
    await tick(0);
    const d25 = dayCell(fp, 2024, 0, 25);
    check(!!d25 && !d25.classList.contains("flatpickr-disabled"), "range reset: Jan 25 cell is available");
    d25.click();
    await tick(20);
    check(start.value === "2024-01-12" && end.value === "2024-01-25", "range reset: clicks produce 12..25");
    check(JSON.stringify(pair(fp)) === JSON.stringify(["2024-01-12", "2024-01-25"]), "range reset: modified pair in selectedDates");
    check(changes === 2, "range reset: two endpoint clicks emitted two onChange calls");

    const activeBeforeReset = document.activeElement;
    const spyStart = eventSpy(start);
    const spyEnd = eventSpy(end);

    // Programmatic form.reset() must behave exactly like the reset button.
    form.reset();
    await tick(30);

    check(start.value === "2024-01-10" && end.value === "2024-01-20", "range reset: both inputs back to 10..20");
    check(JSON.stringify(pair(fp)) === JSON.stringify(["2024-01-10", "2024-01-20"]), "range reset: selectedDates back to the snapshot pair");
    check(ymd(fp, fp.latestSelectedDateObj) === "2024-01-20", "range reset: latestSelectedDateObj is the restored end");
    check(changes === 2, "range reset: reset emits no onChange");
    check(
      spyStart.counts.change === 0 && spyStart.counts.input === 0 &&
        spyEnd.counts.change === 0 && spyEnd.counts.input === 0,
      "range reset: no native change/input events on either endpoint"
    );
    check(fp.isOpen === false, "range reset: calendar closed after restore");
    check(document.activeElement === activeBeforeReset, "range reset: restore does not move focus");
    check(
      fp.currentYear === initView.year && fp.currentMonth === initView.month,
      "range reset: calendar view position restored to init completion"
    );

    const c10 = dayCell(fp, 2024, 0, 10);
    const c20 = dayCell(fp, 2024, 0, 20);
    const c15 = dayCell(fp, 2024, 0, 15);
    const c12 = dayCell(fp, 2024, 0, 12);
    const c25 = dayCell(fp, 2024, 0, 25);
    check(!!c10 && c10.classList.contains("selected") && c10.classList.contains("startRange"), "range reset: Jan 10 carries selected/startRange");
    check(!!c20 && c20.classList.contains("selected") && c20.classList.contains("endRange"), "range reset: Jan 20 carries selected/endRange");
    check(!!c15 && c15.classList.contains("inRange"), "range reset: Jan 15 carries inRange highlight");
    check(
      c12 && !c12.classList.contains("selected") && !c12.classList.contains("startRange") && !c12.classList.contains("endRange"),
      "range reset: old start Jan 12 is no longer an endpoint"
    );
    check(
      c25 && !c25.classList.contains("selected") && !c25.classList.contains("startRange") && !c25.classList.contains("endRange"),
      "range reset: old end Jan 25 is no longer highlighted"
    );

    // Reopening the calendar lands on the restored initial month. The start
    // input still holds focus from the click flow, so blur first to make the
    // focus-open path fire again (a real user would click or refocus).
    start.blur();
    await tick(0);
    start.focus();
    await tick(0);
    check(fp.isOpen === true, "range reset: calendar reopens after reset");
    check(!!dayCell(fp, 2024, 0, 10), "range reset: reopened calendar renders the snapshot start month");
    fp.close();

    spyStart.detach();
    spyEnd.detach();
    fp.destroy();
    form.remove();
  }

  // -----------------------------------------------------------------------
  // 4. A real reset button (activation behavior) is identical to
  //    form.reset().
  // -----------------------------------------------------------------------
  {
    const { form, resetBtn } = makeForm(true);
    const input = makeInput();
    form.appendChild(input);

    const fp = flatpickr(input, {
      respectFormReset: true,
      animate: false,
      disableMobile: true,
      dateFormat: "Y-m-d",
      defaultDate: "2024-06-01",
    });

    fp.setDate("2024-06-18", true);
    await tick(0);
    check(input.value === "2024-06-18", "reset button: modified value before click");

    resetBtn.click();
    await tick(20);

    check(input.value === "2024-06-01", "reset button: clicking type=reset restores the snapshot");
    check(ymd(fp, fp.selectedDates[0]) === "2024-06-01", "reset button: selectedDates restored");

    fp.destroy();
    form.remove();
  }

  // -----------------------------------------------------------------------
  // 5. altInput: the hidden original submit field and the visible altInput
  //    both restore; also covers an external form via the form attribute.
  // -----------------------------------------------------------------------
  {
    const { form } = makeForm();
    const original = makeInput();
    form.appendChild(original);

    let changes = 0;
    const fp = flatpickr(original, {
      respectFormReset: true,
      animate: false,
      disableMobile: true,
      altInput: true,
      altFormat: "F j, Y",
      dateFormat: "Y-m-d",
      defaultDate: "2024-01-10",
      onChange: () => changes++,
    });
    const display = fp.altInput;

    check(original.type === "hidden", "altInput: original field becomes the hidden submit field");
    check(original.value === "2024-01-10", "altInput: raw submit value uses dateFormat");
    check(display && display.value === "January 10, 2024", "altInput: display field uses altFormat");

    fp.setDate("2024-03-05", true);
    check(original.value === "2024-03-05" && display.value === "March 5, 2024", "altInput: both fields update after setDate");

    form.reset();
    await tick(20);

    check(original.value === "2024-01-10", "altInput reset: original submit field restored");
    check(display.value === "January 10, 2024", "altInput reset: display field restored");
    check(ymd(fp, fp.selectedDates[0]) === "2024-01-10", "altInput reset: selectedDates restored");
    check(changes === 1, "altInput reset: silent (no extra onChange)");

    fp.destroy();
    form.remove();
  }

  {
    const extForm = document.createElement("form");
    extForm.id = "reset-external-form";
    document.body.appendChild(extForm);

    const external = makeInput();
    external.setAttribute("form", "reset-external-form");
    document.body.appendChild(external);

    const fp = flatpickr(external, {
      respectFormReset: true,
      animate: false,
      disableMobile: true,
      dateFormat: "Y-m-d",
      defaultDate: "2024-07-07",
    });

    check(external.form === extForm, "form attribute: input is owned by the external form");

    fp.setDate("2024-07-19", true);
    extForm.reset();
    await tick(20);

    check(external.value === "2024-07-07", "form attribute: external form reset restores snapshot");
    check(ymd(fp, fp.selectedDates[0]) === "2024-07-07", "form attribute: selection restored");

    fp.destroy();
    extForm.remove();
    external.remove();
  }

  // -----------------------------------------------------------------------
  // 6. Re-validation against current rules: an invalidated range endpoint
  //    clears the whole pair (never keeps the survivor as a new start);
  //    a tightened minDate and an initially-invalid default behave likewise.
  // -----------------------------------------------------------------------
  {
    const { form } = makeForm();
    const start = makeInput();
    const end = makeInput();
    form.appendChild(start);
    form.appendChild(end);

    const fp = flatpickr(start, {
      plugins: [rangePlugin({ input: end })],
      respectFormReset: true,
      animate: false,
      disableMobile: true,
      dateFormat: "Y-m-d",
      defaultDate: ["2024-01-10", "2024-01-20"],
      minDate: "2024-01-01",
      maxDate: "2024-02-29",
    });

    // The snapshot end (Jan 20) becomes disabled after initialization.
    fp.set("disable", [{ from: "2024-01-18", to: "2024-01-22" }]);
    fp.setDate(["2024-01-12", "2024-01-25"], true);
    check(start.value === "2024-01-12" && end.value === "2024-01-25", "invalid range: modified pair committed");

    form.reset();
    await tick(20);

    check(start.value === "" && end.value === "", "invalid range: whole pair cleared when a snapshot endpoint is disabled");
    check(fp.selectedDates.length === 0, "invalid range: no surviving endpoint promoted to start");
    check(
      fp.daysContainer.querySelectorAll(".flatpickr-day.selected").length === 0,
      "invalid range: calendar has no selected days after all-or-nothing clear"
    );

    fp.destroy();
    form.remove();
  }

  {
    const { form } = makeForm();
    const input = makeInput();
    form.appendChild(input);

    const fp = flatpickr(input, {
      respectFormReset: true,
      animate: false,
      disableMobile: true,
      dateFormat: "Y-m-d",
      defaultDate: "2024-01-10",
      minDate: "2024-01-01",
    });

    // Tighten minDate so the immutable snapshot date is no longer selectable.
    fp.set("minDate", "2024-01-15");
    fp.setDate("2024-01-20", true);
    check(input.value === "2024-01-20", "invalid single: modified value before reset");

    form.reset();
    await tick(20);

    check(input.value === "", "invalid single: snapshot failing current minDate restores empty");
    check(fp.selectedDates.length === 0, "invalid single: selection empty");

    fp.destroy();
    form.remove();
  }

  {
    const { form } = makeForm();
    const input = makeInput();
    form.appendChild(input);

    // Default date is already invalid under the initial rules: the snapshot
    // itself is empty and reset must restore empty.
    const fp = flatpickr(input, {
      respectFormReset: true,
      animate: false,
      disableMobile: true,
      dateFormat: "Y-m-d",
      defaultDate: "2024-01-10",
      minDate: "2024-02-01",
    });

    check(input.value === "" && fp.selectedDates.length === 0, "invalid init: invalid default preload is filtered at init");

    fp.setDate("2024-02-10", true);
    form.reset();
    await tick(20);

    check(input.value === "" && fp.selectedDates.length === 0, "invalid init: reset restores the empty init snapshot");

    fp.destroy();
    form.remove();
  }

  // -----------------------------------------------------------------------
  // 7. Cancellation: a reset listener calling preventDefault() (even after
  //    the picker was created) leaves value, selection and open state as-is.
  // -----------------------------------------------------------------------
  {
    const { form } = makeForm();
    const input = makeInput();
    form.appendChild(input);

    const fp = flatpickr(input, {
      respectFormReset: true,
      animate: false,
      disableMobile: true,
      dateFormat: "Y-m-d",
      defaultDate: "2024-01-10",
    });

    input.focus();
    await tick(0);
    check(fp.isOpen === true, "cancel: calendar is open before the canceled reset");

    fp.setDate("2024-01-22", false);
    const before = {
      value: input.value,
      dates: JSON.stringify(pair(fp)),
      open: fp.isOpen,
      openClass: fp.calendarContainer.classList.contains("open"),
    };

    form.addEventListener("reset", (e) => e.preventDefault());
    form.reset();
    await tick(20);

    check(input.value === before.value && input.value === "2024-01-22", "cancel: input value unchanged after preventDefault");
    check(JSON.stringify(pair(fp)) === before.dates, "cancel: selectedDates unchanged");
    check(fp.isOpen === before.open && fp.isOpen === true, "cancel: calendar open state unchanged");
    check(
      fp.calendarContainer.classList.contains("open") === before.openClass,
      "cancel: calendar open class unchanged"
    );

    fp.destroy();
    form.remove();
  }

  // -----------------------------------------------------------------------
  // 8. Live ownership via input.form: moving the control to another form
  //    makes the old form's reset a no-op for it and the new form's reset
  //    restore the snapshot. Races (move/destroy between event and deferred
  //    restore) must not write back.
  // -----------------------------------------------------------------------
  {
    const formA = document.createElement("form");
    const formB = document.createElement("form");
    const input = makeInput();
    formA.appendChild(input);
    document.body.appendChild(formA);
    document.body.appendChild(formB);

    const fp = flatpickr(input, {
      respectFormReset: true,
      animate: false,
      disableMobile: true,
      dateFormat: "Y-m-d",
      defaultDate: "2024-05-05",
    });

    fp.setDate("2024-05-09", true);

    // Move the control into another form after initialization.
    formB.appendChild(input);
    check(input.form === formB, "move: live input.form follows the moved node");

    formA.reset();
    await tick(20);
    check(input.value === "2024-05-09", "move: reset of the old form does not restore");
    check(ymd(fp, fp.selectedDates[0]) === "2024-05-09", "move: selection untouched by the old form");

    formB.reset();
    await tick(20);
    check(input.value === "2024-05-05", "move: reset of the new owner form restores snapshot");
    check(ymd(fp, fp.selectedDates[0]) === "2024-05-05", "move: selection restored through the new form");

    fp.destroy();
    formA.remove();
    formB.remove();
  }

  // Move happening in the gap between the reset event and the deferred
  // restoration: the old form must not receive a write-back.
  {
    const formA = document.createElement("form");
    const formB = document.createElement("form");
    const input = makeInput();
    formA.appendChild(input);
    document.body.appendChild(formA);
    document.body.appendChild(formB);

    const fp = flatpickr(input, {
      respectFormReset: true,
      animate: false,
      disableMobile: true,
      dateFormat: "Y-m-d",
      defaultDate: "2024-06-01",
    });

    fp.setDate("2024-06-11", true);

    formA.reset();
    formB.appendChild(input); // synchronous move before the microtask restore
    await tick(20);

    check(ymd(fp, fp.selectedDates[0]) === "2024-06-11", "race move: snapshot is not written back after ownership changed");
    check(input.value === "", "race move: native clear of the old reset stands and restore was skipped");

    fp.destroy();
    formA.remove();
    formB.remove();
  }

  // Destroy in the gap between the reset event and the deferred restore.
  {
    const { form } = makeForm();
    const input = makeInput();
    form.appendChild(input);

    const fp = flatpickr(input, {
      respectFormReset: true,
      animate: false,
      disableMobile: true,
      dateFormat: "Y-m-d",
      defaultDate: "2024-07-07",
    });

    fp.setDate("2024-07-18", true);
    form.reset();
    fp.destroy(); // before the deferred restoration runs
    await tick(20);

    check(
      fp.selectedDates.map((d) => fp.formatDate(d, "Y-m-d")).join(",") === "2024-07-18",
      "race destroy: destroyed instance state is not overwritten by the pending restore"
    );

    form.remove();
  }

  // -----------------------------------------------------------------------
  // 9. rangePlugin endpoints in different (non-null) forms do not respond
  //    as a pair to either form's reset.
  // -----------------------------------------------------------------------
  {
    const formR1 = document.createElement("form");
    const formR2 = document.createElement("form");
    const start = makeInput();
    const end = makeInput();
    formR1.appendChild(start);
    formR2.appendChild(end);
    document.body.appendChild(formR1);
    document.body.appendChild(formR2);

    const fp = flatpickr(start, {
      plugins: [rangePlugin({ input: end })],
      respectFormReset: true,
      animate: false,
      disableMobile: true,
      dateFormat: "Y-m-d",
      defaultDate: ["2024-01-10", "2024-01-20"],
    });

    check(start.form === formR1 && end.form === formR2, "split forms: endpoints belong to different forms");

    fp.setDate(["2024-01-12", "2024-01-25"], true);
    check(start.value === "2024-01-12" && end.value === "2024-01-25", "split forms: modified pair");

    formR1.reset();
    await tick(20);
    check(
      JSON.stringify(pair(fp)) === JSON.stringify(["2024-01-12", "2024-01-25"]),
      "split forms: pair is not restored when endpoint ownership differs"
    );
    check(end.value === "2024-01-25", "split forms: peer field is untouched by the original form reset");
    check(start.value === "", "split forms: native reset of the original field still clears its text");

    formR2.reset();
    await tick(20);
    check(
      JSON.stringify(pair(fp)) === JSON.stringify(["2024-01-12", "2024-01-25"]),
      "split forms: reset of the peer form does not drive the pair restore"
    );

    fp.destroy();
    formR1.remove();
    formR2.remove();
  }

  // -----------------------------------------------------------------------
  // 10. Defaults and isolation: the option defaults to false and keeps the
  //     native-only behavior; enabled instances in other forms are isolated.
  // -----------------------------------------------------------------------
  {
    const { form } = makeForm();
    const input = makeInput();
    form.appendChild(input);

    const fp = flatpickr(input, {
      animate: false,
      disableMobile: true,
      dateFormat: "Y-m-d",
      defaultDate: "2024-01-10",
    });

    check(fp.config.respectFormReset === false, "default off: respectFormReset defaults to false");

    fp.setDate("2024-01-22", true);
    form.reset();
    await tick(20);

    check(input.value === "", "default off: native reset clears only the input text");
    check(
      fp.selectedDates.length === 1 && ymd(fp, fp.selectedDates[0]) === "2024-01-22",
      "default off: flatpickr selection keeps its working state"
    );

    fp.destroy();
    form.remove();
  }

  {
    const form1 = document.createElement("form");
    const form2 = document.createElement("form");
    const i1 = makeInput();
    const i2 = makeInput();
    form1.appendChild(i1);
    form2.appendChild(i2);
    document.body.appendChild(form1);
    document.body.appendChild(form2);

    const fp1 = flatpickr(i1, {
      respectFormReset: true,
      animate: false,
      disableMobile: true,
      dateFormat: "Y-m-d",
      defaultDate: "2024-02-01",
    });
    const fp2 = flatpickr(i2, {
      respectFormReset: true,
      animate: false,
      disableMobile: true,
      dateFormat: "Y-m-d",
      defaultDate: "2024-02-02",
    });

    fp1.setDate("2024-02-11", false);
    fp2.setDate("2024-02-12", false);

    form1.reset();
    await tick(20);

    check(i1.value === "2024-02-01", "isolation: resetting form1 restores fp1");
    check(i2.value === "2024-02-12", "isolation: fp2 in form2 is untouched");
    check(ymd(fp2, fp2.selectedDates[0]) === "2024-02-12", "isolation: fp2 selection untouched");

    fp1.destroy();
    fp2.destroy();
    form1.remove();
    form2.remove();
  }

  // -----------------------------------------------------------------------
  // 11. Manual input editing (allowInput + blur commit) never replaces the
  //     initialization snapshot.
  // -----------------------------------------------------------------------
  {
    const { form } = makeForm();
    const input = makeInput();
    form.appendChild(input);

    const fp = flatpickr(input, {
      respectFormReset: true,
      allowInput: true,
      animate: false,
      disableMobile: true,
      dateFormat: "Y-m-d",
      defaultDate: "2024-01-10",
    });

    input.value = "2024-09-09";
    input.dispatchEvent(new FocusEvent("blur"));
    await tick(0);
    check(input.value === "2024-09-09", "manual edit: typed value is committed on blur");
    check(ymd(fp, fp.selectedDates[0]) === "2024-09-09", "manual edit: selection follows the edit");

    form.reset();
    await tick(20);

    check(input.value === "2024-01-10", "manual edit: reset returns to the init snapshot");
    check(ymd(fp, fp.selectedDates[0]) === "2024-01-10", "manual edit: snapshot was not overwritten by typing");

    fp.destroy();
    form.remove();
  }

  // -----------------------------------------------------------------------
  // 12. Cross-month range: view position and the rangePlugin dual-end cache
  //     are restored to the initial pair, and a post-reset click reconciles
  //     against the restored cache rather than the pre-reset pair.
  // -----------------------------------------------------------------------
  {
    const { form } = makeForm();
    const start = makeInput();
    const end = makeInput();
    form.appendChild(start);
    form.appendChild(end);

    const fp = flatpickr(start, {
      plugins: [rangePlugin({ input: end })],
      respectFormReset: true,
      animate: false,
      disableMobile: true,
      dateFormat: "Y-m-d",
      defaultDate: ["2024-01-10", "2024-02-20"],
    });

    const initView = { year: fp.currentYear, month: fp.currentMonth };
    check(initView.month === 1, "cross-month: init-completion view is anchored at the Feb end");

    fp.setDate(["2024-03-01", "2024-03-28"], true);
    check(fp.currentMonth === 2, "cross-month: modified pair moves the view to March");
    check(start.value === "2024-03-01" && end.value === "2024-03-28", "cross-month: modified endpoints");

    form.reset();
    await tick(20);

    check(start.value === "2024-01-10" && end.value === "2024-02-20", "cross-month: endpoints restored across months");
    check(
      fp.currentYear === initView.year && fp.currentMonth === initView.month,
      "cross-month: view position restored to init completion (February)"
    );

    const feb20 = dayCell(fp, 2024, 1, 20);
    check(!!feb20 && feb20.classList.contains("selected") && feb20.classList.contains("endRange"), "cross-month: Feb 20 end highlight rendered in restored view");

    // Reopen from the start input and adjust Jan 15: the plugin cache must
    // be the restored [Jan 10, Feb 20] pair, not the pre-reset [Mar 1, Mar 28].
    start.focus();
    await tick(0);
    check(fp.currentMonth === 0 && !!dayCell(fp, 2024, 0, 10), "cross-month: start focus opens the January start month");

    const jan15 = dayCell(fp, 2024, 0, 15);
    jan15.click();
    await tick(20);
    check(start.value === "2024-01-15" && end.value === "2024-02-20", "cross-month: post-reset click reconciles with restored dual-end cache");
    check(JSON.stringify(pair(fp)) === JSON.stringify(["2024-01-15", "2024-02-20"]), "cross-month: pair after post-reset click is correct");

    fp.destroy();
    form.remove();
  }

  // -----------------------------------------------------------------------
  // 13. rangePlugin together with altInput: the hidden original submit field
  //     keeps the joined machine range, while the alt display field and the
  //     plugin second input show the two readable endpoints. All three must
  //     restore to the same initial result.
  // -----------------------------------------------------------------------
  {
    const { form } = makeForm();
    const start = makeInput();
    const end = makeInput();
    form.appendChild(start);
    form.appendChild(end);

    const fp = flatpickr(start, {
      plugins: [rangePlugin({ input: end })],
      respectFormReset: true,
      animate: false,
      disableMobile: true,
      altInput: true,
      altFormat: "F j, Y",
      dateFormat: "Y-m-d",
      defaultDate: ["2024-01-10", "2024-01-20"],
    });
    const alt = fp.altInput;

    check(start.type === "hidden", "range+alt: original input is the hidden submit field");
    check(start.value === "2024-01-10 to 2024-01-20", "range+alt: raw submit field holds the joined machine pair");
    check(alt.value === "January 10, 2024", "range+alt: alt display field shows the start endpoint");
    check(end.value === "January 20, 2024", "range+alt: second input shows the end endpoint in alt format");

    fp.setDate(["2024-02-01", "2024-02-28"], true);
    check(start.value === "2024-02-01 to 2024-02-28", "range+alt: modified raw submit value");
    check(alt.value === "February 1, 2024" && end.value === "February 28, 2024", "range+alt: modified display endpoints");

    form.reset();
    await tick(20);

    check(start.value === "2024-01-10 to 2024-01-20", "range+alt reset: raw submit field restored");
    check(alt.value === "January 10, 2024", "range+alt reset: alt display field restored to start");
    check(end.value === "January 20, 2024", "range+alt reset: second input restored to end");
    check(JSON.stringify(pair(fp)) === JSON.stringify(["2024-01-10", "2024-01-20"]), "range+alt reset: selectedDates pair restored");
    check(fp.isOpen === false, "range+alt reset: calendar closed");

    fp.destroy();
    form.remove();
  }

  window.done();
})().catch(window.fail);
