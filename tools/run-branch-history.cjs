#!/usr/bin/env node
/**
 * Node test runner for the branches plugin.
 *
 * Runs the actual built bundle (js/impress.js) against a zero-dependency DOM mock
 * (tools/mock-dom.cjs). Transitions are driven by a fixed manual timer schedule: every
 * navigation is followed by flushTimers(), which fires the scheduled impress:stepenter.
 *
 * It covers:
 *   - the two-visits-of-A scenario with independent substep state,
 *   - A->B->C vs A->C returning to different destinations,
 *   - abandoning a trail by choosing another branch after returning,
 *   - cancellation by a pre-stepleave plugin, rapid clicks during a transition,
 *   - ordinary goto / hash / cross-step next ending the trail,
 *   - tear() followed by init() leaving no stale history or duplicate controls,
 *   - visible substeps, current step, back button state and event ordering.
 *
 * Run with:  node tools/run-branch-history.cjs
 */

( function() {
    "use strict";

    const fs = require( "fs" );
    const path = require( "path" );
    const mockdom = require( "./mock-dom.cjs" );

    const repoRoot = path.resolve( __dirname, ".." );
    const bundlePath = path.join( repoRoot, "js", "impress.js" );
    const bundleSource = fs.readFileSync( bundlePath, "utf8" );

    // --- Tiny assertion framework ------------------------------------------

    let failures = 0;
    let checks = 0;

    function ok( condition, message ) {
        checks++;
        if ( condition ) {
            console.log( "  ok - " + message );
        } else {
            failures++;
            console.log( "  FAIL - " + message );
        }
    }

    function eq( actual, expected, message ) {
        ok( actual === expected,
            message + " (expected: " + JSON.stringify( expected ) +
            ", got: " + JSON.stringify( actual ) + ")" );
    }

    function section( title ) {
        console.log( "\n=== " + title + " ===" );
    }

    // --- Environment construction ------------------------------------------

    function loadBundle( env ) {

        // The bundle is an IIFE expecting browser globals and uses bare identifiers such as
        // `impress`, `document` or `setTimeout`. In a browser these resolve against the window
        // object; emulate that with a `with` scope over the mock window. Names not present there
        // still fall through to the real Node globals (Date, Math, JSON, ...).
        const factory = new Function(
            "windowScope",
            "with ( windowScope ) {\n" + bundleSource + "\n}"
        );
        factory( env.window );
        return env.window.impress;
    }

    function makeStep( document, id, opts ) {
        opts = opts || {};
        const step = document.createElement( "div" );
        step.setAttribute( "id", id );
        step.setAttribute( "class", "step" );
        if ( opts.x ) {
            step.setAttribute( "data-x", opts.x );
        }
        if ( opts.y ) {
            step.setAttribute( "data-y", opts.y );
        }
        if ( opts.branches ) {
            step.setAttribute( "data-branches", JSON.stringify( opts.branches ) );
        }
        if ( opts.stop ) {
            step.classList.add( "stop" );
        }
        ( opts.substeps || [] ).forEach( function( spec ) {
            const sub = document.createElement( "p" );
            sub.setAttribute( "class", "substep" );
            if ( spec.order !== undefined ) {
                sub.setAttribute( "data-substep-order", String( spec.order ) );
            }
            sub.textContent = spec.label;
            step.appendChild( sub );
        } );
        return step;
    }

    function buildPresentation( document ) {
        const root = document.createElement( "div" );
        root.setAttribute( "id", "impress" );
        root.setAttribute( "data-transition-duration", "1000" );

        // Step A: two substep groups (order 1 has two members), branches to B and C.
        root.appendChild( makeStep( document, "A", {
            x: "0", y: "0",
            branches: { detail: "B", skip: "C", self: "A", broken: "NOPE" },
            substeps: [
                { label: "A1", order: 1 },
                { label: "A2", order: 1 },
                { label: "A3", order: 2 }
            ]
        } ) );

        // Step B: one substep, branches onward to C and back to A.
        root.appendChild( makeStep( document, "B", {
            x: "1000", y: "0",
            branches: { onward: "C", backToA: "A" },
            substeps: [ { label: "B1" } ]
        } ) );

        // Step C: plain step without substeps or branches.
        root.appendChild( makeStep( document, "C", {
            x: "2000", y: "0"
        } ) );

        document.body.appendChild( root );

        const toolbar = document.createElement( "div" );
        toolbar.setAttribute( "id", "impress-toolbar" );
        document.body.appendChild( toolbar );

        return { root: root, toolbar: toolbar };
    }

    function createEnv() {
        const env = mockdom.createEnv();
        const built = buildPresentation( env.document );
        const impress = loadBundle( env );

        // Track the step whose impress:stepenter actually fired. The core moves the .active
        // class synchronously when a transition starts, so during a pending transition .active
        // already names the destination, while the visible step is still the previous one.
        env._enteredStepId = null;
        env.document.addEventListener( "impress:stepenter", function( event ) {
            env._enteredStepId = event.target.id;
        } );

        return {
            env: env,
            document: env.document,
            window: env.window,
            root: built.root,
            toolbar: built.toolbar,
            impress: impress
        };
    }

    // Drive the fixed transition schedule: a goto() schedules stepenter via setTimeout, which
    // only fires when we explicitly flush.
    function settle( ctx ) {
        ctx.window.flushTimers();
    }

    function currentStepId( ctx ) {
        const active = ctx.document.querySelector( ".step.active" );
        return active ? active.id : null;
    }

    // The step that has actually finished entering (null until the first stepenter).
    function displayedStepId( ctx ) {
        return ctx.env._enteredStepId;
    }

    function visibleSubsteps( ctx, stepId ) {
        const step = ctx.document.getElementById( stepId );
        return step.querySelectorAll( ".substep-visible" ).map( function( el ) {
            return el.textContent;
        } );
    }

    function activeSubsteps( ctx, stepId ) {
        const step = ctx.document.getElementById( stepId );
        return step.querySelectorAll( ".substep-active" ).map( function( el ) {
            return el.textContent;
        } );
    }

    function showSubstep( ctx ) {
        const event = ctx.document.createEvent( "CustomEvent" );
        event.initCustomEvent( "impress:substep:show", true, true, {} );
        ctx.document.dispatchEvent( event );
    }

    function hideSubstep( ctx ) {
        const event = ctx.document.createEvent( "CustomEvent" );
        event.initCustomEvent( "impress:substep:hide", true, true, {} );
        ctx.document.dispatchEvent( event );
    }

    function branchButtons( ctx ) {
        return ctx.toolbar.querySelectorAll( ".impress-branch-button" );
    }

    function backButton( ctx ) {
        return ctx.toolbar.querySelector( "#impress-branch-back" );
    }

    function trackEvents( ctx ) {
        const log = [];
        ctx.document.addEventListener( "impress:stepleave", function( event ) {
            log.push( {
                type: "leave",
                step: event.target.id,
                reason: event.detail.reason
            } );
        } );
        ctx.document.addEventListener( "impress:stepenter", function( event ) {
            log.push( { type: "enter", step: event.target.id } );
        } );
        return log;
    }

    // --- Tests --------------------------------------------------------------

    function testTwoVisitsOfA() {
        section( "Two independent visits of A, with substep state saved and restored" );
        const ctx = createEnv();
        const api = ctx.impress();
        api.init();
        settle( ctx );
        const log = trackEvents( ctx );

        eq( currentStepId( ctx ), "A", "presentation starts on A" );

        // First visit to A: reveal the first substep group (A1 and A2 share order 1).
        showSubstep( ctx );
        eq( visibleSubsteps( ctx, "A" ).join( "," ), "A1,A2",
            "first group of substeps is visible on first visit to A" );
        eq( activeSubsteps( ctx, "A" ).join( "," ), "A1,A2",
            "first group is the active group" );

        // A -> B via branch.
        ok( api.branch( "detail" ), "api.branch('detail') starts a transition" );
        eq( displayedStepId( ctx ), "A",
            "the displayed step is still A while the transition is pending" );
        eq( backButton( ctx ).disabled, true, "controls are disabled during the transition" );
        settle( ctx );
        eq( currentStepId( ctx ), "B", "branch landed on B" );

        // B -> A via another branch: this creates the second visit to A.
        ok( api.branch( "backToA" ), "branch from B back to A starts" );
        settle( ctx );
        eq( currentStepId( ctx ), "A", "second visit lands on A" );
        eq( visibleSubsteps( ctx, "A" ).length, 0,
            "second visit to A starts with no substeps visible" );
        eq( activeSubsteps( ctx, "A" ).length, 0,
            "second visit to A starts with no active substep group" );

        // Reveal something different on the second visit.
        showSubstep( ctx );
        showSubstep( ctx );
        eq( visibleSubsteps( ctx, "A" ).join( "," ), "A1,A2,A3",
            "second visit can reveal all substeps independently" );

        // Back to B, then back to the first visit to A.
        ok( api.branchBack(), "branchBack from second A returns to B" );
        settle( ctx );
        eq( currentStepId( ctx ), "B", "first back lands on B" );
        eq( visibleSubsteps( ctx, "B" ).length, 0,
            "B's saved visit had no visible substeps" );

        ok( api.branchBack(), "branchBack from B returns to the first visit to A" );
        settle( ctx );
        eq( currentStepId( ctx ), "A", "second back lands on A again" );
        eq( visibleSubsteps( ctx, "A" ).join( "," ), "A1,A2",
            "first visit's first group is restored" );
        eq( activeSubsteps( ctx, "A" ).join( "," ), "A1,A2",
            "first visit's active group is restored" );

        eq( JSON.stringify( log ), JSON.stringify( [
            { type: "leave", step: "A", reason: "branch" },
            { type: "enter", step: "B" },
            { type: "leave", step: "B", reason: "branch" },
            { type: "enter", step: "A" },
            { type: "leave", step: "A", reason: "branchBack" },
            { type: "enter", step: "B" },
            { type: "leave", step: "B", reason: "branchBack" },
            { type: "enter", step: "A" }
        ] ), "event order and reasons match the visit sequence" );

        api.tear();
    }

    function testBackDestinationsDiffer() {
        section( "A->B->C and A->C return to different destinations" );

        // A -> B -> C: back from C must land on B.
        const ctx1 = createEnv();
        const api1 = ctx1.impress();
        api1.init();
        settle( ctx1 );
        api1.branch( "detail" );
        settle( ctx1 );
        api1.branch( "onward" );
        settle( ctx1 );
        eq( currentStepId( ctx1 ), "C", "A->B->C ends on C" );
        ok( api1.branchBack(), "back is available on C" );
        settle( ctx1 );
        eq( currentStepId( ctx1 ), "B", "back from C after A->B->C returns to B" );
        api1.tear();

        // A -> C directly: back from C must land on A.
        const ctx2 = createEnv();
        const api2 = ctx2.impress();
        api2.init();
        settle( ctx2 );
        api2.branch( "skip" );
        settle( ctx2 );
        eq( currentStepId( ctx2 ), "C", "A->C ends on C" );
        ok( api2.branchBack(), "back is available on C" );
        settle( ctx2 );
        eq( currentStepId( ctx2 ), "A", "back from C after A->C returns to A" );
        api2.tear();
    }

    function testNewBranchAbandonsTrail() {
        section( "Choosing another branch after returning abandons the old trail" );
        const ctx = createEnv();
        const api = ctx.impress();
        api.init();
        settle( ctx );

        api.branch( "detail" ); // A -> B, trail: [A]
        settle( ctx );
        api.branchBack();       // B -> A, trail: []
        settle( ctx );
        eq( currentStepId( ctx ), "A", "returned to A" );
        eq( api.branchBack(), false, "nothing left to go back to" );

        api.branch( "skip" );   // fresh branch A -> C, new trail: [A(second visit)]
        settle( ctx );
        eq( currentStepId( ctx ), "C", "new branch lands on C" );
        ok( api.branchBack(), "back available along the new trail" );
        settle( ctx );
        eq( currentStepId( ctx ), "A",
            "back follows the new trail to A, never to B" );
        eq( visibleSubsteps( ctx, "A" ).length, 0,
            "the restored A is the second visit, which had no substeps shown" );
        api.tear();
    }

    function testInvalidRequests() {
        section( "Invalid branch requests change nothing" );
        const ctx = createEnv();
        const api = ctx.impress();
        api.init();
        settle( ctx );

        eq( api.branch( "unknown" ), false, "unknown branch name returns false" );
        eq( api.branch( "broken" ), false, "branch to a missing step id returns false" );
        eq( api.branch( "self" ), false, "branch to the same step returns false" );
        eq( api.branchBack(), false, "branchBack with empty history returns false" );
        eq( currentStepId( ctx ), "A", "still on A after all rejected requests" );
        eq( backButton( ctx ).disabled, true, "back button stays disabled" );

        // Build a real trail, then make sure rejected calls don't touch it.
        api.branch( "detail" );
        settle( ctx );
        eq( currentStepId( ctx ), "B", "on B" );
        eq( api.branch( "does-not-exist" ), false, "unknown branch on B returns false" );
        ok( api.branchBack(), "history is intact, back still works" );
        settle( ctx );
        eq( currentStepId( ctx ), "A", "back returns to A" );
        api.tear();
    }

    function testPluginCancellation() {
        section( "A pre-stepleave plugin rejecting the transition changes nothing" );
        const ctx = createEnv();
        const api = ctx.impress();

        // Reject the first transition whose target is B.
        let rejectBOnce = true;
        ctx.window.impress.addPreStepLeavePlugin( function( event ) {
            if ( event.detail.next.id === "B" && rejectBOnce ) {
                rejectBOnce = false;
                return false;
            }
        }, 5 );

        api.init();
        settle( ctx );

        eq( api.branch( "detail" ), false,
            "branch to B is rejected by the plugin and returns false" );
        eq( currentStepId( ctx ), "A", "still on A after rejection" );
        eq( api.branchBack(), false, "no history entry was recorded" );
        eq( visibleSubsteps( ctx, "A" ).length, 0, "substep state untouched" );

        // Another branch not targeting B still works.
        ok( api.branch( "skip" ), "branch to C is allowed by the plugin" );
        settle( ctx );
        eq( currentStepId( ctx ), "C", "landed on C" );
        ok( api.branchBack(), "the successful branch did record history" );
        settle( ctx );
        eq( currentStepId( ctx ), "A", "back returns to A" );

        // A branchBack whose transition is rejected must put the visit back on the stack.
        api.branch( "detail" ); // A -> B, trail: [A]
        settle( ctx );
        eq( currentStepId( ctx ), "B", "on B again" );
        let rejectOneBack = true;
        ctx.window.impress.addPreStepLeavePlugin( function( event ) {
            if ( event.detail.reason === "branchBack" && rejectOneBack ) {
                rejectOneBack = false;
                return false;
            }
        }, 6 );
        eq( api.branchBack(), false, "branchBack rejected by a plugin returns false" );
        eq( currentStepId( ctx ), "B", "rejected branchBack leaves us on B" );
        ok( api.branchBack(), "the visit was restored to the stack, back works on retry" );
        settle( ctx );
        eq( currentStepId( ctx ), "A", "back now returns to A" );
        api.tear();
    }

    function testTransitionLockAndRapidClicks() {
        section( "Controls are disabled during a transition and clicks don't pile up" );
        const ctx = createEnv();
        const api = ctx.impress();
        api.init();
        settle( ctx );

        api.branch( "detail" ); // transition pending, no settle yet
        eq( api.branch( "skip" ), false, "second branch call during transition returns false" );
        eq( api.branchBack(), false, "branchBack during transition returns false" );

        const buttons = branchButtons( ctx );
        ok( buttons.length > 0, "branch buttons were rendered" );
        buttons.forEach( function( button ) {
            eq( button.disabled, true, "button '" + button.textContent + "' disabled mid-transition" );
        } );
        eq( backButton( ctx ).disabled, true, "back button disabled mid-transition" );

        settle( ctx );
        eq( currentStepId( ctx ), "B", "only the first transition happened" );
        buttons.forEach( function( button ) {} ); // rebuilt for B on stepenter
        branchButtons( ctx ).forEach( function( button ) {
            eq( button.disabled, false, "buttons re-enable after the transition" );
        } );

        // A real toolbar click drives the same API path.
        const backToA = branchButtons( ctx ).filter( function( b ) {
            return b.textContent === "backToA";
        } )[ 0 ];
        ok( !!backToA, "toolbar shows the branch name as button text" );

        // The upstream navigation plugin's delegated click handlers throw when the click target
        // is neither a link nor a step (browsers report these but keep dispatching). Record them
        // so we can confirm they are the only listener errors.
        mockdom.clearEventErrors();
        backToA.click();
        settle( ctx );
        eq( currentStepId( ctx ), "A", "clicking the toolbar button triggers the branch" );
        const unexpectedErrors = mockdom.eventErrors.filter( function( err ) {
            return err.message.indexOf( "null" ) < 0;
        } );
        eq( unexpectedErrors.length, 0,
            "no unexpected listener errors (only upstream null-target delegation noise)" );
        mockdom.clearEventErrors();
        api.tear();
    }

    function testTrailEndsOnNormalNavigation() {
        section( "Ordinary goto, hash and cross-step next/prev end the trail" );

        // goto() ends the trail.
        const ctx1 = createEnv();
        const api1 = ctx1.impress();
        api1.init();
        settle( ctx1 );
        api1.branch( "detail" );
        settle( ctx1 );
        eq( currentStepId( ctx1 ), "B", "on B via branch" );
        ok( api1.goto( "C" ), "ordinary goto to C" );
        settle( ctx1 );
        eq( api1.branchBack(), false, "history was ended by goto" );
        eq( backButton( ctx1 ).disabled, true, "back button disabled after goto" );
        api1.tear();

        // Cross-step next() ends the trail. In-page substep stepping does not.
        const ctx2 = createEnv();
        const api2 = ctx2.impress();
        api2.init();
        settle( ctx2 );
        api2.branch( "detail" ); // A -> B, trail: [A]
        settle( ctx2 );

        // B still has its substep hidden: next() is consumed by the substep plugin and aborts.
        eq( api2.next(), false, "next() while a substep can be shown aborts the step leave" );
        eq( currentStepId( ctx2 ), "B", "still on B after in-page substep next" );
        ok( api2.branchBack(), "the trail survived in-page substep navigation" );
        settle( ctx2 );
        eq( currentStepId( ctx2 ), "A", "back works after aborted next" );

        api2.branch( "detail" ); // A -> B again
        settle( ctx2 );
        showSubstep( ctx2 );    // reveal B1 so next() really crosses steps
        ok( api2.next(), "next() now crosses to the next step" );
        settle( ctx2 );
        eq( currentStepId( ctx2 ), "C", "next() moved from B to C" );
        eq( api2.branchBack(), false, "cross-step next ended the trail" );
        api2.tear();

        // Hash navigation ends the trail.
        const ctx3 = createEnv();
        const api3 = ctx3.impress();
        api3.init();
        settle( ctx3 );
        api3.branch( "detail" ); // A -> B
        settle( ctx3 );
        ctx3.window.location.hash = "#/C";
        const hashEvent = ctx3.document.createEvent( "CustomEvent" );
        hashEvent.initCustomEvent( "hashchange", true, true, {} );
        ctx3.window.dispatchEvent( hashEvent );
        settle( ctx3 );
        eq( currentStepId( ctx3 ), "C", "hash change navigated to C" );
        eq( api3.branchBack(), false, "hash navigation ended the trail" );
        api3.tear();
    }

    function testPrevAndInPageHide() {
        section( "Cross-step prev ends the trail, in-page substep hide does not" );
        const ctx = createEnv();
        const api = ctx.impress();
        api.init();
        settle( ctx );

        // Build a trail A -> B.
        api.branch( "detail" );
        settle( ctx );
        eq( currentStepId( ctx ), "B", "on B via branch" );

        // Reveal B1, then hide it again. Both are in-page operations and must abort the leave,
        // never touching the trail.
        showSubstep( ctx );
        eq( visibleSubsteps( ctx, "B" ).join( "," ), "B1", "B1 revealed in-page" );
        eq( api.prev(), false, "prev() while a substep is visible hides it instead of leaving" );
        eq( currentStepId( ctx ), "B", "still on B after in-page substep hide" );
        eq( visibleSubsteps( ctx, "B" ).length, 0, "B1 hidden again" );
        ok( api.branchBack(), "the trail survived the in-page hide" );
        settle( ctx );
        eq( currentStepId( ctx ), "A", "back returns to A" );

        // A cross-step prev (A has no substeps, so it really leaves) ends the trail.
        api.branch( "detail" );
        settle( ctx );
        ok( api.prev(), "prev() crosses from B to a step" );
        settle( ctx );
        eq( api.branchBack(), false, "cross-step prev ended the trail" );
        api.tear();
    }

    function testSubstepOrderRulesPreserved() {
        section( "data-substep-order group rules are preserved on restore" );
        const ctx = createEnv();
        const api = ctx.impress();
        api.init();
        settle( ctx );

        // On A, show group 1, then group 2 (A3 alone). Save by branching away, then come back.
        showSubstep( ctx );
        showSubstep( ctx );
        eq( visibleSubsteps( ctx, "A" ).join( "," ), "A1,A2,A3", "all three substeps shown" );
        eq( activeSubsteps( ctx, "A" ).join( "," ), "A3",
            "only the latest group (A3) stays active while all remain visible" );

        api.branch( "detail" );
        settle( ctx );
        api.branchBack();
        settle( ctx );
        eq( currentStepId( ctx ), "A", "back on A" );
        eq( visibleSubsteps( ctx, "A" ).join( "," ), "A1,A2,A3",
            "all visible substeps are restored" );
        eq( activeSubsteps( ctx, "A" ).join( "," ), "A3",
            "the active group A3 is restored, not the first group" );

        // Hiding one group on the restored visit works and only affects this visit.
        hideSubstep( ctx );
        eq( visibleSubsteps( ctx, "A" ).join( "," ), "A1,A2",
            "hiding after restore follows the normal substep rules" );
        api.tear();
    }

    function testTearAndReinit() {
        section( "tear() then init() leaves no stale history or duplicate controls" );
        const ctx = createEnv();
        const api = ctx.impress();
        api.init();
        settle( ctx );

        api.branch( "detail" );
        settle( ctx );
        eq( currentStepId( ctx ), "B", "on B" );
        eq( ctx.toolbar.querySelectorAll( "#impress-branches-toolbar" ).length, 1,
            "one branches toolbar container exists" );

        api.tear();
        eq( ctx.toolbar.querySelectorAll( "#impress-branches-toolbar" ).length, 0,
            "tear removes the branches toolbar" );
        eq( currentStepId( ctx ), null, "no active step remains after tear" );

        // The hash still points at B after tear; clear it so re-init starts from the first
        // step, mirroring a freshly opened presentation.
        ctx.window.location.hash = "";

        const api2 = ctx.impress();
        api2.init();
        settle( ctx );
        eq( currentStepId( ctx ), "A", "re-init starts from A again" );
        eq( ctx.toolbar.querySelectorAll( "#impress-branches-toolbar" ).length, 1,
            "exactly one toolbar container after re-init" );
        eq( api2.branchBack(), false, "no history survived the tear/init cycle" );
        eq( backButton( ctx ).disabled, true, "back button starts disabled" );

        // The feature still works after re-init.
        ok( api2.branch( "detail" ), "branch works after re-init" );
        settle( ctx );
        eq( currentStepId( ctx ), "B", "branch lands on B after re-init" );
        ok( api2.branchBack(), "history works after re-init" );
        settle( ctx );
        eq( currentStepId( ctx ), "A", "back lands on A after re-init" );

        // No duplicated event handling: one leave/enter pair per transition.
        const leaves = [];
        const listener = function( event ) { leaves.push( event.target.id ); };
        ctx.document.addEventListener( "impress:stepleave", listener );
        api2.branch( "detail" );
        settle( ctx );
        eq( leaves.join( "," ), "A", "stepleave fired exactly once, no duplicated listeners" );
        ctx.document.removeEventListener( "impress:stepleave", listener );
        api2.tear();
    }

    function testNoBranchesPresentation() {
        section( "A presentation without data-branches gets no widgets and keeps normal navigation" );
        const ctx = createEnv();

        // Strip every data-branches declaration before init.
        ctx.document.querySelectorAll( ".step[data-branches]" ).forEach( function( step ) {
            step.removeAttribute( "data-branches" );
        } );

        const api = ctx.impress();
        api.init();
        settle( ctx );

        eq( ctx.toolbar.querySelectorAll( "#impress-branches-toolbar" ).length, 0,
            "no branches toolbar container is rendered" );
        eq( branchButtons( ctx ).length, 0, "no branch buttons are rendered" );
        eq( backButton( ctx ), null, "no back button is rendered" );

        // The API still exists (for custom controls) and safely does nothing.
        eq( typeof api.branch, "function", "api.branch is still installed" );
        eq( typeof api.branchBack, "function", "api.branchBack is still installed" );
        eq( api.branch( "anything" ), false, "branch() returns false without declarations" );
        eq( api.branchBack(), false, "branchBack() returns false with an empty history" );

        // Ordinary substep + next/prev navigation is unaffected.
        showSubstep( ctx );
        eq( visibleSubsteps( ctx, "A" ).join( "," ), "A1,A2",
            "substeps still work on a non-branch presentation" );
        showSubstep( ctx ); // reveal the remaining group so next() really crosses steps
        ok( api.next(), "ordinary next() navigation still works" );
        settle( ctx );
        eq( currentStepId( ctx ), "B", "next() lands on B" );
        api.tear();
    }

    function testExamplePage() {
        section( "The branches example page declares only valid targets and substeps" );
        const htmlPath = path.join( repoRoot, "examples", "branches", "index.html" );
        const html = fs.readFileSync( htmlPath, "utf8" );

        const stepIds = new Set();
        const idRe = /<div[^>]*\bid="([^"]+)"[^>]*class="[^"]*\bstep\b/g;
        let m;
        while ( ( m = idRe.exec( html ) ) !== null ) {
            stepIds.add( m[ 1 ] );
        }
        ok( stepIds.size >= 2, "the example defines at least two steps" );

        const branchRe = /data-branches='([^']+)'/g;
        let branchCount = 0;
        while ( ( m = branchRe.exec( html ) ) !== null ) {
            const branches = JSON.parse( m[ 1 ] );
            Object.keys( branches ).forEach( function( name ) {
                branchCount++;
                ok( stepIds.has( branches[ name ] ),
                    "example branch '" + name + "' targets existing step #" + branches[ name ] );
            } );
        }
        ok( branchCount >= 2, "the example declares multiple branches" );
        ok( html.indexOf( 'class="substep"' ) >= 0, "the example uses .substep elements" );
        ok( html.indexOf( "impress-toolbar" ) >= 0, "the example includes the toolbar" );
        ok( html.indexOf( "../../js/impress.js" ) >= 0,
            "the example loads the built bundle" );
    }

    function testKeyboardButtons() {
        section( "Toolbar buttons are real keyboard-operable buttons showing the names" );
        const ctx = createEnv();
        const api = ctx.impress();
        api.init();
        settle( ctx );

        const buttons = branchButtons( ctx );
        eq( buttons.length, 4, "all four declared branches get a button" );
        const names = buttons.map( function( b ) { return b.textContent; } );
        eq( names.join( "|" ), "detail|skip|self|broken",
            "buttons display the declared branch names as text" );
        buttons.forEach( function( b ) {
            eq( b.tagName, "BUTTON", "branch widget is a <button>" );
            eq( b.getAttribute( "type" ), "button", "button has type=button" );
        } );
        eq( backButton( ctx ).textContent, "Back", "back button is labelled" );
        api.tear();
    }

    // --- Run everything -----------------------------------------------------

    const tests = [
        testTwoVisitsOfA,
        testBackDestinationsDiffer,
        testNewBranchAbandonsTrail,
        testInvalidRequests,
        testPluginCancellation,
        testTransitionLockAndRapidClicks,
        testTrailEndsOnNormalNavigation,
        testPrevAndInPageHide,
        testSubstepOrderRulesPreserved,
        testTearAndReinit,
        testNoBranchesPresentation,
        testExamplePage,
        testKeyboardButtons
    ];

    tests.forEach( function( test ) {
        test();
    } );

    console.log( "\n----------------------------------------" );
    console.log( "Suites: " + tests.length + ", assertions: " + checks +
                 ", failures: " + failures );
    if ( failures > 0 ) {
        console.log( "RESULT: FAIL" );
        process.exit( 1 );
    }
    console.log( "RESULT: PASS" );
    process.exit( 0 );

} )();
