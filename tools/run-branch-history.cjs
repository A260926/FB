#!/usr/bin/env node
/* jshint esversion: 8, node: true, evil: true, quotmark: double */

/**
 * Branch history end-to-end test runner.
 *
 * Loads examples/branches/index.html and the formally built js/impress.js (and, in the last
 * section, js/impress.min.js) inside a jsdom window and drives the whole branching feature
 * end to end. jsdom provides the real DOM, CSS cascade, event dispatch and timer machinery
 * that impress.js relies on, so the actual plugin code runs unchanged - no mocks of the
 * feature under test.
 *
 * It asserts:
 *
 *   - the two-independent-visits-of-A walkthrough, including substep snapshot/restore, the
 *     data-substep-order same-group rule and the computed CSS visibility,
 *   - different back destinations for A -> B -> C vs A -> C, including abandoning the
 *     previous segment when another branch is chosen after returning,
 *   - rejected calls (missing target, same step, unknown name, empty back stack,
 *     pre-stepleave plugin cancellation of both branch() and branchBack()),
 *   - rapid calls while a transition is in progress (no queuing, both return false and the
 *     controls are disabled),
 *   - in-page substep navigation preserving the history while goto/hash/real next/prev end
 *     the segment,
 *   - native, focusable toolbar buttons showing the branch names as text,
 *   - tear() followed by init() leaving no history, stale API methods or duplicate controls,
 *   - presentations without the feature keep working unchanged,
 *   - the minified production bundle behaves identically,
 *   - and the exact ordering of the impress and branch events.
 *
 * Transitions are scheduled deterministically: every navigation is paired with a wait on
 * the actual `impress:stepenter` event (with a timeout), never a hard-coded sleep.
 *
 * Run with:  node tools/run-branch-history.cjs
 */

const assert = require( "assert" );
const fs = require( "fs" );
const path = require( "path" );
const { JSDOM, VirtualConsole } = require( "jsdom" );

const repoRoot = path.join( __dirname, ".." );
const builtJsPath = path.join( repoRoot, "js", "impress.js" );
const demoPath = path.join( repoRoot, "examples", "branches", "index.html" );

let passed = 0;
function check( label, condition ) {
    assert.ok( condition, label );
    passed++;
    console.log( "  ok - " + label );
}

function section( title ) {
    console.log( "\n[" + title + "]" );
}

// Build a window with the demo presentation and a built impress.js bundle loaded.
async function createPresentation( htmlPath, bundlePath ) {
    if ( !fs.existsSync( bundlePath ) ) {
        throw new Error(
            bundlePath + " not found. Run `node build.js` before " +
            "`node tools/run-branch-history.cjs`."
        );
    }

    const html = fs.readFileSync( htmlPath, "utf8" );
    const virtualConsole = new VirtualConsole();
    virtualConsole.on( "jsdomError", function( err ) {

        // jsdom does not implement window.scrollTo, which impress core calls on every goto.
        // It is irrelevant to these tests; anything else is a real failure.
        if ( /Not implemented: Window's scrollTo/.test( err.message ) ) {
            return;
        }
        throw err;
    } );

    const dom = new JSDOM( html, {
        url: "file://" + htmlPath,
        pretendToBeVisual: true,
        runScripts: "outside-only",
        resources: "usable",
        virtualConsole: virtualConsole
    } );
    const window = dom.window;
    const document = window.document;

    await new Promise( function( resolve ) {
        if ( document.readyState === "complete" ) {
            resolve();
        } else {
            window.addEventListener( "load", resolve );
        }
    } );

    // Run the real, formally built bundle (not the individual source files).
    window.eval( fs.readFileSync( bundlePath, "utf8" ) );

    const api = window.impress();
    api.init();
    await waitFor( document, window, "impress:stepenter", 5000 );

    return { dom: dom, window: window, document: document, api: api };
}

function waitFor( document, window, type, timeoutMs ) {
    return new Promise( function( resolve, reject ) {
        const timer = window.setTimeout( function() {
            reject( new Error( "timed out waiting for " + type ) );
        }, timeoutMs || 3000 );
        document.addEventListener( type, function handler( event ) {
            document.removeEventListener( type, handler );
            window.clearTimeout( timer );
            resolve( event );
        } );
    } );
}

