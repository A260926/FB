/**
 * Branch Plugin
 *
 * An optional "branching navigation" feature for presentations. A step may declare a JSON
 * object of named branch choices in its `data-branches` attribute:
 *
 *     <div id="A" class="step"
 *          data-branches='{"细讲": "B", "略过": "C"}'>
 *
 * The names are shown as buttons (together with a "返回来路" back button) in the toolbar, and
 * the same functionality is exposed through the API:
 *
 *     api.branch( "细讲" );   // jump directly to step B, even mid-substep
 *     api.branchBack();      // walk back along the actual visit history
 *
 * The back history is a stack of visits, not the DOM order of steps. The same step visited
 * twice (A -> B -> A) produces two independent visits, each with its own substep state. The
 * substep scene of a visit is snapshotted when it is left via a branch and restored when the
 * visitor branches back to it. State is kept in this plugin's own visit records, never on the
 * shared step DOM elements, so it cannot leak between visits and survives the cleanup done by
 * the substep plugin's own `impress:stepenter` handler.
 *
 * Only branch jumps that actually complete (a stepleave/stepenter pair happens) are recorded.
 * While a transition is in progress, the controls are disabled and both API calls return
 * false, so rapid clicks do not queue up.
 *
 * Normal `goto()`, hash navigation, and real cross-page `next()`/`prev()` calls end the
 * branch segment and clear the history. In-page substep show/hide does not leave the page, so
 * it leaves the history untouched.
 *
 * Copyright 2024
 * Released under the MIT license.
 */

/* global document, window */

