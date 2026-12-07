## flatpickr - javascript datetime picker
[![Actions Status](https://github.com/flatpickr/flatpickr/workflows/GitHub%20Actions/badge.svg)](https://github.com/flatpickr/flatpickr/actions)

[![Coverage](https://coveralls.io/repos/github/chmln/flatpickr/badge.svg?branch=master)](https://coveralls.io/github/chmln/flatpickr)
[![npm version](https://badge.fury.io/js/flatpickr.svg)](https://www.npmjs.com/package/flatpickr)
[![CDNJS](https://img.shields.io/cdnjs/v/flatpickr.svg)](https://cdnjs.com/libraries/flatpickr)
[![License](https://img.shields.io/badge/license-MIT-blue.svg?style=plastic)](https://raw.githubusercontent.com/flatpickr/flatpickr/master/LICENSE.md)


![blue](https://cloud.githubusercontent.com/assets/11352152/14549371/3cbb65da-028d-11e6-976d-a6f63f32061f.PNG)
![green](https://cloud.githubusercontent.com/assets/11352152/14549373/3cbe975a-028d-11e6-9192-43975f0146da.PNG)
![confetti](https://cloud.githubusercontent.com/assets/11352152/14549440/de9bf55e-028d-11e6-9271-46782a99efea.PNG)
![red](https://cloud.githubusercontent.com/assets/11352152/14549374/3cc01102-028d-11e6-9ff4-0cf208a310c4.PNG)
![default](https://cloud.githubusercontent.com/assets/11352152/14549370/3cadb750-028d-11e6-818d-c6a1bc6349fc.PNG)
![dark](https://cloud.githubusercontent.com/assets/11352152/14549372/3cbc8514-028d-11e6-8daf-ec1ba01c9d7e.PNG)


## Motivation
Almost every large SPA or project involves date and time input. Browser's native implementations of those are inconsistent and limited in functionality. Most other libraries require you to pull in heavy dependencies like jQuery, Bootstrap, and moment.js. I wanted something that was good-looking out of the box, dependency-free, powerful, and extensible.

Feature overview:

- Dependency-free (no bloated bundles)
- Simple, polished UX
- Date + time input
- Range selections
- Ability to select multiple dates
- Can be used as just a time picker
- Display dates in a human-friendly format
- Easily disable specific dates, date ranges, or any date using arbitrary logic
- Week numbers
- 51 locales
- 8 colorful themes (incl. dark and material)
- Numerous plugins
- Libraries available for React, Angular, Vue, Ember, and more

![](https://user-images.githubusercontent.com/11352152/36033089-f37dc1d0-0d7d-11e8-8ec4-c7a56d1ff92e.png)

flatpickr provides more functionality at a fraction of the size of other libraries.

## Compatibility
IE9 and up, Edge, iOS Safari 6+, Chrome 8+, Firefox 6+

## Install & Use

Demos and documentation: https://flatpickr.js.org

See also:
* [angular2+-flatpickr addon](https://github.com/mezoistvan/ng2-flatpickr)
* [angularJS-flatpickr addon](https://www.npmjs.com/package/angular-flatpickr)
* [ember-flatpickr addon](https://www.npmjs.com/package/ember-flatpickr)
* [Preact Component](https://github.com/molnarmark/preact-flatpickr)
* [React Component](https://github.com/coderhaoxin/react-flatpickr)
* [Stimulus.js Controller](https://github.com/adrienpoly/stimulus-flatpickr)
* [Svelte Component](https://github.com/jacobmischka/svelte-flatpickr)
* [vue-flatpickr component](https://github.com/ankurk91/vue-flatpickr-component)
* [lit-flatpickr component](https://github.com/Matsuuu/lit-flatpickr)

## Form reset integration (`respectFormReset`)

By default Flatpickr does not react to a native form reset: the browser restores the input's default text, while `selectedDates`, `latestSelectedDateObj` and the calendar keep the current selection. Set the opt-in `respectFormReset: true` option to restore the date snapshot captured when the instance finished initializing whenever a native form reset completes without being canceled.

```js
const fp = flatpickr('#date', {
  respectFormReset: true,
  dateFormat: 'Y-m-d',
  defaultDate: '2024-01-10',
});

// After the user picks another date (via setDate, a calendar click or
// typed input), a reset restores 2024-01-10 everywhere:
document.querySelector('form').reset();
```

It supports single-date pickers and date ranges created with the `rangePlugin` (with `enableTime: false`). For a range, the original submit input, the `altInput` display field (when `altInput` is used) and the range plugin's second input are all restored to the same initial pair, along with `selectedDates`, `latestSelectedDateObj`, the range highlights and the calendar's next-open position:

```js
flatpickr('#range-start', {
  respectFormReset: true,
  dateFormat: 'Y-m-d',
  defaultDate: ['2024-01-10', '2024-01-20'],
  plugins: [rangePlugin({ input: '#range-end' })],
});
```

Semantics:

- **Init snapshot is fixed.** The snapshot is taken once after initialization (including plugin `onReady` work). Later `setDate` calls, mouse selection and manual input edits never replace it; an empty initial value restores to empty.
- **Rules are re-checked on restore.** The snapshot is re-validated against the current `minDate`/`maxDate` and `enable`/`disable` rules. For a range the pair is all-or-nothing: if either default endpoint is no longer selectable the whole pair is cleared — a surviving endpoint is never filtered out and promoted to a new start date.
- **Silent restoration.** No `onChange` hook and no native `input`/`change` events are emitted. Transient range hover candidates and the range plugin's dual-end cache, focus flag and pending focus/clear timers are reset. The calendar is closed and focus is not moved.
- **Cancellation is honored by the event's final result.** If any `reset` listener calls `preventDefault()`, the value, selection and open state stay exactly as they were. A `<button type="reset">` and a programmatic `form.reset()` behave identically.
- **Ownership follows the live original input.** Ownership is resolved from the original input's live `input.form`, so both the `form` attribute referencing an external form and moving the control into another form are supported. The two `rangePlugin` endpoints respond to a reset only when they belong to the same non-null form; if their ownership differs, the pair is not reset. A move or destroy happening after the reset event but before the deferred restore cannot make the old form or a destroyed instance write state back.
- **Default behavior is unchanged.** `respectFormReset` defaults to `false`; instances with the option off and other forms keep the native behavior.

The feature is covered by `support/reset.test.js`, which exercises real DOM `reset` events and the browser default action, dual-end and `altInput` fields, invalidated default dates, cancellation, moving nodes and destruction:

```sh
node support/run.mjs support/reset.test.js
```

## Supporting flatpickr

flatpickr will never change its license, pester users for donations, or engage in other user-hostile behavior.

Nevertheless, if you enjoyed working with this library or if its made your life easier, you can buy me a cup of coffee :)

<a href='https://ko-fi.com/A3381DJ9' target='_blank'><img height='36' style='border:0px;height:36px;' src='https://az743702.vo.msecnd.net/cdn/kofi4.png?v=0' border='0' alt='Buy Me a Coffee at ko-fi.com' /></a>