async function main() {
    const ctx = await createPresentation( demoPath, builtJsPath );
    const { window, document, api } = ctx;

    // Event recorder, with readable summaries.
    const events = [];
    [
        "impress:stepleave",
        "impress:stepenter",
        "impress:branch:take",
        "impress:branch:back",
        "impress:branch:rejected",
        "impress:branch:historychange"
    ].forEach( function( type ) {
        document.addEventListener( type, function( event ) {
            const entry = { type: type };
            if ( type === "impress:stepleave" || type === "impress:stepenter" ) {
                entry.target = event.target.id;
            }
            if ( event.detail ) {
                entry.detail = {};
                Object.keys( event.detail ).forEach( function( key ) {
                    const value = event.detail[ key ];
                    if ( value && value.id ) {
                        entry.detail[ key ] = value.id;
                    } else if ( key === "stack" ) {
                        entry.detail.stack = value.map( function( record ) {
                            return record.step +
                                ( record.branch ? "(" + record.branch + ")" : "" );
                        } );
                    } else {
                        entry.detail[ key ] = value;
                    }
                } );
            }
            events.push( entry );
        }, false );
    } );

    const page = function() {
        const active = document.querySelector( ".step.active" );
        return active ? active.id : null;
    };
    const subs = function( stepId ) {
        return Array.prototype.map.call(
            document.getElementById( stepId ).querySelectorAll( ".substep" ),
            function( el ) {
                return {
                    text: el.textContent,
                    visible: el.classList.contains( "substep-visible" ),
                    active: el.classList.contains( "substep-active" ),
                    opacity: window.getComputedStyle( el ).opacity
                };
            }
        );
    };
    const controls = function() {
        return {
            branchButtons: Array.prototype.map.call(
                document.querySelectorAll( "#impress-branch-controls .impress-branch-button" ),
                function( button ) {
                    return {
                        text: button.textContent,
                        disabled: button.disabled,
                        tag: button.tagName,
                        type: button.type
                    };
                }
            ),
            back: ( function() {
                const back = document.querySelector(
                    "#impress-branch-controls .impress-branch-back"
                );
                return back ? {
                    text: back.textContent,
                    disabled: back.disabled,
                    tag: back.tagName,
                    type: back.type
                } : null;
            } )(),
            containerCount: document.querySelectorAll( "#impress-branch-controls" ).length
        };
    };
    const eventTypesSince = function( index ) {
        return events.slice( index ).map( function( entry ) { return entry.type; } );
    };
    const rejectReasonsSince = function( index ) {
        return events.slice( index ).filter( function( entry ) {
            return entry.type === "impress:branch:rejected";
        } ).map( function( entry ) {
            return entry.detail.reason;
        } );
    };

    // Start a cross-page navigation and wait for the corresponding stepenter event.
    async function nav( label, fn ) {
        const enter = waitFor( document, window, "impress:stepenter" );
        const result = fn();
        assert.ok( result, label + " should return a truthy value" );
        const event = await enter;
        return event.target.id;
    }

    section( "1. Initial state and toolbar" );
    check( "current page is A", page() === "A" );
    const initialControls = controls();
    check( "branch names are shown verbatim as button text",
        JSON.stringify( initialControls.branchButtons.map( function( b ) {
            return b.text;
        } ) ) === JSON.stringify( [ "细讲", "略过" ] ) );
    check( "widgets are native <button type=button> elements (keyboard capable)",
        initialControls.branchButtons.every( function( b ) {
            return b.tag === "BUTTON" && b.type === "submit" === false &&
                b.disabled === false;
        } ) && initialControls.branchButtons.every( function( b ) {
            return b.type === "button";
        } ) );
    check( "no back button before any branch was taken",
        initialControls.back === null && initialControls.containerCount === 1 );

    section( "2. First substep group on A (same data-substep-order)" );
    const inPageNext = api.next();
    check( "an in-page substep next() is aborted (returns false)", inPageNext === false );
    check( "still on A after an in-page substep next", page() === "A" );
    let aSubs = subs( "A" );
    check( "the whole order=1 group is visible together",
        aSubs[ 0 ].visible && aSubs[ 1 ].visible && !aSubs[ 2 ].visible );
    check( "the whole order=1 group is active together",
        aSubs[ 0 ].active && aSubs[ 1 ].active && !aSubs[ 2 ].active );
    check( "visible substeps are actually rendered (CSS opacity 1 vs 0)",
        aSubs[ 0 ].opacity === "1" && aSubs[ 2 ].opacity === "0" );

    section( "3. A -> B via branch, mid-substep, and event order" );
    let mark = events.length;
    const enteredB = await nav( "branch 细讲", function() {
        return api.branch( "细讲" );
    } );
    check( "landed on B", enteredB === "B" && page() === "B" );

    // historychange is dispatched synchronously from inside the plugin's own stepenter
    // listener, so a listener registered later sees it before the outer stepenter event.
    // Assert the meaningful ordering: stepleave -> branch:take -> stepenter, and that the
    // history change is announced at enter time with reason "take".
    check( "event order: stepleave, branch:take, stepenter",
        JSON.stringify( eventTypesSince( mark ).filter( function( type ) {
            return type !== "impress:branch:historychange";
        } ) ) === JSON.stringify( [
            "impress:stepleave",
            "impress:branch:take",
            "impress:stepenter"
        ] ) );
    check( "a historychange(take) is announced at enter time",
        events.slice( mark ).filter( function( e ) {
            return e.type === "impress:branch:historychange";
        } ).map( function( e ) {
            return e.detail.reason;
        } ).join( "," ) === "take" );
    check( "the take event carries the branch name and both steps",
        ( function() {
            const take = events.filter( function( e ) {
                return e.type === "impress:branch:take";
            } ).pop();
            return take.detail.name === "细讲" && take.detail.from === "A" &&
                take.detail.target === "B";
        } )() );
    let bSubs = subs( "B" );
    check( "fresh visit of B starts with all substeps hidden",
        bSubs.every( function( s ) {
            return !s.visible && !s.active && s.opacity === "0";
        } ) );
    const controlsOnB = controls();
    check( "back button appears, enabled, labelled 返回来路",
        controlsOnB.back && controlsOnB.back.text === "返回来路" &&
        controlsOnB.back.disabled === false && controlsOnB.back.tag === "BUTTON" );

    section( "4. B -> A creates a second, independent visit of A" );
    await nav( "branch 回到A", function() {
        return api.branch( "回到A" );
    } );
    check( "landed back on A", page() === "A" );
    aSubs = subs( "A" );
    check( "the second visit of A starts pristine (old state not on the shared element)",
        aSubs.every( function( s ) {
            return !s.visible && !s.active && s.opacity === "0";
        } ) );
    check( "the history records two distinct A visits around B",
        JSON.stringify( events.filter( function( e ) {
            return e.type === "impress:branch:historychange";
        } ).pop().detail.stack ) ===
        JSON.stringify( [ "A", "B(细讲)", "A(回到A)" ] ) );

    section( "5. Back to B, then back to the first visit of A" );
    mark = events.length;
    await nav( "branchBack to B", function() {
        return api.branchBack();
    } );
    check( "first back lands on B (actual visit order, not DOM previous)", page() === "B" );
    check( "event order: stepleave, branch:back, stepenter",
        JSON.stringify( eventTypesSince( mark ).filter( function( type ) {
            return type !== "impress:branch:historychange";
        } ) ) === JSON.stringify( [
            "impress:stepleave",
            "impress:branch:back",
            "impress:stepenter"
        ] ) );
    check( "a historychange(back) is announced at enter time",
        events.slice( mark ).filter( function( e ) {
            return e.type === "impress:branch:historychange";
        } ).map( function( e ) {
            return e.detail.reason;
        } ).join( "," ) === "back" );
    bSubs = subs( "B" );
    check( "B is restored as it was left (pristine)",
        bSubs.every( function( s ) { return !s.visible; } ) );

    await nav( "branchBack to first A", function() {
        return api.branchBack();
    } );
    check( "second back lands on A", page() === "A" );
    aSubs = subs( "A" );
    check( "first visit of A restores its saved scene (order=1 group visible+active)",
        aSubs[ 0 ].visible && aSubs[ 1 ].visible && !aSubs[ 2 ].visible &&
        aSubs[ 0 ].active && aSubs[ 1 ].active && !aSubs[ 2 ].active &&
        aSubs[ 0 ].opacity === "1" && aSubs[ 2 ].opacity === "0" );
    check( "back button removed again once the origin visit is reached",
        controls().back === null );
    check( "branchBack() with no earlier visit returns false", api.branchBack() === false );
    check( "empty back is reported with reason empty-stack",
        events.filter( function( e ) {
            return e.type === "impress:branch:rejected";
        } ).pop().detail.reason === "empty-stack" );

    section( "6. A -> C directly has a different back destination than A -> B -> C" );

    // After backing all the way to the origin visit, choosing another branch must abandon
    // the segment that was just popped (A -> B -> A with its second A visit).
    await nav( "A -> B", function() {
        return api.branch( "细讲" );
    } );
    await nav( "B -> A (second visit)", function() {
        return api.branch( "回到A" );
    } );
    await nav( "back to B", function() {
        return api.branchBack();
    } );
    await nav( "back to the first A", function() {
        return api.branchBack();
    } );
    check( "back at the origin visit A with no back button",
        page() === "A" && controls().back === null );
    await nav( "take a different branch A -> C", function() {
        return api.branch( "略过" );
    } );
    await nav( "back only reaches the origin A", function() {
        return api.branchBack();
    } );
    check( "the abandoned B/second-A segment is gone",
        page() === "A" && controls().back === null );

    await nav( "direct branch A -> C", function() {
        return api.branch( "略过" );
    } );
    await nav( "back from C to A", function() {
        return api.branchBack();
    } );
    check( "after A -> C, back lands directly on A", page() === "A" );

    await nav( "A -> B", function() {
        return api.branch( "细讲" );
    } );
    await nav( "B -> C", function() {
        return api.branch( "去C" );
    } );
    await nav( "back from C to B", function() {
        return api.branchBack();
    } );
    check( "after A -> B -> C, back lands on B", page() === "B" );
    await nav( "back from B to A", function() {
        return api.branchBack();
    } );
    check( "and the next back lands on A", page() === "A" );

    section( "7. Invalid choices change nothing" );
    await nav( "A -> C to test C's bad choices", function() {
        return api.branch( "略过" );
    } );
    mark = events.length;
    const missing = api.branch( "坏链路" );
    const sameStep = api.branch( "本页" );
    const unknown = api.branch( "不存在的分支" );
    check( "missing target, same-step and unknown branches all return false",
        missing === false && sameStep === false && unknown === false );
    check( "still on C after all rejections", page() === "C" );
    check( "rejection reasons are missing-target, same-step, unknown-branch",
        JSON.stringify( rejectReasonsSince( mark ) ) === JSON.stringify( [
            "missing-target", "same-step", "unknown-branch"
        ] ) );
    check( "rejections produce no navigation events",
        eventTypesSince( mark ).every( function( type ) {
            return type === "impress:branch:rejected";
        } ) );

    section( "8. In-page substeps keep history; real cross-page next ends it" );
    await nav( "C -> A", function() {
        return api.branch( "回A" );
    } );
    await nav( "A -> B", function() {
        return api.branch( "细讲" );
    } );
    check( "back available before in-page substep navigation",
        controls().back && controls().back.disabled === false );
    api.next();
    api.next();
    check( "still on B after two substep reveals", page() === "B" );
    const bScene = subs( "B" );
    check( "both B substeps now visible and rendered",
        bScene[ 0 ].visible && bScene[ 1 ].visible &&
        bScene[ 0 ].opacity === "1" && bScene[ 1 ].opacity === "1" );
    check( "in-page substeps did not end the branch history",
        controls().back && controls().back.disabled === false );

    // Hiding a substep in-page is equally a no-leave navigation and must not end history.
    const hideResult = api.prev();
    check( "an in-page substep prev() is also aborted (returns false)", hideResult === false );
    check( "still on B after hiding a substep", page() === "B" );
    const bSceneAfterHide = subs( "B" );
    check( "hiding removed only the last substep",
        bSceneAfterHide[ 0 ].visible && !bSceneAfterHide[ 1 ].visible );
    check( "hiding a substep did not end the branch history either",
        controls().back && controls().back.disabled === false );

    // Reveal the hidden substep again, so the following next() really leaves the page.
    api.next();
    check( "both B substeps visible again before crossing pages",
        subs( "B" ).every( function( s ) { return s.visible; } ) );

    mark = events.length;
    await nav( "next really crosses to C once all substeps are shown", function() {
        return api.next();
    } );
    check( "a real cross-page next ends the segment (historychange 'end')",
        JSON.stringify( events.slice( mark ).filter( function( e ) {
            return e.type === "impress:branch:historychange";
        } ).map( function( e ) {
            return e.detail.reason;
        } ) ) === JSON.stringify( [ "end" ] ) );
    check( "no back button after the segment ended", controls().back === null );

    section( "9. goto() and hash navigation also end the segment" );
    await nav( "goto D", function() {
        return api.goto( "D" );
    } );
    check( "goto leaves the history empty", controls().back === null );
    await nav( "hash change to A", function() {
        window.location.hash = "#/A";
        return true;
    } );
    check( "hash navigation lands on A and history stays empty",
        page() === "A" && controls().back === null );

    section( "10. A pre-stepleave plugin can cancel a branch" );
    await nav( "A -> B to rebuild a segment", function() {
        return api.branch( "细讲" );
    } );
    await nav( "back to A", function() {
        return api.branchBack();
    } );
    const sceneBeforeCancel = JSON.stringify( subs( "A" ) );
    mark = events.length;
    let cancelArmed = true;
    window.impress.addPreStepLeavePlugin( function cancelOnce() {
        if ( cancelArmed ) {
            cancelArmed = false;
            return false;
        }
    }, 5 );
    const cancelled = api.branch( "略过" );
    check( "cancelled branch returns false", cancelled === false );
    check( "cancelled branch leaves the current page unchanged", page() === "A" );
    check( "cancellation only records a rejected event",
        JSON.stringify( events.slice( mark ).map( function( e ) {
            return e.type + ":" + ( e.detail.reason || "" );
        } ) ) === JSON.stringify( [ "impress:branch:rejected:cancelled" ] ) );
    check( "cancellation does not touch the substep scene",
        JSON.stringify( subs( "A" ) ) === sceneBeforeCancel );
    check( "controls are re-enabled after a cancellation",
        controls().branchButtons.every( function( b ) {
            return b.disabled === false;
        } ) );
    await nav( "a normal branch works again afterwards", function() {
        return api.branch( "细讲" );
    } );
    await nav( "back to A again", function() {
        return api.branchBack();
    } );

    // The same plugin can cancel a branchBack(); the popped visit must be restored.
    await nav( "A -> B for the back-cancel case", function() {
        return api.branch( "细讲" );
    } );
    const stackBefore = events.filter( function( e ) {
        return e.type === "impress:branch:historychange";
    } ).pop().detail.stack.join( "," );
    mark = events.length;
    cancelArmed = true;
    const backCancelled = api.branchBack();
    check( "a cancelled branchBack() returns false", backCancelled === false );
    check( "cancelled branchBack() stays on B", page() === "B" );
    check( "the rejected reason is cancelled",
        events.slice( mark ).filter( function( e ) {
            return e.type === "impress:branch:rejected";
        } ).pop().detail.reason === "cancelled" );
    check( "the popped visit is restored unchanged",
        events.filter( function( e ) {
            return e.type === "impress:branch:historychange";
        } ).pop().detail.stack.join( "," ) === stackBefore );
    check( "the cancelled branchBack() only emitted a rejected event",
        eventTypesSince( mark ).join( "," ) === "impress:branch:rejected" );
    await nav( "back to A still works afterwards", function() {
        return api.branchBack();
    } );

    section( "11. Calls during a transition are rejected and do not queue" );
    mark = events.length;
    const first = api.branch( "细讲" );
    check( "the first branch starts", !!first );
    check( "all controls are disabled while the transition is in flight",
        document.querySelectorAll( "#impress-branch-controls button" )
            .length > 0 &&
        Array.prototype.every.call(
            document.querySelectorAll( "#impress-branch-controls button" ),
            function( button ) { return button.disabled === true; }
        ) );
    const second = api.branch( "略过" );
    const backDuring = api.branchBack();
    check( "concurrent calls return false",
        second === false && backDuring === false );
    await waitFor( document, window, "impress:stepenter" );
    check( "exactly one navigation happened: we are on B", page() === "B" );
    check( "both concurrent calls were rejected as transition",
        JSON.stringify( rejectReasonsSince( mark ) ) ===
        JSON.stringify( [ "transition", "transition" ] ) );
    const buttonsAfter = controls();
    check( "buttons are enabled again once the transition completed",
        buttonsAfter.branchButtons.every( function( b ) {
            return b.disabled === false;
        } ) && ( !buttonsAfter.back || buttonsAfter.back.disabled === false ) );

    section( "12. Toolbar buttons are native, focusable and click-activatable" );

    // The mouse-timeout plugin hides the toolbar after inactivity, exactly as in a browser.
    // A user moves the mouse to reveal it; simulate that same event before using the
    // keyboard. (A hidden element is not focusable, per the HTML spec, in jsdom and browsers.)
    document.dispatchEvent( new window.MouseEvent( "mousemove", { bubbles: true } ) );
    check( "moving the mouse reveals the toolbar again",
        !document.body.classList.contains( "impress-mouse-timeout" ) &&
        window.getComputedStyle(
            document.getElementById( "impress-toolbar" )
        ).display !== "none" );

    const firstButton = document.querySelector(
        "#impress-branch-controls .impress-branch-button"
    );
    firstButton.focus();
    check( "a branch button can receive keyboard focus",
        document.activeElement === firstButton );
    check( "a branch button can receive keyboard focus",
        document.activeElement === firstButton );

    // Browsers map Enter/Space on a focused <button> to its click activation. jsdom does
    // not implement that implicit keyboard step, so exercise the activation itself, which
    // is exactly what the browser would trigger on a key press.
    const enteredViaButton = await nav( "button click", function() {
        firstButton.click();
        return true;
    } );
    check( "activating the focused branch button navigated B -> A",
        enteredViaButton === "A" && page() === "A" );

    // Rebuild a segment so a back button exists again.
    await nav( "A -> B again", function() {
        return api.branch( "细讲" );
    } );
    const backButton = document.querySelector( "#impress-branch-controls .impress-branch-back" );
    check( "a back button exists on B", !!backButton );
    document.dispatchEvent( new window.MouseEvent( "mousemove", { bubbles: true } ) );
    backButton.focus();
    check( "the back button can receive keyboard focus too",
        document.activeElement === backButton );
    await nav( "back button click", function() {
        backButton.click();
        return true;
    } );
    check( "activating the back button returned to A", page() === "A" );

    section( "13. tear() then init() leaves nothing behind" );
    const oldApi = window.impress();
    oldApi.tear();
    check( "tear removes the branch API from the old instance",
        typeof oldApi.branch === "undefined" &&
        typeof oldApi.branchBack === "undefined" );
    check( "tear removes the toolbar controls",
        document.querySelectorAll( "#impress-branch-controls" ).length === 0 );
    const reInit = window.impress();
    reInit.init();
    await waitFor( document, window, "impress:stepenter" );
    const afterReinit = {
        page: page(),
        controls: controls(),
        aSubs: subs( "A" ),
        hasApi: typeof reInit.branch === "function" &&
            typeof reInit.branchBack === "function"
    };
    check( "re-init recreates exactly one control container",
        afterReinit.controls.containerCount === 1 );
    check( "re-init starts on A with no history",
        afterReinit.page === "A" && afterReinit.controls.back === null );
    check( "re-init resets all substeps",
        afterReinit.aSubs.every( function( s ) { return !s.visible; } ) );
    check( "re-init re-adds the branch API", afterReinit.hasApi );

    // One navigation after re-init must produce exactly one historychange event, proving
    // the old document-level stepenter listener was removed rather than duplicated.
    mark = events.length;
    await nav( "post-reinit branch", function() {
        return reInit.branch( "细讲" );
    } );
    const historyCount = events.slice( mark ).filter( function( e ) {
        return e.type === "impress:branch:historychange";
    } ).length;
    check( "no duplicate listeners after re-init (one historychange per branch)",
        historyCount === 1 );
    reInit.tear();

    section( "14. Presentations without the feature are unaffected" );
    const plainHtml = [
        "<!doctype html><html><head><style>",
        ".substep { opacity: 0; }",
        ".substep.substep-visible { opacity: 1; }",
        "</style></head><body class='impress-not-supported'>",
        "<div id='impress' data-transition-duration='20'>",
        "  <div id='p1' class='step' data-x='0'><p class='substep'>one</p></div>",
        "  <div id='p2' class='step' data-x='500'><p>two</p></div>",
        "</div>",
        "</body></html>"
    ].join( "" );
    const plainVirtualConsole = new VirtualConsole();
    plainVirtualConsole.on( "jsdomError", function( err ) {
        if ( /Not implemented: Window's scrollTo/.test( err.message ) ) { return; }
        throw err;
    } );
    const plainDom = new JSDOM( plainHtml, {
        url: "file://" + path.join( repoRoot, "plain.html" ),
        pretendToBeVisual: true,
        runScripts: "outside-only",
        virtualConsole: plainVirtualConsole
    } );
    const plainWindow = plainDom.window;
    plainWindow.eval( fs.readFileSync( builtJsPath, "utf8" ) );
    const plainApi = plainWindow.impress();
    plainApi.init();
    await waitFor( plainWindow.document, plainWindow, "impress:stepenter" );
    check( "plain presentation initializes on its first step",
        plainWindow.document.querySelector( ".step.active" ).id === "p1" );
    check( "no branch controls are created without a toolbar",
        plainWindow.document.querySelectorAll( "#impress-branch-controls" ).length === 0 );
    check( "branch() is harmless and returns false without data-branches",
        plainApi.branch( "anything" ) === false );
    const subAborted = plainApi.next();
    check( "substep next() still works the old way (aborts, reveals a substep)",
        subAborted === false &&
        plainWindow.document.querySelector( ".substep" )
            .classList.contains( "substep-visible" ) );
    await nav2( plainWindow, "cross-page next", function() {
        return plainApi.next();
    } );
    check( "a following next() really crosses to p2",
        plainWindow.document.querySelector( ".step.active" ).id === "p2" );
    await nav2( plainWindow, "prev", function() {
        return plainApi.prev();
    } );
    check( "prev() really crosses back to p1",
        plainWindow.document.querySelector( ".step.active" ).id === "p1" );
    plainApi.tear();
    check( "plain presentation tears down cleanly",
        !plainWindow.document.body.classList.contains( "impress-enabled" ) );

    async function nav2( win, label, fn ) {
        const enter = waitFor( win.document, win, "impress:stepenter" );
        const result = fn();
        assert.ok( result, label );
        await enter;
    }

    section( "15. The minified production bundle behaves identically" );
    const minJsPath = path.join( repoRoot, "js", "impress.min.js" );
    if ( !fs.existsSync( minJsPath ) ) {
        throw new Error(
            "js/impress.min.js not found. Run `node build.js` before " +
            "`node tools/run-branch-history.cjs`."
        );
    }
    const minCtx = await createPresentation( demoPath, minJsPath );
    const minWindow = minCtx.window;
    const minDocument = minCtx.window.document;
    const minApi = minCtx.api;
    check( "min bundle exposes the branch API",
        typeof minApi.branch === "function" &&
        typeof minApi.branchBack === "function" );
    check( "min bundle renders the branch buttons",
        minDocument.querySelectorAll( ".impress-branch-button" ).length === 2 );
    check( "min bundle branchBack() is false with an empty history",
        minApi.branchBack() === false );
    minApi.next();
    const minA = minDocument.getElementById( "A" );
    check( "min bundle substep group revealed",
        minA.querySelectorAll( ".substep" )[ 0 ]
            .classList.contains( "substep-visible" ) );
    await nav2( minWindow, "min bundle branch", function() {
        return minApi.branch( "细讲" );
    } );
    check( "min bundle branch landed on B",
        minDocument.querySelector( ".step.active" ).id === "B" );
    await nav2( minWindow, "min bundle back", function() {
        return minApi.branchBack();
    } );
    check( "min bundle back landed on A and restored the saved substep scene",
        minDocument.querySelector( ".step.active" ).id === "A" &&
        minA.querySelectorAll( ".substep" )[ 0 ]
            .classList.contains( "substep-visible" ) &&
        !minA.querySelectorAll( ".substep" )[ 2 ]
            .classList.contains( "substep-visible" ) );
    check( "min bundle removes the back button at the origin",
        minDocument.querySelector( ".impress-branch-back" ) === null );
    minApi.tear();
    minWindow.close();

    console.log( "\nAll " + passed + " assertions passed." );
    window.close();
    plainWindow.close();
}

main().catch( function( err ) {
    console.error( "\nFAIL: " + ( err && err.message ? err.message : err ) );
    process.exitCode = 1;
} );