( function( document, window ) {
    "use strict";

    // Per-presentation state. The impress.js codebase elsewhere (e.g. the substep plugin)
    // likewise keeps module-level variables, one initialized presentation being the common
    // case. All values are reset on every `impress:init`.
    var api = null;
    var toolbar = null;
    var container = null;

    var branchStack = [];
    var pending = null;
    var backPending = null;
    var transitioning = false;
    var currentStepId = null;

    var triggerEvent = function( el, eventName, detail ) {
        var event = document.createEvent( "CustomEvent" );
        event.initCustomEvent( eventName, true, true, detail );
        el.dispatchEvent( event );
    };

    // Parse the `data-branches` JSON object of a step. Returns null when absent or invalid.
    var parseBranches = function( step ) {
        if ( !step ) {
            return null;
        }
        var raw = step.getAttribute( "data-branches" );
        if ( !raw ) {
            return null;
        }
        var parsed;
        try {
            parsed = JSON.parse( raw );
        } catch ( err ) {
            if ( window.console && window.console.warn ) {
                window.console.warn(
                    "impress branch plugin: invalid JSON in data-branches of #" + step.id, err
                );
            }
            return null;
        }
        if ( parsed && typeof parsed === "object" ) {
            return parsed;
        }
        return null;
    };

    var currentStepEl = function() {
        return currentStepId ? document.getElementById( currentStepId ) : null;
    };

    // Snapshot which .substep elements are visible / active in this visit. Keyed by DOM
    // order, the same order the substep plugin itself uses, and stored in our own record -
    // never on the (shared) step element.
    var snapshotSubsteps = function( stepEl ) {
        var snapshot = [];
        if ( !stepEl ) {
            return snapshot;
        }
        var substeps = stepEl.querySelectorAll( ".substep" );
        for ( var i = 0; i < substeps.length; i++ ) {
            snapshot.push( {
                visible: substeps[ i ].classList.contains( "substep-visible" ),
                active: substeps[ i ].classList.contains( "substep-active" )
            } );
        }
        return snapshot;
    };

    // Apply a snapshot onto the step element. A null snapshot means a pristine visit:
    // everything hidden and nothing active.
    var restoreSubsteps = function( stepEl, snapshot ) {
        if ( !stepEl ) {
            return;
        }
        var substeps = stepEl.querySelectorAll( ".substep" );
        for ( var i = 0; i < substeps.length; i++ ) {
            var entry = snapshot && snapshot[ i ];
            if ( entry && entry.visible ) {
                substeps[ i ].classList.add( "substep-visible" );
            } else {
                substeps[ i ].classList.remove( "substep-visible" );
            }
            if ( entry && entry.active ) {
                substeps[ i ].classList.add( "substep-active" );
            } else {
                substeps[ i ].classList.remove( "substep-active" );
            }
        }
    };

    var reject = function( reason, name ) {
        triggerEvent( document, "impress:branch:rejected", { reason: reason, name: name || null } );
    };

    var historyEvent = function( reason ) {
        triggerEvent( document, "impress:branch:historychange", {
            reason: reason,
            stack: branchStack.map( function( record ) {
                return { step: record.step, branch: record.branch };
            } )
        } );
    };

    // Rebuild the toolbar widgets. Branch names are used as the visible button text. Native
    // <button> elements give keyboard support (Enter/Space) for free. Presentations that
    // never use the feature get no widgets at all: the back button only exists while there
    // is history to go back to.
    var render = function() {
        if ( !toolbar || !container ) {
            return;
        }
        container.innerHTML = "";

        var step = currentStepEl();
        var branches = parseBranches( step );
        var names = branches ? Object.keys( branches ) : [];

        names.forEach( function( name ) {
            var button = document.createElement( "button" );
            button.type = "button";
            button.className = "impress-branch-button";
            button.dataset.branchName = name;
            button.textContent = name;
            button.disabled = transitioning;
            button.addEventListener( "click", function() {
                api.branch( name );
            } );
            container.appendChild( button );
        } );

        if ( branchStack.length >= 2 || transitioning ) {
            var back = document.createElement( "button" );
            back.type = "button";
            back.className = "impress-branch-back";
            back.textContent = "返回来路";

            // With fewer than two records there is no earlier visit to return to.
            back.disabled = transitioning || branchStack.length < 2;
            back.addEventListener( "click", function() {
                api.branchBack();
            } );
            container.appendChild( back );
        }
    };

    // Toggle the disabled state of the existing widgets without rebuilding them. This is
    // used while a transition starts from a button click: rebuilding the container would
    // remove the clicked button in the middle of its own click event dispatch, which would
    // break delegated click handlers that walk the (then detached) element's parent chain.
    var setControlsDisabled = function( disabled ) {
        if ( !toolbar || !container ) {
            return;
        }
        var buttons = container.querySelectorAll( "button" );
        for ( var i = 0; i < buttons.length; i++ ) {
            buttons[ i ].disabled = disabled;
        }
    };

    var initBranchFeature = function( event ) {
        api = event.detail.api;
        var gc = api.lib.gc;
        var root = event.target;

        // A fresh init starts with no history and no locks, so tear() followed by init()
        // never carries over old visits or duplicate controls.
        branchStack = [];
        pending = null;
        backPending = null;
        transitioning = false;
        currentStepId = null;
        toolbar = null;
        container = null;

        // A stepleave that is not part of our own branch navigation means some other
        // mechanism (plain goto, hash change, or a real cross-page next/prev) is leaving the
        // page. That ends the current branch segment and clears the history. In-page
        // substep show/hide never produces a stepleave, so it does not end the segment.
        gc.addEventListener( root, "impress:stepleave", function( leaveEvent ) {
            if ( pending ) {

                // Remember the substep scene of the visit we are leaving.
                pending.leaveSnapshot = snapshotSubsteps( leaveEvent.target );
                pending.leaveStepId = leaveEvent.target.id;
            } else if ( !backPending ) {
                branchStack = [];
                render();
                historyEvent( "end" );
            }
        }, false );

        // Track which step is currently shown. steprefresh also fires for redraws of the
        // same step, keeping the toolbar in sync with dynamically edited data-branches.
        gc.addEventListener( root, "impress:steprefresh", function( refreshEvent ) {
            currentStepId = refreshEvent.target.id;
            render();
        }, false );

        // Restore substep state on entering a step. This listener is registered on document
        // during init, i.e. after the substep plugin registered its own document-level
        // stepenter listener at load time. Listeners on the same node fire in registration
        // order, so the substep plugin's cleanup runs first and our restore afterwards and is
        // not wiped out by it.
        var onStepEnter = function( enterEvent ) {
            currentStepId = enterEvent.target.id;

            if ( backPending ) {
                if ( enterEvent.target.id !== backPending.targetId ) {

                    // A foreign navigation interleaved with the pending back jump. Restore
                    // the popped visit, then end the segment like any other navigation.
                    branchStack.push( backPending.popped );
                    backPending = null;
                    pending = null;
                    transitioning = false;
                    branchStack = [];
                    render();
                    historyEvent( "end" );
                    return;
                }

                // The record for the visit we return to is now the stack top. Restore the
                // scene captured when that visit was originally left.
                var targetRecord = branchStack.length ?
                    branchStack[ branchStack.length - 1 ] : null;
                restoreSubsteps( enterEvent.target, targetRecord ? targetRecord.substeps : null );
                backPending = null;
                pending = null;
                transitioning = false;
                render();
                historyEvent( "back" );
            } else if ( pending ) {
                if ( enterEvent.target.id !== pending.targetId ) {

                    // A foreign navigation interleaved with the pending branch jump.
                    // Nothing is recorded; the segment ends like any other navigation.
                    pending = null;
                    transitioning = false;
                    branchStack = [];
                    render();
                    historyEvent( "end" );
                    return;
                }

                var context = pending;

                if ( context.sourceHadRecord ) {

                    // The visit we just left already has a record on the stack. Refresh its
                    // saved substep scene.
                    var sourceRecord = branchStack[ branchStack.length - 1 ];
                    sourceRecord.substeps = context.leaveSnapshot || null;
                } else {

                    // First branch away from a step that was not part of the branch history
                    // yet: record that source visit as well, so there is somewhere to
                    // return to.
                    branchStack.push( {
                        step: context.leaveStepId,
                        branch: null,
                        substeps: context.leaveSnapshot || null
                    } );
                }

                // A brand new visit always starts with a pristine substep scene. Restore
                // explicitly so this also holds if the substep plugin is not loaded.
                restoreSubsteps( enterEvent.target, null );
                branchStack.push( {
                    step: enterEvent.target.id,
                    branch: context.branch,
                    substeps: null
                } );

                pending = null;
                transitioning = false;
                render();
                historyEvent( "take" );
            } else {
                transitioning = false;
                render();
            }
        };
        document.addEventListener( "impress:stepenter", onStepEnter, false );
        gc.pushCallback( function() {
            document.removeEventListener( "impress:stepenter", onStepEnter, false );
        } );

        // Public API for custom controls.
        var branch = function( name ) {
            if ( transitioning ) {
                reject( "transition", name );
                return false;
            }
            var step = currentStepEl();
            if ( !step ) {
                reject( "no-active-step", name );
                return false;
            }
            var branches = parseBranches( step );
            if ( !branches || !Object.prototype.hasOwnProperty.call( branches, name ) ) {
                reject( "unknown-branch", name );
                return false;
            }
            var target = document.getElementById( branches[ name ] );
            if ( !target || !target.classList.contains( "step" ) ) {
                reject( "missing-target", name );
                return false;
            }
            if ( target === step ) {
                reject( "same-step", name );
                return false;
            }

            pending = {
                branch: name,
                targetId: target.id,
                leaveSnapshot: null,
                leaveStepId: step.id,
                sourceHadRecord: branchStack.length > 0 &&
                    branchStack[ branchStack.length - 1 ].step === step.id
            };
            transitioning = true;
            setControlsDisabled( true );

            // A branch jump is a direct goto: the substep pre-stepleave plugin only
            // intercepts next/prev reasons, so the current page is left even if its
            // substeps have not all been shown.
            var result = api.goto( target, undefined, "branch" );
            if ( !result ) {

                // A pre-stepleave plugin (or the core itself) refused the transition. No
                // stepleave/stepenter will follow, nothing was recorded.
                pending = null;
                transitioning = false;
                setControlsDisabled( false );
                reject( "cancelled", name );
                return false;
            }

            triggerEvent( document, "impress:branch:take", {
                name: name,
                from: step,
                target: target
            } );
            return result;
        };

        var branchBack = function() {
            if ( transitioning ) {
                reject( "transition" );
                return false;
            }

            // With fewer than two records there is no earlier visit to return to.
            if ( branchStack.length < 2 ) {
                reject( "empty-stack" );
                return false;
            }

            // Pop the current visit; the record underneath is where we return to.
            var current = branchStack.pop();
            var targetRecord = branchStack[ branchStack.length - 1 ];
            var target = document.getElementById( targetRecord.step );
            if ( !target || !target.classList.contains( "step" ) ) {
                branchStack.push( current );
                reject( "missing-target" );
                return false;
            }

            backPending = { targetId: target.id, popped: current };
            transitioning = true;
            setControlsDisabled( true );

            var result = api.goto( target, undefined, "branch-back" );
            if ( !result ) {

                // Restore the popped visit and pretend nothing happened.
                branchStack.push( current );
                backPending = null;
                transitioning = false;
                setControlsDisabled( false );
                reject( "cancelled" );
                return false;
            }

            triggerEvent( document, "impress:branch:back", {
                target: target,
                branch: current.branch
            } );
            return result;
        };

        api.branch = branch;
        api.branchBack = branchBack;
        gc.pushCallback( function() {
            delete api.branch;
            delete api.branchBack;
        } );

        // Toolbar widgets, if the presentation enables the toolbar plugin.
        toolbar = document.querySelector( "#impress-toolbar" );
        if ( toolbar ) {
            container = document.createElement( "span" );
            container.id = "impress-branch-controls";
            container.className = "impress-branch-controls";
            triggerEvent( toolbar, "impress:toolbar:appendChild",
                          { group: 5, element: container } );
            render();
            gc.pushCallback( function() {
                container = null;
                toolbar = null;
            } );
        }
    };

    // Wait for impress.js to be initialized
    document.addEventListener( "impress:init", initBranchFeature, false );

} )( document, window );
