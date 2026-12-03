"use strict";

// Contract tests for createTimeDomain. These run two real `node:vm` contexts
// that each own a distinct native Date, attach both to one shared domain, and
// drive the shared scheduler through event arrays.
const vm = require("node:vm");
const FakeTimers = require("../src/fake-timers-src.js");

const FAKE_METHODS = [
    "setTimeout",
    "clearTimeout",
    "setInterval",
    "clearInterval",
    "Date",
];

function createRealm() {
    const context = vm.createContext({
        setTimeout,
        clearTimeout,
        setInterval,
        clearInterval,
        queueMicrotask,
    });
    // Keep a handle on the realm's own native Date for identity checks.
    return vm.runInContext(
        "this.NativeDate = Date; this.NativeSetTimeout = setTimeout; globalThis",
        context,
    );
}

function attachPair(domain) {
    const realmA = createRealm();
    const realmB = createRealm();
    return {
        realmA,
        realmB,
        handleA: domain.attach(realmA),
        handleB: domain.attach(realmB),
    };
}

module.exports = async function run({ assert, check }) {
    // ---- 1. Two real realms, distinct native Date identities -------------
    const domain = FakeTimers.createTimeDomain({ now: 100, loopLimit: 50 });
    const { realmA, realmB, handleA, handleB } = attachPair(domain);

    check(
        realmA.NativeDate !== realmB.NativeDate,
        "the two vm realms must have different native Date constructors",
    );
    check(
        new realmA.Date() instanceof realmA.NativeDate,
        "realm A fake Date keeps A's native prototype identity",
    );
    check(
        !(new realmA.Date() instanceof realmB.NativeDate),
        "realm A Date is not an instance of realm B's native Date",
    );
    check(
        new realmB.Date() instanceof realmB.NativeDate &&
            !(new realmB.Date() instanceof realmA.NativeDate),
        "realm B fake Date keeps B's native prototype identity",
    );
    check(
        realmA.Date.parse === realmA.NativeDate.parse &&
            realmB.Date.parse === realmB.NativeDate.parse,
        "Date.parse stays the realm's own native method",
    );
    check(
        realmA.Date.UTC === realmA.NativeDate.UTC &&
            realmB.Date.UTC === realmB.NativeDate.UTC,
        "Date.UTC stays the realm's own native method",
    );
    check(
        realmA.Date.now() === 100 && realmB.Date.now() === 100,
        "both realms read the same shared initial now",
    );
    check(
        new realmA.Date().getTime() === 100 &&
            new realmB.Date().getTime() === 100,
        "new Date() in both realms sees the shared now",
    );

    // ---- 2. Cross-realm scheduling, same time, registration order --------
    const seen = [];
    realmA.setTimeout(() => seen.push("a1"), 5);
    realmB.setTimeout(() => seen.push("b1"), 5);
    realmA.setTimeout(() => seen.push("a2"), 5);
    realmB.setTimeout(() => seen.push("b2"), 5);

    domain.tick(5);
    check(
        seen.join(",") === "a1,b1,a2,b2",
        `same-time timers run in global registration order (got ${seen.join(
            ",",
        )})`,
    );
    check(
        domain.now === 105 &&
            realmA.Date.now() === 105 &&
            realmB.Date.now() === 105,
        "a shared tick advances both realms' clocks",
    );

    // ---- 3. Explicit microtasks drain after each callback, in order ------
    seen.length = 0;
    realmA.setTimeout(() => {
        seen.push("A");
        realmA.queueMicrotask(() => seen.push("micro-A"));
        realmB.queueMicrotask(() => seen.push("micro-B"));
    }, 5);
    realmB.setTimeout(() => {
        seen.push("B");
        realmB.queueMicrotask(() => seen.push("micro-B2"));
    }, 5);
    realmA.setTimeout(() => seen.push("A2"), 5);

    domain.tick(5);
    check(
        seen.join(",") === "A,micro-A,micro-B,B,micro-B2,A2",
        "explicit microtasks drain in global registration order before the next timer",
    );

    // ---- 4. Zero-delay rescheduling inside a callback defers 1ms ---------
    seen.length = 0;
    const duringNow = [];
    realmA.setTimeout(() => {
        seen.push("outer");
        duringNow.push(domain.now);
        // Registered through the *other* realm: this must not bypass the rule.
        realmB.setTimeout(() => {
            seen.push("inner");
            duringNow.push(domain.now);
        }, 0);
    }, 5);

    domain.tick(5);
    check(
        seen.join(",") === "outer",
        "a zero-delay timer created during a tick does not fire in the same tick",
    );
    domain.tick(1);
    check(
        seen.join(",") === "outer,inner" &&
            duringNow[1] - duringNow[0] === 1,
        "cross-realm zero-delay registration is deferred by exactly 1ms",
    );

    // ---- 5. Handles are owned by the realm that registered them ----------
    // Cross-realm clears are ignored (the library's normal unknown-id path),
    // so B cannot cancel a timer A registered.
    seen.length = 0;
    const handleFromA = realmA.setTimeout(() => seen.push("owned-A"), 30);
    const otherHandleFromB = realmB.setTimeout(() => seen.push("owned-B"), 30);
    realmB.clearTimeout(handleFromA);
    check(
        Number(otherHandleFromB) !== Number(handleFromA),
        "handles minted by different realms are distinct",
    );
    domain.tick(30);
    check(
        seen.join(",") === "owned-A,owned-B",
        "B's clear of A's handle does not cancel A's task",
    );

    // ---- 6. Intervals, cancellation, and detach isolation -----------------
    seen.length = 0;
    let ticks = 0;
    const intervalHandle = realmA.setInterval(() => {
        ticks++;
        seen.push(`i${ticks}`);
        if (ticks === 2) {
            realmA.clearInterval(intervalHandle);
        }
    }, 3);
    domain.tick(20);
    check(
        seen.join(",") === "i1,i2",
        "an interval cancels itself from its own realm",
    );

    seen.length = 0;
    realmA.setTimeout(() => {
        seen.push("A-before");
        // Registered by a callback in A, but the timer belongs to B.
        realmB.setTimeout(() => seen.push("B-from-A"), 10);
    }, 50);
    realmA.queueMicrotask(() => seen.push("micro-A-pending"));

    domain.tick(50);
    check(seen.join(",") === "micro-A-pending,A-before", "A callback ran");

    handleA.detach();
    check(
        realmA.Date === realmA.NativeDate,
        "detach restores realm A's original Date",
    );
    check(
        realmB.Date.isFake === true && realmB.Date.now() === domain.now,
        "realm B stays installed and shares the clock after A detaches",
    );

    domain.tick(10);
    check(
        seen.join(",") === "micro-A-pending,A-before,B-from-A",
        "a B timer registered from an A callback survives detach of A",
    );

    // ---- 7. Third-party override is not clobbered by detach --------------
    const realmC = createRealm();
    const handleC = domain.attach(realmC);
    const thirdPartySetTimeout = function thirdParty() {
        return "third-party";
    };
    realmC.setTimeout = thirdPartySetTimeout;
    handleC.detach();
    check(
        realmC.setTimeout === thirdPartySetTimeout,
        "detach does not overwrite a third-party change to an installed global",
    );
    check(
        realmC.Date === realmC.NativeDate,
        "detach still restores the Date this install owned",
    );

    // ---- 8. Reattach after detach; detached microtasks do not run ---------
    const realmD = createRealm();
    const realmE = createRealm();
    const domain2 = FakeTimers.createTimeDomain({ now: 7 });
    const handleD = domain2.attach(realmD);
    const handleE = domain2.attach(realmE);

    const pending = [];
    realmD.setTimeout(() => pending.push("D-timer"), 10);
    realmD.queueMicrotask(() => pending.push("D-micro"));
    handleD.detach();
    domain2.tick(10);
    check(
        pending.length === 0,
        "detach clears both the realm's timers and its explicit microtasks",
    );

    const reattach = domain2.attach(realmD);
    check(
        realmD.Date.isFake === true && realmD.Date.now() === domain2.now,
        "a detach realm can be reattached to the same domain",
    );
    reattach.detach();
    handleE.detach();

    // ---- 9. setSystemTime shifts all views without changing waits ---------
    const realmF = createRealm();
    const realmG = createRealm();
    const domain3 = FakeTimers.createTimeDomain({ now: 0 });
    const handleF = domain3.attach(realmF);
    const handleG = domain3.attach(realmG);

    const waitSeen = [];
    realmF.setTimeout(() => waitSeen.push("F"), 40);
    realmG.setTimeout(() => waitSeen.push("G"), 40);
    domain3.tick(20); // 20ms elapsed, 20ms of waiting remain

    domain3.setSystemTime(5000);
    check(
        domain3.now === 5000 &&
            realmF.Date.now() === 5000 &&
            realmG.Date.now() === 5000,
        "setSystemTime updates the shared clock visible in both realms",
    );
    domain3.tick(19);
    check(
        waitSeen.length === 0,
        "setSystemTime does not shorten the remaining wait of pending timers",
    );
    domain3.tick(1);
    check(
        waitSeen.join(",") === "F,G",
        "pending timers fire after their original remaining delay",
    );

    // ---- 10. Invalid and duplicate attach are rejected before mutation ----
    const nativeDateF = realmF.NativeDate;
    const nativeSetTimeoutF = realmF.NativeSetTimeout;
    let duplicateError = null;
    try {
        domain3.attach(realmF);
    } catch (error) {
        duplicateError = error;
    }
    check(
        duplicateError !== null &&
            realmF.Date === domain3.clocks[0]?.Date &&
            realmF.setTimeout !== nativeSetTimeoutF,
        "duplicate attach is rejected without altering the existing install",
    );

    const realmH = createRealm();
    const beforeDate = realmH.Date;
    const beforeSetTimeout = realmH.setTimeout;
    let invalidError = null;
    try {
        domain3.attach(realmH, { toFake: ["setTimeout", "notATimer"] });
    } catch (error) {
        invalidError = error;
    }
    check(
        invalidError !== null &&
            realmH.Date === beforeDate &&
            realmH.setTimeout === beforeSetTimeout,
        "invalid attach is rejected before any global is rewritten",
    );

    handleF.detach();
    handleG.detach();
    check(
        realmF.Date === nativeDateF && realmG.Date === realmG.NativeDate,
        "detaching the last realms restores their native Date objects",
    );

    // ---- 11. loopLimit is a single budget across realms ------------------
    const realmI = createRealm();
    const realmJ = createRealm();
    const limited = FakeTimers.createTimeDomain({ now: 0, loopLimit: 2 });
    const handleI = limited.attach(realmI);
    const handleJ = limited.attach(realmJ);
    const limitedSeen = [];
    realmI.setTimeout(() => limitedSeen.push("i1"), 1);
    realmJ.setTimeout(() => limitedSeen.push("j1"), 1);
    realmI.setTimeout(() => limitedSeen.push("i2"), 1);
    realmJ.setTimeout(() => limitedSeen.push("j2"), 1);

    let loopError = null;
    try {
        limited.runAll();
    } catch (error) {
        loopError = error;
    }
    check(
        loopError !== null && /infinite loop/i.test(loopError.message),
        "runAll aborts once the shared loop budget is exhausted",
    );
    check(
        limitedSeen.join(",") === "i1,j1" && limited.countTimers() === 2,
        "the remaining cross-realm queue stays diagnosable after the abort",
    );

    // A recursive cross-realm zero-delay timer is also bounded by one budget.
    const realmK = createRealm();
    const realmL = createRealm();
    const recursive = FakeTimers.createTimeDomain({ now: 0, loopLimit: 2 });
    const handleK = recursive.attach(realmK);
    const handleL = recursive.attach(realmL);
    let recursionCount = 0;
    realmK.setTimeout(function spin() {
        recursionCount++;
        if (recursionCount < 10) {
            realmL.setTimeout(spin, 0);
        }
    }, 1);
    let tickError = null;
    try {
        recursive.tick(100);
    } catch (error) {
        tickError = error;
    }
    check(
        tickError !== null && recursionCount === 2,
        "tick enforces the same unified budget across realm hops",
    );

    handleK.detach();
    handleL.detach();
    handleI.detach();
    handleJ.detach();

    // ---- 12. Legacy behavior stays independent ---------------------------
    const legacyA = createRealm();
    const legacyB = createRealm();
    const clockA = FakeTimers.withGlobal(legacyA).install({
        now: 100,
        toFake: FAKE_METHODS.concat("queueMicrotask"),
    });
    const clockB = FakeTimers.withGlobal(legacyB).install({
        now: 100,
        toFake: FAKE_METHODS.concat("queueMicrotask"),
    });
    const legacySeen = [];
    try {
        legacyA.setTimeout(() => {
            legacySeen.push("la");
            legacyA.queueMicrotask(() => legacySeen.push("ma"));
        }, 5);
        legacyB.setTimeout(() => legacySeen.push("lb"), 5);

        clockA.tick(5);
        check(
            legacySeen.join(",") === "la,ma",
            "legacy withGlobal installs keep their own independent schedules",
        );
        check(
            legacyA.Date.now() === 105 && legacyB.Date.now() === 100,
            "legacy clocks advance independently",
        );
        clockB.tick(5);
        check(
            legacySeen.join(",") === "la,ma,lb",
            "the second legacy clock fires only when it is ticked",
        );
        check(
            new legacyA.Date() instanceof legacyA.NativeDate,
            "legacy install still preserves native Date identity",
        );
    } finally {
        clockA.uninstall();
        clockB.uninstall();
    }
    check(
        legacyA.Date === legacyA.NativeDate &&
            legacyB.Date === legacyB.NativeDate,
        "legacy uninstall restores both native Date objects",
    );

    handleB.detach();
    handleE.detach();
    handleG.detach();
    handleJ.detach();
    handleD.detach();
    handleF.detach();
    handleI.detach();
    reattach.detach();
    handleC.detach();
    handleA.detach();

    // Keep the exported assertion count honest even if a check is a no-op.
    assert.ok(true);
};
