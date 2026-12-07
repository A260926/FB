define(['jquery', '../utils', '../keys'], function ($, Utils, KEYS) {
  // Interaction-ordered multiple selection.
  //
  // This decorator is only attached when `selectionOrder: 'interaction'` is
  // set on a multiple select. It keeps a value-identity order of the selected
  // items that is independent of the underlying <option> DOM order:
  //
  //   * the initial selection is seeded from the native selected options;
  //   * a newly selected value is appended at the end, even if it was selected
  //     before, removed and then selected again;
  //   * keyboard reordering only permutes this internal order, it never moves
  //     <option> nodes and never fires native input/change events.
  //
  // The same ordered sequence drives both the rendered tokens and the
  // dataAdapter.current() result, so .select2('data') reports the same order.
  function OrderedSelection() {}

  OrderedSelection.prototype.bind = function (decorated, container, $container) {
    var self = this;

    // The defaults only decorate ordered multiple selects, but keep the guard
    // so the module stays safe if it is attached to something else.
    var ordered =
      this.options.get('multiple') === true &&
      this.options.get('selectionOrder') === 'interaction';

    if (!ordered) {
      decorated.call(this, container, $container);
      return;
    }

    // Per-instance state. Two Select2 instances never share this object.
    var state = {
      // Selected values in the order the user has arranged them.
      order: [],
      // Value of the token that currently has the accessible active
      // descendant, or null when token navigation is not active.
      activeId: null,
      // Whether the keyboard token navigation mode is engaged.
      nav: false,
      // Key code whose following keyup must be swallowed so the ordinary
      // search flow does not open the dropdown after a handled keydown.
      suppressKeyUp: null
    };

    this._orderedState = state;
    this._orderedContainer = container;

    // Reconcile the native (DOM ordered) current selection with the stored
    // user order and return the items in user order. Existing values keep
    // their position, newly selected values are appended in current option
    // order and values that lost selection (or whose option disappeared) are
    // dropped.
    function reconcile(items) {
      var previousOrder = state.order;
      var itemsById = {};

      for (var i = 0; i < items.length; i++) {
        itemsById[items[i].id] = items[i];
      }

      var kept = [];
      var keptById = {};

      for (var k = 0; k < previousOrder.length; k++) {
        var keptId = previousOrder[k];

        if (Object.prototype.hasOwnProperty.call(itemsById, keptId)) {
          kept.push(keptId);
          keptById[keptId] = true;
        }
      }

      var added = [];

      for (var a = 0; a < items.length; a++) {
        var addedId = items[a].id;

        if (!Object.prototype.hasOwnProperty.call(keptById, addedId)) {
          added.push(addedId);
        }
      }

      var nextOrder = kept.concat(added);

      // Reconnect the active token by value identity after the redraw. When
      // the active value disappeared, prefer the token now occupying its place
      // (the following item), fall back to the previous item, and finally
      // leave token navigation for an empty selection.
      if (
        state.activeId != null &&
        nextOrder.indexOf(state.activeId) === -1
      ) {
        var oldIndex = previousOrder.indexOf(state.activeId);
        var fallback =
          nextOrder[oldIndex] != null
            ? nextOrder[oldIndex]
            : nextOrder[oldIndex - 1];

        state.activeId = fallback != null ? fallback : null;

        if (state.activeId == null) {
          state.nav = false;
        }
      }

      state.order = nextOrder;

      return nextOrder.map(function (id) {
        return itemsById[id];
      });
    }

    // Every update rebuilds the choice nodes (and their generated ids), so the
    // active descendant has to be re-resolved from the value instead of being
    // remembered as a node or index.
    function syncActiveToken() {
      var search = self.$search[0];
      var $choices = self.$selection.find('.select2-selection__choice');

      $choices.removeClass('select2-selection__choice--active');

      if (!state.nav || state.activeId == null) {
        search.removeAttribute('aria-activedescendant');
        return;
      }

      var activeElement = null;
      var activeId = state.activeId;

      $choices.each(function () {
        var choiceData = Utils.GetData(this, 'data');

        if (
          choiceData != null &&
          String(choiceData.id) === String(activeId)
        ) {
          activeElement = this;
          return false;
        }
      });

      if (activeElement == null) {
        search.removeAttribute('aria-activedescendant');
        return;
      }

      activeElement.classList.add('select2-selection__choice--active');

      var display = activeElement.querySelector(
        '.select2-selection__choice__display'
      );

      if (display != null) {
        search.setAttribute('aria-activedescendant', display.id);
      }
    }

    function exitTokenNavigation() {
      state.nav = false;
      state.activeId = null;
      syncActiveToken();
    }

    // Exposed for the decorated update()/destroy() methods.
    this._orderedSyncActive = syncActiveToken;

    // Reorder every current() result. Both the initial render and every
    // external .val(...).trigger('change') / DOM mutation go through
    // dataAdapter.current(), so a single wrapping point reconciles tokens,
    // .select2('data') and the active token together.
    var adapter = container.dataAdapter;
    var baseCurrent = adapter.current;
    this._orderedBaseCurrent = baseCurrent;

    adapter.current = function (callback) {
      baseCurrent.call(adapter, function (items) {
        callback(reconcile(items));
      });
    };

    container.on('open', function () {
      // While the dropdown is open the results own aria-activedescendant.
      exitTokenNavigation();
    });

    // A real text entry (pasting, drag-and-drop, ...) that lands while token
    // navigation is engaged returns the search box to normal query behaviour.
    this.$selection.on(
      'input.orderedSelection',
      '.select2-search--inline',
      function () {
        if (state.nav && self.$search.val() !== '') {
          exitTokenNavigation();
        }
      }
    );

    // The inline search opens the dropdown on every keyup through its query
    // chain. Keys consumed by token navigation must not reach that chain, so
    // the matching keyup is swallowed here. This handler is bound before the
    // Search decorator's keyup handler.
    this.$selection.on(
      'keyup.orderedSelection',
      '.select2-search--inline',
      function (evt) {
        if (state.suppressKeyUp != null) {
          var suppressed = state.suppressKeyUp;
          state.suppressKeyUp = null;

          if (evt.which === suppressed) {
            evt.stopImmediatePropagation();
            evt.preventDefault();
          }
        }
      }
    );

    // This keydown handler is registered before the decorated chain (which
    // includes the Search decorator's inline search keydown handler), so
    // stopImmediatePropagation() reliably keeps the default search flow from
    // seeing the keys we take over.
    this.$selection.on(
      'keydown.orderedSelection',
      '.select2-search--inline',
      function (evt) {
        if (self.isDisabled()) {
          return;
        }

        var originalEvent = evt.originalEvent || evt;

        // Never take over keys while an input method composition is in
        // progress; let the browser finish composing and leave navigation.
        if (originalEvent.isComposing) {
          exitTokenNavigation();
          return;
        }

        if (container.isOpen()) {
          exitTokenNavigation();
          return;
        }

        var key = evt.which;
        var search = self.$search[0];
        var rtl = self.options.get('dir') === 'rtl';

        // LTR: tokens sit on the left of the search box, so Left points to
        // the previous token and Right to the next one. RTL is mirrored.
        var previousKey = rtl ? KEYS.RIGHT : KEYS.LEFT;
        var nextKey = rtl ? KEYS.LEFT : KEYS.RIGHT;

        if (!state.nav) {
          if (key !== previousKey || evt.ctrlKey || evt.metaKey) {
            return;
          }

          // Entry requires an empty, collapsed search box with the caret on
          // the edge facing the tokens.
          if (self.$search.val() !== '') {
            return;
          }

          if (search.selectionStart !== search.selectionEnd) {
            return;
          }

          var edgeOffset = rtl ? self.$search.val().length : 0;

          if (search.selectionStart !== edgeOffset) {
            return;
          }

          if (state.order.length === 0) {
            return;
          }

          state.nav = true;
          state.activeId = state.order[state.order.length - 1];
          state.suppressKeyUp = key;
          syncActiveToken();

          evt.stopImmediatePropagation();
          evt.preventDefault();
          return;
        }

        if (key === KEYS.ESC) {
          exitTokenNavigation();
          state.suppressKeyUp = key;
          evt.stopImmediatePropagation();
          evt.preventDefault();
          return;
        }

        if (key === KEYS.BACKSPACE || key === KEYS.DELETE) {
          removeActiveToken(evt);
          return;
        }

        if (key === previousKey) {
          if (evt.ctrlKey || evt.metaKey) {
            swapActiveToken(-1);
          } else {
            moveActiveToken(-1);
          }

          state.suppressKeyUp = key;
          evt.stopImmediatePropagation();
          evt.preventDefault();
          return;
        }

        if (key === nextKey) {
          if (evt.ctrlKey || evt.metaKey) {
            swapActiveToken(1);
          } else {
            moveActiveToken(1);
          }

          state.suppressKeyUp = key;
          evt.stopImmediatePropagation();
          evt.preventDefault();
          return;
        }

        // Any other key is genuine input: leave navigation and let the
        // normal search handling run.
        exitTokenNavigation();
      }
    );

    function moveActiveToken(direction) {
      var index = state.order.indexOf(state.activeId);
      var nextIndex = index + direction;

      // Moving back into the tokens at the first boundary keeps it active.
      if (nextIndex < 0) {
        return;
      }

      // Walking past the last token towards the search box returns to
      // ordinary search editing.
      if (nextIndex >= state.order.length) {
        exitTokenNavigation();
        return;
      }

      state.activeId = state.order[nextIndex];
      syncActiveToken();
    }

    function swapActiveToken(direction) {
      var index = state.order.indexOf(state.activeId);
      var nextIndex = index + direction;

      // At a boundary the active token stays where it is and no event fires.
      if (nextIndex < 0 || nextIndex >= state.order.length) {
        return;
      }

      var swapped = state.order[index];
      state.order[index] = state.order[nextIndex];
      state.order[nextIndex] = swapped;

      // Re-render from the existing native selection. This only permutes the
      // internal order: the <option> nodes, native selectedness and form
      // submission state are untouched, so no input/change/select/unselect
      // events are produced.
      container.dataAdapter.current(function (data) {
        // update() rebuilds the tokens and re-resolves the active descendant
        // from the value, so the active token follows its new position.
        container.trigger('selection:update', {
          data: data
        });

        // Goes through the normal selection -> core -> jQuery event relay, so
        // listeners receive select2:reorder with the complete new value order.
        self.trigger('reorder', {
          ids: state.order.slice()
        });
      });
    }

    function removeActiveToken(evt) {
      var activeElement = null;
      var activeId = state.activeId;

      self.$selection.find('.select2-selection__choice').each(function () {
        var choiceData = Utils.GetData(this, 'data');

        if (choiceData != null && String(choiceData.id) === String(activeId)) {
          activeElement = this;
          return false;
        }
      });

      if (activeElement != null) {
        var item = Utils.GetData(activeElement, 'data');

        // Goes through the ordinary unselecting/unselect chain, which
        // external code can cancel. A cancellation leaves the selection,
        // order and active token untouched.
        self.trigger('unselect', {
          data: item
        });
      }

      state.suppressKeyUp = evt.which;
      evt.stopImmediatePropagation();
      evt.preventDefault();
    }

    // Form reset must wait for the native default action (which restores the
    // defaultSelected state) before rebuilding the order. A reset that was
    // preventDefault()'d leaves everything untouched.
    var form = this.$element[0].form;

    if (form != null) {
      this._orderedResetHandler = function (resetEvent) {
        window.setTimeout(function () {
          if (resetEvent.defaultPrevented) {
            return;
          }

          state.order = [];
          state.activeId = null;
          state.nav = false;

          container.dataAdapter.current(function (data) {
            container.trigger('selection:update', {
              data: data
            });
          });
        }, 0);
      };

      form.addEventListener('reset', this._orderedResetHandler);
    }

    decorated.call(this, container, $container);
  };

  OrderedSelection.prototype.update = function (decorated, data) {
    decorated.call(this, data);

    if (this._orderedSyncActive != null) {
      // The choice nodes were just rebuilt; re-resolve the active descendant
      // from the value identity.
      this._orderedSyncActive();
    }
  };

  OrderedSelection.prototype.destroy = function (decorated) {
    if (this._orderedResetHandler != null && this.$element[0].form != null) {
      this.$element[0].form.removeEventListener(
        'reset',
        this._orderedResetHandler
      );
    }

    if (
      this._orderedContainer != null &&
      this._orderedBaseCurrent != null
    ) {
      this._orderedContainer.dataAdapter.current = this._orderedBaseCurrent;
    }

    this._orderedSyncActive = null;
    this._orderedResetHandler = null;
    this._orderedBaseCurrent = null;
    this._orderedContainer = null;
    this._orderedState = null;

    decorated.call(this);
  };

  return OrderedSelection;
});
