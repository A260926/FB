/**
 * Branches Plugin
 *
 * Allows a presentation to declare optional "branch" navigations on a step and to walk back
 * along the actual visit history.
 *
 * On a step, declare a JSON object mapping a human readable name to a target step id:
 *
 *     <div id="A" class="step"
 *          data-branches='{ "In detail": "B", "Skip": "C" }'>
 *
 * The plugin adds one toolbar button per declared branch, plus a "Back" button that returns to
 * the previously visited step. The same functionality is available through the API:
 *
 *     impress().branch( "In detail" );
 *     impress().branchBack();
 *
 * Branch navigation jumps directly to the target, even if the substeps of the current step have
 * not all been shown. The state of every visit (which `.substep` elements are visible and which
 * group is active) is saved when leaving and restored when walking back. State is never stored on
 * the shared step element itself, so visiting the same step twice keeps two independent states.
 *
 * Ordinary goto(), hash navigation, and next()/prev() calls that really change the step end the
 * branch history. Revealing or hiding substeps within the same step does not.
 *
 * Copyright 2024
 * Released under the MIT license.
 */

/* global document, window */

( function( document, window ) {
    "use strict";

    var api = null;
    var gc = null;
    var initialized = false;

    // The currently displayed step. Updated on every impress:stepenter.
    var activeStep = null;

    // Stack of visits that can be returned to with branchBack(). Each entry is:
    //     { step: <step element>, substeps: { visible: [...], active: [...] } }
    // The element references are only used to identify steps; all substep state lives in these
    // plain arrays, never on the step element itself, so repeated visits don't share state.
    var history = [];

    // True between impress:stepleave and the matching impress:stepenter of any transition.
    // While true, all branch controls and both API methods refuse new requests.
    var transitionPending = false;

    // Set while a branchBack() transition is running.
    var backInProgress = false;

    // The visit whose substep state must be restored when a branchBack() transition enters.
    var pendingBackVisit = null;

    // Toolbar widgets, if a #impress-toolbar element is present.
    var toolbar = null;
    var container = null;
    var backButton = null;

    var triggerEvent = function( el, eventName, detail ) {
        var event = document.createEvent( "CustomEvent" );
        event.initCustomEvent( eventName, true, true, detail );
        el.dispatchEvent( event );
    };

    // Parse the data-branches attribute of a step into a plain name -> step id object.
    // Returns null if the attribute is missing or contains invalid JSON.
    var parseBranches = function( step ) {
        if ( !step || step.dataset.branches === undefined ) {
            return null;
        }
        try {
            var parsed = JSON.parse( step.dataset.branches );
            if ( parsed && typeof parsed === "object" ) {
                return parsed;
            }
        } catch ( err ) {
            window.console.log( "impress branches plugin: invalid data-branches JSON on step \"" +
                                step.id + "\": " + step.dataset.branches );
        }
        return null;
    };

    // Snapshot which substeps of the step are currently visible and which group is active.
    var captureSubsteps = function( step ) {
        var state = { visible: [], active: [] };
        var substeps = step.querySelectorAll( ".substep" );
        for ( var i = 0; i < substeps.length; i++ ) {
            var el = substeps[ i ];
            if ( el.classList.contains( "substep-visible" ) ) {
                state.visible.push( el );
            }
            if ( el.classList.contains( "substep-active" ) ) {
                state.active.push( el );
            }
        }
        return state;
    };

    // Reset the step to a known substep state. First everything is hidden, then the saved
    // visible/active classes are re-applied. This runs after the substep plugin's own stepenter
    // cleanup, so the saved state is not immediately erased again.
    var restoreSubsteps = function( step, state ) {
        var substeps = step.querySelectorAll( ".substep" );
        for ( var i = 0; i < substeps.length; i++ ) {
            substeps[ i ].classList.remove( "substep-visible" );
            substeps[ i ].classList.remove( "substep-active" );
        }
        if ( state ) {
            for ( var v = 0; v < state.visible.length; v++ ) {
                state.visible[ v ].classList.add( "substep-visible" );
            }
            for ( var a = 0; a < state.active.length; a++ ) {
                state.active[ a ].classList.add( "substep-active" );
            }
        }
    };

    // A transition really commits when impress:stepleave fires. Capture the leaving visit and
    // maintain the history according to why the transition happened.
    var onStepLeave = function( event ) {
        var from = event.target;
        var reason = event.detail.reason;

        if ( reason === "branch" ) {

            // Remember the visit we are branching away from, complete with its substep state.
            history.push( { step: from, substeps: captureSubsteps( from ) } );
        } else if ( reason === "branchBack" ) {

            // The destination visit was already popped from the history in branchBack().
            // The step we are leaving was reached on the way out, so it is not re-added.
        } else {

            // Ordinary goto/hash navigation and next/prev across steps end the branch history.
            history = [];
        }

        transitionPending = true;

        // Only disable the existing widgets here. Rebuilding the buttons during stepleave would
        // remove the very button that triggered this transition from underneath the still
        // running click event. The new step's buttons are rendered on stepenter.
        setControlsDisabled( true );
    };

    // A transition has fully completed when impress:stepenter fires.
    var onStepEnter = function( event ) {
        var step = event.target;
        activeStep = step;

        if ( backInProgress && pendingBackVisit && step === pendingBackVisit.step ) {

            // Restore the substep state saved when this exact visit was left earlier. This
            // handler runs after the substep plugin's own stepenter cleanup, so the saved
            // state is not erased again.
            restoreSubsteps( step, pendingBackVisit.substeps );
        } else {

            // A brand new visit starts completely unexpanded. The substep plugin only removes
            // substep-visible on stepenter, so also clear any substep-active class left over
            // from a previous visit to this same step element. This also covers the case where
            // another plugin redirected a branchBack() elsewhere.
            restoreSubsteps( step, null );
        }

        pendingBackVisit = null;
        backInProgress = false;
        transitionPending = false;
        renderButtons();
    };

    // Toggle the disabled attribute of every existing widget without touching the DOM tree.
    var setControlsDisabled = function( disabled ) {
        if ( !toolbar ) {
            return;
        }
        var buttons = container.querySelectorAll( ".impress-branch-button" );
        for ( var i = 0; i < buttons.length; i++ ) {
            buttons[ i ].disabled = disabled;
        }
        backButton.disabled = disabled || history.length === 0;
    };

    // Build the branch buttons for the currently active step and refresh the back button.
    var renderButtons = function() {
        if ( !toolbar ) {
            return;
        }

        // Remove old branch buttons, keep the persistent back button.
        var oldButtons = container.querySelectorAll( ".impress-branch-button" );
        for ( var i = 0; i < oldButtons.length; i++ ) {
            container.removeChild( oldButtons[ i ] );
        }

        var branches = parseBranches( activeStep );
        if ( branches ) {
            Object.keys( branches ).forEach( function( name ) {
                var button = document.createElement( "button" );
                button.type = "button";
                button.className = "impress-branch-button";
                button.setAttribute( "data-branch-name", name );

                // The branch name is shown as the button text. Buttons are real <button>
                // elements, so they are reachable and operable with the keyboard.
                button.textContent = name;
                button.disabled = transitionPending;
                container.insertBefore( button, backButton );
            } );
        }

        backButton.disabled = transitionPending || history.length === 0;
    };

    // api.branch( name )
    //
    // Jump directly to the target registered under `name` in the current step's data-branches.
    // Returns the target step element on success and false in every case where nothing happened
    // (unknown name, missing target, same step, transition in progress, plugin rejection).
    var branch = function( name ) {
        if ( !initialized || transitionPending || !activeStep ) {
            return false;
        }

        var branches = parseBranches( activeStep );
        if ( !branches || !Object.prototype.hasOwnProperty.call( branches, name ) ) {
            return false;
        }

        var target = document.getElementById( branches[ name ] );
        if ( !target || !target.classList || !target.classList.contains( "step" ) ) {
            return false;
        }
        if ( target === activeStep ) {
            return false;
        }

        backInProgress = false;
        var result = api.goto( target, undefined, "branch" );
        if ( !result ) {

            // A pre-stepleave plugin aborted the transition (or the target turned out invalid).
            return false;
        }
        return result;
    };

    // api.branchBack()
    //
    // Return to the most recent visit on the history, restoring its substep state. Returns the
    // target step element on success, false when the history is empty or a transition is running.
    var branchBack = function() {
        if ( !initialized || transitionPending ) {
            return false;
        }
        if ( history.length === 0 ) {
            return false;
        }

        var visit = history.pop();
        pendingBackVisit = visit;
        backInProgress = true;

        var result = api.goto( visit.step, undefined, "branchBack" );
        if ( !result ) {

            // The transition was rejected. Put the visit back and behave as if nothing happened.
            history.push( visit );
            pendingBackVisit = null;
            backInProgress = false;
            return false;
        }
        return result;
    };

    // Wait for impress.js to be initialized, then install the API and the toolbar.
    document.addEventListener( "impress:init", function( event ) {
        api = event.detail.api;
        gc = api.lib.gc;
        initialized = true;
        history = [];
        transitionPending = false;
        backInProgress = false;
        pendingBackVisit = null;

        api.branch = branch;
        api.branchBack = branchBack;

        // Register through gc so a tear() removes these listeners. Otherwise re-init would add
        // them a second time and every transition would be handled more than once.
        gc.addEventListener( document, "impress:stepleave", onStepLeave, false );
        gc.addEventListener( document, "impress:stepenter", onStepEnter, false );

        // Only add visible widgets when the presentation actually declares branches. A deck
        // without any data-branches keeps its toolbar exactly as before (the API is still
        // installed above for custom controls).
        toolbar = document.querySelector( "#impress-toolbar" );
        var hasBranches = document.querySelector( ".step[data-branches]" ) !== null;
        if ( toolbar && hasBranches ) {
            container = document.createElement( "span" );
            container.id = "impress-branches-toolbar";
            container.className = "impress-branches-toolbar";

            backButton = document.createElement( "button" );
            backButton.type = "button";
            backButton.id = "impress-branch-back";
            backButton.className = "impress-branch-back";
            backButton.textContent = "Back";
            backButton.disabled = true;
            container.appendChild( backButton );

            // Single delegated click handler: the branch buttons are rebuilt on every step.
            // Real <button> elements also trigger this on Enter/Space, giving keyboard support.
            container.addEventListener( "click", function( clickEvent ) {
                var clicked = clickEvent.target;
                if ( clicked === backButton ) {
                    api.branchBack();
                } else {
                    var name = clicked.getAttribute( "data-branch-name" );
                    if ( name !== null ) {
                        api.branch( name );
                    }
                }
            } );

            triggerEvent( toolbar, "impress:toolbar:appendChild",
                          { group: 5, element: container } );
            renderButtons();
        } else {

            // No widgets to manage; renderButtons()/setControlsDisabled() then become no-ops.
            toolbar = null;
        }

        gc.pushCallback( function() {
            initialized = false;
            api = null;
            gc = null;
            activeStep = null;
            history = [];
            transitionPending = false;
            backInProgress = false;
            pendingBackVisit = null;
            toolbar = null;
            container = null;
            backButton = null;
        } );
    }, false );

} )( document, window );
