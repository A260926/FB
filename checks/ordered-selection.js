// Interaction-ordered multiple selection checks.
//
// Runs against the real Select2 sources and a real DOM (jsdom) through the
// harness in checks/run.cjs. Every assertion goes through
// h.check(group, condition, label) and is split into six groups:
// source_order, navigation, reorder, reconcile, reset, compat.
window.runChecks = async function (h) {
  const $ = window.jQuery;
  const KEYS = {
    BACKSPACE: 8,
    ESC: 27,
    LEFT: 37,
    RIGHT: 39,
    DELETE: 46
  };

  const fixture = document.getElementById('fixture');

  function ids(core) {
    return core.data().map(function (item) {
      return item.id;
    });
  }

  function join(core) {
    return ids(core).join(',');
  }

  function item(core, value) {
    return core.dataAdapter.item(
      $(core.$element).find('option[value="' + value + '"]')
    );
  }

  function select(core, value) {
    core.trigger('select', { data: item(core, value) });
  }

  function choiceElements(core) {
    return core.selection.$selection.find('.select2-selection__choice');
  }

  // Values of the rendered tokens, in rendered (visual) order.
  function tokenValues(core) {
    return choiceElements(core)
      .map(function () {
        return $(this)
          .find('.select2-selection__choice__display')
          .attr('id')
          .split('-')
          .pop();
      })
      .get();
  }

  function tokenTexts(core) {
    return choiceElements(core)
      .map(function () {
        return $(this)
          .find('.select2-selection__choice__display')
          .text()
          .trim();
      })
      .get();
  }

  function displayIdFor(core, value) {
    let found = null;

    core.selection
      .$selection.find('.select2-selection__choice__display')
      .each(function () {
        if (this.id.split('-').pop() === value) {
          found = this.id;
          return false;
        }
      });

    return found;
  }

  function activeTail(core) {
    const attr = core.selection.$search.attr('aria-activedescendant');
    return attr == null ? null : attr.split('-').pop();
  }

  function press(core, which, props) {
    core.selection.$search.trigger(
      $.Event(
        'keydown',
        $.extend({ which: which, bubbles: true, cancelable: true }, props || {})
      )
    );
    core.selection.$search.trigger(
      $.Event('keyup', { which: which, bubbles: true, cancelable: true })
    );
  }

  function mount(html, options) {
    fixture.innerHTML = html;
    const s = $('#s');
    s.select2(
      $.extend(
        { closeOnSelect: false, selectionOrder: 'interaction' },
        options || {}
      )
    );
    return [s, s.data('select2')];
  }

  function threeOptions(extra) {
    return (
      '<select id="s" multiple' +
      (extra || '') +
      '>' +
      '<option value="a">Alpha</option>' +
      '<option value="b">Bravo</option>' +
      '<option value="c">Charlie</option>' +
      '</select>'
    );
  }

  // ---------------------------------------------------------------------------
  // source_order: ordering of tokens and of .select2('data')
  // ---------------------------------------------------------------------------

  // Initial mount seeds the ordered selection from the native selected
  // options in their native order.
  fixture.innerHTML =
    '<select id="s" multiple>' +
    '<option value="a" selected>Alpha</option>' +
    '<option value="b">Bravo</option>' +
    '<option value="c" selected>Charlie</option>' +
    '</select>';
  let s = $('#s');
  s.select2({ selectionOrder: 'interaction' });
  let core = s.data('select2');

  h.check(
    'source_order',
    join(core) === 'a,c',
    'initial mount follows native selected option order'
  );
  h.check(
    'source_order',
    tokenValues(core).join(',') === 'a,c',
    'initial tokens render in the same order as data'
  );

  // New selections append at the end regardless of option DOM order; a value
  // removed and selected again is appended to the end.
  [s, core] = mount(threeOptions());
  select(core, 'b');
  select(core, 'a');
  select(core, 'c');
  h.check(
    'source_order',
    join(core) === 'b,a,c',
    'newly selected values append after existing ones (B/A/C)'
  );
  h.check(
    'source_order',
    tokenValues(core).join(',') === 'b,a,c',
    'tokens show the interaction order rather than DOM order'
  );
  h.check(
    'source_order',
    s.find('option').map(function () { return this.value; }).get().join(',') ===
      'a,b,c',
    'reordering never moves the underlying option nodes'
  );

  core.trigger('unselect', { data: item(core, 'a') });
  h.check(
    'source_order',
    join(core) === 'b,c',
    'unselect removes the value without reordering the rest'
  );
  select(core, 'a');
  h.check(
    'source_order',
    join(core) === 'b,c,a',
    'a value selected again after removal is appended last'
  );

  // Native selectedness and form submission keep HTML semantics: the select
  // still reports its selected values in DOM order even though tokens differ.
  h.check(
    'source_order',
    (s.val() || []).join(',') === 'a,b,c',
    'native select value keeps DOM order for form submission'
  );
  h.check(
    'source_order',
    s.find('option').map(function () { return this.selected; }).get().join(',') ===
      'true,true,true',
    'native selected state is untouched by ordering'
  );

  // Labels may be identical as long as option values stay unique.
  [s, core] = mount(
    '<select id="s" multiple>' +
      '<option value="x1">Same</option>' +
      '<option value="x2">Same</option>' +
      '<option value="x3">Other</option>' +
      '</select>'
  );
  select(core, 'x2');
  select(core, 'x1');
  h.check(
    'source_order',
    join(core) === 'x2,x1',
    'distinct values with identical labels keep their own order'
  );
  h.check(
    'source_order',
    tokenTexts(core).join('|') === 'Same|Same',
    'identical labels both render while values stay distinct'
  );

  // Options nested in optgroups keep their group structure; ordering only
  // permutes the internal token order, never the option/optgroup DOM.
  [s, core] = mount(
    '<select id="s" multiple>' +
      '<optgroup label="Group">' +
      '<option value="a">Alpha</option>' +
      '<option value="b">Bravo</option>' +
      '</optgroup>' +
      '<option value="c">Charlie</option>' +
      '</select>'
  );
  select(core, 'b');
  select(core, 'a');
  select(core, 'c');
  h.check(
    'source_order',
    join(core) === 'b,a,c',
    'options inside an optgroup still follow interaction order'
  );
  h.check(
    'source_order',
    s.find('optgroup').length === 1 &&
      s
        .find('optgroup option')
        .map(function () { return this.value; })
        .get()
        .join(',') === 'a,b' &&
      s.find('optgroup option').parent().is('optgroup'),
    'reordering does not move options or change optgroup structure'
  );

  // ArrayAdapter (option-less select fed through the data option) uses the
  // same interaction ordering.
  fixture.innerHTML = '<select id="s" multiple></select>';
  s = $('#s');
  s.select2({
    selectionOrder: 'interaction',
    data: [
      { id: 'a', text: 'Alpha' },
      { id: 'b', text: 'Bravo' },
      { id: 'c', text: 'Charlie' }
    ]
  });
  core = s.data('select2');
  select(core, 'b');
  select(core, 'a');
  select(core, 'c');
  h.check(
    'source_order',
    join(core) === 'b,a,c',
    'ArrayAdapter generated options support interaction ordering'
  );
  h.check(
    'source_order',
    tokenValues(core).join(',') === 'b,a,c',
    'ArrayAdapter tokens follow the interaction order'
  );

  // ---------------------------------------------------------------------------
  // navigation: keyboard token navigation and active descendant
  // ---------------------------------------------------------------------------

  [s, core] = mount(threeOptions());
  select(core, 'a');
  select(core, 'b');
  select(core, 'c');
  const search = core.selection.$search;
  search[0].focus();

  // LTR: an empty, collapsed search box with the caret at the left edge enters
  // the last token on Left. DOM focus remains on the search box.
  search[0].setSelectionRange(0, 0);
  press(core, KEYS.LEFT);
  h.check(
    'navigation',
    core.selection._orderedState.nav === true,
    'Left at the token-facing edge enters token navigation'
  );
  h.check(
    'navigation',
    activeTail(core) === 'c',
    'entry activates the last token'
  );
  h.check(
    'navigation',
    document.activeElement === search[0],
    'DOM focus stays on the search box while navigating tokens'
  );
  h.check(
    'navigation',
    search.attr('aria-activedescendant') === displayIdFor(core, 'c'),
    'the active token is exposed through aria-activedescendant'
  );
  h.check(
    'navigation',
    core.isOpen() === false,
    'entering token navigation does not open the dropdown'
  );

  // Plain arrows walk between tokens; the first boundary keeps position.
  press(core, KEYS.LEFT);
  h.check('navigation', activeTail(core) === 'b', 'Left moves to previous token');
  press(core, KEYS.LEFT);
  h.check('navigation', activeTail(core) === 'a', 'Left moves to the first token');
  press(core, KEYS.LEFT);
  h.check(
    'navigation',
    activeTail(core) === 'a',
    'Left at the first boundary keeps the active token in place'
  );
  press(core, KEYS.RIGHT);
  h.check('navigation', activeTail(core) === 'b', 'Right moves to the next token');

  // Walking past the last token towards the search box returns to normal
  // search editing.
  press(core, KEYS.RIGHT); // c
  press(core, KEYS.RIGHT); // past last -> search
  h.check(
    'navigation',
    core.selection._orderedState.nav === false,
    'Right past the last token leaves token navigation'
  );
  h.check(
    'navigation',
    search.attr('aria-activedescendant') == null,
    'leaving navigation clears aria-activedescendant'
  );

  // Escape returns to search as well.
  press(core, KEYS.LEFT);
  h.check('navigation', activeTail(core) === 'c', 're-enter navigation for Escape test');
  press(core, KEYS.ESC);
  h.check(
    'navigation',
    core.selection._orderedState.nav === false &&
      search.attr('aria-activedescendant') == null,
    'Escape returns to ordinary search'
  );

  // Entry is refused while the search box contains text.
  search.val('query');
  press(core, KEYS.LEFT);
  h.check(
    'navigation',
    core.selection._orderedState.nav === false,
    'arrows are not captured while the search box has text'
  );
  h.check(
    'navigation',
    core.isOpen() === true,
    'normal search query still opens the dropdown with text present'
  );
  core.close();
  search.val('');

  // Entry is refused while the text selection is not collapsed.
  search.val('ab');
  search[0].setSelectionRange(0, 2);
  press(core, KEYS.LEFT);
  h.check(
    'navigation',
    core.selection._orderedState.nav === false,
    'arrows are not captured while the search selection is expanded'
  );
  search.val('');
  search[0].setSelectionRange(0, 0);

  // Entry is refused while the dropdown is open.
  core.open();
  press(core, KEYS.LEFT);
  h.check(
    'navigation',
    core.selection._orderedState.nav === false,
    'arrows are not captured while the dropdown is open'
  );
  core.close();
  search.val('');

  // Keys pressed during an input method composition never take over. The
  // ordinary search flow keeps running (it may open the dropdown, as usual).
  press(core, KEYS.LEFT, { isComposing: true });
  h.check(
    'navigation',
    core.selection._orderedState.nav === false,
    'composition arrows do not enter token navigation'
  );
  core.close();
  search.val('');
  search[0].setSelectionRange(0, 0);

  // Genuine text input while navigating leaves navigation and the ordinary
  // query chain keeps working.
  press(core, KEYS.LEFT); // enter on c
  h.check('navigation', activeTail(core) === 'c', 'enter navigation before typing');
  // A printable key falls through to the normal search handling instead of
  // being treated as a token-navigation command.
  press(core, 65, { key: 'a' }); // 'A'
  h.check(
    'navigation',
    core.selection._orderedState.nav === false,
    'a printable keypress leaves token navigation'
  );
  core.close();
  search.val('');

  // An input event carrying real text leaves navigation as well.
  press(core, KEYS.LEFT); // enter on c
  search[0].value = 'z';
  search.trigger('input');
  h.check(
    'navigation',
    core.selection._orderedState.nav === false,
    'real text input exits token navigation'
  );
  search.val('');

  // RTL mirrors the horizontal directions: Right points to the previous token.
  [s, core] = mount(threeOptions(' dir="rtl"'));
  select(core, 'a');
  select(core, 'b');
  select(core, 'c');
  core.selection.$search[0].focus();
  press(core, KEYS.RIGHT);
  h.check(
    'navigation',
    activeTail(core) === 'c',
    'RTL Right enters navigation on the last token'
  );
  press(core, KEYS.RIGHT);
  h.check(
    'navigation',
    activeTail(core) === 'b',
    'RTL Right moves to the previous token'
  );
  press(core, KEYS.LEFT);
  h.check(
    'navigation',
    activeTail(core) === 'c',
    'RTL Left moves to the next token'
  );

  // The active token survives a redraw triggered by an external change that
  // keeps the value selected: it re-attaches by value identity, not index.
  [s, core] = mount(threeOptions());
  select(core, 'a');
  select(core, 'b');
  select(core, 'c');
  const redrawSearch = core.selection.$search;
  redrawSearch[0].focus();
  press(core, KEYS.LEFT); // c
  press(core, KEYS.LEFT); // b
  const activeBeforeRedraw = redrawSearch.attr('aria-activedescendant');
  s.val(['a', 'b', 'c']).trigger('change');
  h.check(
    'navigation',
    activeTail(core) === 'b',
    'active token reconnects by value after a redraw'
  );
  h.check(
    'navigation',
    redrawSearch.attr('aria-activedescendant') !== activeBeforeRedraw &&
      redrawSearch.attr('aria-activedescendant') === displayIdFor(core, 'b'),
    'aria-activedescendant points at the freshly rendered node'
  );

  // ---------------------------------------------------------------------------
  // reorder: Ctrl+arrow swapping and the select2:reorder event
  // ---------------------------------------------------------------------------

  [s, core] = mount(threeOptions());
  select(core, 'b');
  select(core, 'a');
  select(core, 'c'); // user order b,a,c
  core.selection.$search[0].focus();

  let reorderCount = 0;
  let reorderIds = null;
  let inEventOrder = null;
  let nativeInput = 0;
  let nativeChange = 0;
  let selectCount = 0;
  let unselectCount = 0;

  s.on('select2:reorder', function (evt) {
    reorderCount += 1;
    reorderIds = evt.params.ids.slice();
    inEventOrder = join(core);
  });
  s[0].addEventListener('input', function () {
    nativeInput += 1;
  });
  s[0].addEventListener('change', function () {
    nativeChange += 1;
  });
  s.on('select2:select', function () {
    selectCount += 1;
  });
  s.on('select2:unselect', function () {
    unselectCount += 1;
  });

  press(core, KEYS.LEFT); // enter, active c (last)
  press(core, KEYS.LEFT, { ctrlKey: true }); // swap c with previous a -> b,c,a
  h.check(
    'reorder',
    join(core) === 'b,c,a',
    'Ctrl+Left swaps the active token with the previous token'
  );
  h.check(
    'reorder',
    tokenValues(core).join(',') === 'b,c,a',
    'the rendered tokens swap to the new order'
  );
  h.check(
    'reorder',
    activeTail(core) === 'c',
    'the active token follows its value to the new position'
  );
  h.check(
    'reorder',
    reorderCount === 1,
    'each actual swap emits exactly one select2:reorder'
  );
  h.check(
    'reorder',
    reorderIds.join(',') === 'b,c,a',
    'select2:reorder params.ids is the complete post-swap value array'
  );
  h.check(
    'reorder',
    inEventOrder === 'b,c,a',
    ".select2('data') already reports the new order inside the reorder callback"
  );

  // A second consecutive swap keeps working and keeps the active value bound.
  press(core, KEYS.LEFT, { ctrlKey: true }); // swap c with previous b -> c,b,a
  h.check(
    'reorder',
    join(core) === 'c,b,a',
    'consecutive swaps continue from the new arrangement'
  );
  h.check(
    'reorder',
    activeTail(core) === 'c',
    'the active token is still the same value after consecutive swaps'
  );
  h.check('reorder', reorderCount === 2, 'a second swap emits a second event');

  // Swapping at a boundary moves nothing and emits no event.
  press(core, KEYS.LEFT, { ctrlKey: true }); // c is first, previous boundary
  h.check(
    'reorder',
    join(core) === 'c,b,a',
    'Ctrl+Left at the first boundary leaves the order unchanged'
  );
  h.check(
    'reorder',
    reorderCount === 2,
    'a boundary swap does not emit select2:reorder'
  );
  press(core, KEYS.RIGHT); // move from the first token c to b
  h.check('reorder', activeTail(core) === 'b', 'move onto the middle token before swapping next');
  press(core, KEYS.RIGHT, { ctrlKey: true }); // swap b with next a -> c,a,b
  h.check(
    'reorder',
    join(core) === 'c,a,b',
    'Ctrl+Right swaps the active token with the next token'
  );
  // b is now the last token; swapping beyond the end moves nothing.
  h.check(
    'reorder',
    activeTail(core) === 'b',
    'the swapped-in active token is now the last one'
  );
  press(core, KEYS.RIGHT, { ctrlKey: true }); // next boundary
  h.check(
    'reorder',
    join(core) === 'c,a,b',
    'Ctrl+Right at the last boundary leaves the order unchanged'
  );

  h.check(
    'reorder',
    nativeInput === 0 && nativeChange === 0,
    'pure reordering fires no native input or change events'
  );
  h.check(
    'reorder',
    selectCount === 0 && unselectCount === 0,
    'pure reordering fires no select2:select or select2:unselect events'
  );
  h.check(
    'reorder',
    s.find('option').map(function () { return this.value; }).get().join(',') ===
      'a,b,c',
    'option nodes keep their DOM order and optgroup structure after swapping'
  );
  h.check(
    'reorder',
    (s.val() || []).join(',') === 'a,b,c',
    'the native selected value used by form submission is unchanged'
  );

  // ---------------------------------------------------------------------------
  // reconcile: external changes, node replacement, active-token deletion
  // ---------------------------------------------------------------------------

  [s, core] = mount(threeOptions());
  select(core, 'b');
  select(core, 'a');
  select(core, 'c'); // b,a,c

  // External .val() change: survivors keep user order, a newly selected value
  // is appended in option order, deselected values disappear.
  s.val(['a', 'c']).trigger('change');
  h.check(
    'reconcile',
    join(core) === 'a,c',
    'external change drops a deselected value while preserving user order'
  );
  s.val(['a', 'b', 'c']).trigger('change');
  h.check(
    'reconcile',
    join(core) === 'a,c,b',
    'a value re-selected externally is appended in current option order'
  );

  // Appending a brand-new selected option (observed through the DOM, without a
  // manual change event) appends it to the user order.
  const nativeSelect = s[0];
  const optionD = document.createElement('option');
  optionD.value = 'd';
  optionD.textContent = 'Delta';
  optionD.selected = true;
  nativeSelect.appendChild(optionD);
  await h.tick();
  h.check(
    'reconcile',
    join(core) === 'a,c,b,d',
    'a newly added selected option is appended to the order'
  );

  // Replacing the option node for an existing value refreshes its data (label)
  // while preserving its position.
  const oldA = nativeSelect.querySelector('option[value="a"]');
  const newA = document.createElement('option');
  newA.value = 'a';
  newA.textContent = 'Alpha-renamed';
  newA.selected = true;
  oldA.replaceWith(newA);
  await h.tick();
  h.check(
    'reconcile',
    join(core) === 'a,c,b,d',
    'replacing an option node keeps the value position'
  );
  const renamed = core.data().filter(function (d) {
    return d.id === 'a';
  })[0];
  h.check(
    'reconcile',
    renamed != null && renamed.text === 'Alpha-renamed',
    'the replacement option refreshes the label data'
  );

  // Removing an option node drops the value from the order.
  nativeSelect.querySelector('option[value="b"]').remove();
  await h.tick();
  h.check(
    'reconcile',
    join(core) === 'a,c,d',
    'a removed option node drops its value from the order'
  );

  // Deleting the active token goes through unselecting/unselect and reconnects
  // the active descendant to a remaining token.
  [s, core] = mount(threeOptions());
  select(core, 'a');
  select(core, 'b');
  select(core, 'c'); // a,b,c
  let unselectingCount = 0;
  let unselectEventCount = 0;
  s.on('select2:unselecting', function () {
    unselectingCount += 1;
  });
  s.on('select2:unselect', function () {
    unselectEventCount += 1;
  });
  core.selection.$search[0].focus();
  press(core, KEYS.LEFT); // active c
  press(core, KEYS.LEFT); // active b (middle token)
  press(core, KEYS.DELETE);
  h.check(
    'reconcile',
    join(core) === 'a,c',
    'Delete removes the active token through the normal unselect flow'
  );
  h.check(
    'reconcile',
    unselectingCount === 1 && unselectEventCount === 1,
    'Delete fires unselecting then unselect exactly once'
  );
  h.check(
    'reconcile',
    activeTail(core) === 'c',
    'removing the active token selects the following token'
  );

  // Backspace removes the active token as well; when none follow, the previous
  // token becomes active, and an empty selection returns to search.
  press(core, KEYS.BACKSPACE); // remove c, a remains
  h.check(
    'reconcile',
    join(core) === 'a',
    'Backspace removes the active token'
  );
  h.check(
    'reconcile',
    activeTail(core) === 'a',
    'with no following token the previous token becomes active'
  );
  press(core, KEYS.BACKSPACE); // remove a -> empty
  h.check(
    'reconcile',
    core.data().length === 0,
    'the last active token can be removed from the keyboard'
  );
  h.check(
    'reconcile',
    core.selection._orderedState.nav === false &&
      core.selection.$search.attr('aria-activedescendant') == null,
    'an empty selection returns focus handling to the search box'
  );

  // A canceled unselecting keeps selection, order and active token intact.
  [s, core] = mount(threeOptions());
  select(core, 'a');
  select(core, 'b');
  select(core, 'c');
  s.on('select2:unselecting', function (evt) {
    evt.preventDefault();
  });
  core.selection.$search[0].focus();
  press(core, KEYS.LEFT); // c
  const activeBeforeCancel = core.selection.$search.attr(
    'aria-activedescendant'
  );
  press(core, KEYS.BACKSPACE);
  h.check(
    'reconcile',
    join(core) === 'a,b,c',
    'a canceled unselect keeps the selected set and order'
  );
  h.check(
    'reconcile',
    core.selection._orderedState.nav === true &&
      core.selection.$search.attr('aria-activedescendant') ===
        activeBeforeCancel,
    'a canceled unselect keeps token navigation and the active token'
  );

  // An external change that removes the active value re-anchors it to the
  // following remaining token instead of pointing at a removed node.
  [s, core] = mount(threeOptions());
  select(core, 'a');
  select(core, 'b');
  select(core, 'c');
  core.selection.$search[0].focus();
  press(core, KEYS.LEFT); // c
  press(core, KEYS.LEFT); // b
  s.val(['a', 'c']).trigger('change');
  h.check(
    'reconcile',
    activeTail(core) === 'c' &&
      core.selection.$search.attr('aria-activedescendant') ===
        displayIdFor(core, 'c'),
    'external removal of the active token re-anchors to the following token'
  );

  // ---------------------------------------------------------------------------
  // reset: native form reset handling
  // ---------------------------------------------------------------------------

  fixture.innerHTML =
    '<form id="f">' +
    '<select id="s" multiple>' +
    '<option value="a" selected>Alpha</option>' +
    '<option value="b">Bravo</option>' +
    '<option value="c" selected>Charlie</option>' +
    '</select>' +
    '<button type="reset" id="reset-btn"></button>' +
    '</form>';
  s = $('#s');
  s.select2({ selectionOrder: 'interaction' });
  core = s.data('select2');
  const form = document.getElementById('f');

  h.check(
    'reset',
    join(core) === 'a,c',
    'initial order is built from defaultSelected options'
  );
  select(core, 'b'); // user order a,c,b
  core.selection.$search[0].focus();
  press(core, KEYS.LEFT); // enter navigation, active b
  h.check('reset', core.selection._orderedState.nav === true, 'nav active before reset');
  let reorderDuringReset = 0;
  s.on('select2:reorder', function () {
    reorderDuringReset += 1;
  });

  // A prevented reset changes nothing.
  const preventReset = function (evt) {
    evt.preventDefault();
  };
  form.addEventListener('reset', preventReset);
  document.getElementById('reset-btn').click();
  await h.tick();
  h.check(
    'reset',
    join(core) === 'a,c,b',
    'a preventDefault reset leaves the user order untouched'
  );
  h.check(
    'reset',
    core.selection._orderedState.nav === true,
    'a preventDefault reset keeps token navigation active'
  );
  form.removeEventListener('reset', preventReset);

  // A real reset waits for the native default action and rebuilds the native
  // defaultSelected order, exits navigation and is not a user reorder.
  form.reset();
  await h.tick();
  h.check(
    'reset',
    join(core) === 'a,c',
    'a real reset rebuilds the order from defaultSelected'
  );
  h.check(
    'reset',
    core.selection._orderedState.nav === false &&
      core.selection.$search.attr('aria-activedescendant') == null,
    'reset exits token navigation'
  );
  h.check(
    'reset',
    reorderDuringReset === 0,
    'reset is not reported as a user select2:reorder'
  );
  h.check(
    'reset',
    tokenValues(core).join(',') === 'a,c',
    'tokens are rebuilt in the reset native order'
  );

  // ---------------------------------------------------------------------------
  // compat: default mode, single selects, isolation, destroy
  // ---------------------------------------------------------------------------

  // Without the option the historical DOM ordering and keyboard behavior are
  // unchanged.
  fixture.innerHTML = threeOptions();
  s = $('#s');
  s.select2({ closeOnSelect: false });
  core = s.data('select2');
  h.check(
    'compat',
    core.options.get('selectionOrder') === 'dom',
    'selectionOrder defaults to the historical DOM behavior'
  );
  select(core, 'b');
  select(core, 'a');
  h.check(
    'compat',
    join(core) === 'a,b',
    'default mode keeps tokens in option DOM order'
  );
  h.check(
    'compat',
    core.selection._orderedState == null,
    'default mode does not install ordered-selection state'
  );
  core.selection.$search[0].focus();
  press(core, KEYS.BACKSPACE);
  h.check(
    'compat',
    join(core) === 'a',
    'default mode Backspace still removes the last choice'
  );

  // The option is ignored for single selection.
  fixture.innerHTML =
    '<select id="s">' +
    '<option value="a">Alpha</option>' +
    '<option value="b">Bravo</option>' +
    '</select>';
  s = $('#s');
  s.select2({ selectionOrder: 'interaction' });
  core = s.data('select2');
  h.check(
    'compat',
    core.selection._orderedState == null,
    'single selection ignores selectionOrder'
  );

  // Two instances keep independent order and active-token state.
  fixture.innerHTML =
    '<select id="s1" multiple>' +
    '<option value="a">Alpha</option>' +
    '<option value="b">Bravo</option>' +
    '</select>' +
    '<select id="s2" multiple>' +
    '<option value="a">Alpha</option>' +
    '<option value="b">Bravo</option>' +
    '</select>';
  const s1 = $('#s1');
  const s2 = $('#s2');
  s1.select2({ selectionOrder: 'interaction' });
  s2.select2({ selectionOrder: 'interaction' });
  const c1 = s1.data('select2');
  const c2 = s2.data('select2');
  h.check(
    'compat',
    c1.selection._orderedState !== c2.selection._orderedState,
    'two instances do not share ordered state'
  );
  c1.trigger('select', { data: c1.dataAdapter.item(s1.find('option[value="b"]')) });
  c1.trigger('select', { data: c1.dataAdapter.item(s1.find('option[value="a"]')) });
  c1.selection.$search[0].focus();
  press(c1, KEYS.LEFT);
  h.check(
    'compat',
    ids(c1).join(',') === 'b,a' && c2.data().length === 0,
    'ordering one instance does not affect the other'
  );
  h.check(
    'compat',
    c2.selection._orderedState.nav === false &&
      c2.selection.$search.attr('aria-activedescendant') == null,
    'token navigation on one instance does not activate the other'
  );

  // destroy() tears down the keyboard and reset listeners, and re-initializing
  // starts from the current native state with fresh state.
  fixture.innerHTML =
    '<form id="f">' +
    '<select id="s" multiple>' +
    '<option value="a" selected>Alpha</option>' +
    '<option value="b">Bravo</option>' +
    '<option value="c" selected>Charlie</option>' +
    '</select>' +
    '<button type="reset" id="reset-btn"></button>' +
    '</form>';
  s = $('#s');
  const resetForm = document.getElementById('f');
  s.select2({ selectionOrder: 'interaction' });
  core = s.data('select2');
  select(core, 'b');
  const stateBeforeDestroy = core.selection._orderedState;
  h.check(
    'compat',
    join(core) === 'a,c,b',
    'instance has a user order before destroy'
  );
  core.destroy();
  h.check(
    'compat',
    s.data('select2') == null &&
      !s.hasClass('select2-hidden-accessible'),
    'destroy detaches the Select2 instance'
  );
  // A reset after destroy must not run stale ordered-selection logic.
  resetForm.reset();
  await h.tick();
  s.select2({ selectionOrder: 'interaction' });
  core = s.data('select2');
  h.check(
    'compat',
    core.selection._orderedState !== stateBeforeDestroy,
    're-initialization creates fresh ordered state'
  );
  h.check(
    'compat',
    join(core) === 'a,c',
    're-initialization seeds order from the current native state'
  );
  // Reordering on the new instance works and only its own listener responds to
  // a reset (no duplicated rebuilds from the destroyed instance).
  select(core, 'b');
  h.check('compat', join(core) === 'a,c,b', 'the re-initialized instance still orders');
  resetForm.reset();
  await h.tick();
  h.check(
    'compat',
    join(core) === 'a,c',
    'reset after re-init rebuilds once via the live instance listener'
  );
  core.destroy();
};
