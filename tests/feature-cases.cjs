"use strict";
// Feature cases for CommandManager.replayAsync: ordered async macro replay,
// argument snapshots, session pinning, stop reasons, afterExec timing and the
// macro's undo boundary.
const {EditSession} = require("../src/edit_session");
const {UndoManager} = require("../src/undomanager");
const {CommandManager} = require("../src/commands/command_manager");

/**
 * Resolves on a later macrotask so a test can observe pending state between
 * steps instead of relying on microtask ordering.
 */
const tick = () => new Promise((resolve) => setTimeout(resolve, 0));

/**
 * A manually settled promise.
 */
function deferred() {
    let resolve, reject;
    const promise = new Promise((res, rej) => {
        resolve = res;
        reject = rej;
    });
    return {promise, resolve, reject};
}

function makeEditor(session) {
    const editor = {
        session,
        $readOnly: false,
        destroyed: false,
        _emit() {},
        getSession() {
            return this.session;
        },
        setSession(next) {
            this.session = next;
        }
    };
    return editor;
}

function makeSession(value) {
    const session = new EditSession(value);
    session.setUndoManager(new UndoManager());
    return session;
}

/**
 * Builds an editor with a handful of test commands. `wait` returns a promise
 * the test settles by hand; `insert` edits synchronously.
 */
function makeHarness(initialValue) {
    const session = makeSession(initialValue);
    const editor = makeEditor(session);
    const calls = [];
    const settled = [];

    const commands = [
        {
            name: "insert",
            exec(ed, args) {
                calls.push({name: "insert", args: JSON.parse(JSON.stringify(args || {}))});
                ed.session.insert({row: 0, column: 0}, args.text);
            }
        },
        {
            name: "wait",
            exec(ed, args) {
                const pending = deferred();
                // A real async command captures the session it started on.
                const target = ed.getSession();
                calls.push({name: "wait", args: JSON.parse(JSON.stringify(args || {}))});
                settled.push(pending);
                return pending.promise.then(() => {
                    target.insert({row: 0, column: 0}, args.text);
                });
            }
        },
        {
            name: "fail",
            exec() {
                return Promise.reject(new Error("rejected on purpose"));
            }
        },
        {
            name: "refuse",
            exec() {
                return false;
            }
        },
        {
            name: "togglerecording",
            exec(ed) {
                ed.commands.toggleRecording(ed);
            }
        }
    ];

    const manager = new CommandManager("win", commands);
    // Editor-like object commands use to toggle recording.
    editor.commands = manager;
    const events = [];
    manager.on("afterExec", (e) => {
        events.push({
            name: e.command && e.command.name ? e.command.name : null,
            step: e.macroStep || null,
            stoppedReason: e.macroStoppedReason || null,
            returnValue: e.returnValue
        });
    });

    return {manager, editor, session, calls, settled, events, commands};
}

exports.run = async function run(check) {
    // 1. Recording snapshots command name and JSON args.
    {
        const h = makeHarness("base\n");
        const original = {text: "A", meta: {list: [1, 2]}};
        h.manager.exec("togglerecording", h.editor);
        h.manager.exec("insert", h.editor, original);
        original.text = "MUTATED";
        original.meta.list.push(3);
        h.manager.exec("togglerecording", h.editor);

        check(h.manager.macro.length === 1, "recording captures one step");
        const recorded = h.manager.macro[0];
        check(typeof recorded[0] === "string" && recorded[0] === "insert",
            "recording stores the command name, not the command object");
        check(recorded[1].text === "A" && recorded[1].meta.list.length === 2,
            "recording snapshots JSON args before the caller mutates them");
        check(original.text === "MUTATED" && original.meta.list.length === 3,
            "the caller's object still reflects its own mutation");
        h.manager.macro = null;
    }

    // 2. Async steps run strictly one after another in recording order, and
    //    afterExec for a step is published only after that step settles.
    {
        const h = makeHarness("base\n");
        h.manager.macro = [
            ["insert", {text: "A"}],
            ["wait", {text: "B"}],
            ["insert", {text: "C"}]
        ];
        const promise = h.manager.replayAsync(h.editor);
        check(!!promise && typeof promise.then === "function", "replayAsync returns a promise");
        await tick();

        check(h.calls.length === 2, "only the first two steps started before the async step settled");
        check(h.calls[1].name === "wait" && h.calls[1].args.text === "B",
            "the second step started exactly as the async step");
        check(h.session.getValue() === "Abase\n",
            "the async step has not edited the document while unsettled");
        check(h.events.length === 1 && h.events[0].name === "insert" && h.events[0].step.index === 0,
            "afterExec for step 0 is published while step 1 is still pending");

        h.settled[0].resolve();
        await tick();
        const result = await promise;

        check(h.session.getValue() === "CBAbase\n",
            "document contains the ordered result of all three steps");
        check(h.events.map((e) => `${e.step.index}:${e.name}:${e.stoppedReason || "done"}`)
            .join("|") === "0:insert:done|1:wait:done|2:insert:done",
            "afterExec order matches the executed step order");
        check(result.stopped === false && result.completed === 3 && result.total === 3,
            "a fully successful replay reports three completed steps");
        check(result.completedCommands.join(",") === "insert,wait,insert",
            "result lists every completed step by command name");
    }

    // 3. Replaying the same macro while one replay is pending returns the
    //    exact same promise and never starts a second run.
    {
        const h = makeHarness("base\n");
        h.manager.macro = [["wait", {text: "A"}], ["insert", {text: "Z"}]];
        const first = h.manager.replayAsync(h.editor);
        const second = h.manager.replayAsync(h.editor);
        check(first === second, "a second concurrent replayAsync returns the same promise");
        await tick();
        check(h.settled.length === 1 && h.calls.length === 1,
            "the concurrent call did not start a second command");
        h.settled[0].resolve();
        await first;
        check(h.session.getValue() === "ZAbase\n", "the single replayed macro applied both steps in order");
    }

    // 4. Switching the editor to another document stops the remaining steps
    //    and leaves the new document untouched.
    {
        const h = makeHarness("base\n");
        h.manager.macro = [
            ["wait", {text: "A"}],
            ["insert", {text: "B"}],
            ["wait", {text: "C"}]
        ];
        const promise = h.manager.replayAsync(h.editor);
        await tick();
        check(h.settled.length === 1, "the first async step is pending before the switch");

        const other = makeSession("other\n");
        h.editor.setSession(other);
        h.settled[0].resolve();
        const result = await promise;

        check(other.getValue() === "other\n", "the new session receives none of the macro's edits");
        check(h.session.getValue() === "Abase\n",
            "the pinned session keeps the edit the pending step completed");
        check(result.stopped === true && result.reason === "session-changed" && result.index === 1,
            "the replay stops with reason session-changed at step index 1");
        check(result.completed === 1 && result.completedCommands.join(",") === "wait",
            "only the step that finished before the switch counts as completed");
        check(h.events.length === 2 && h.events[1].stoppedReason === "session-changed" &&
            h.events[1].step.index === 1 && h.events[1].step.name === "insert",
            "afterExec reports which step stopped after the document switch");
        check(h.calls.length === 1, "the commands after the switch were never invoked");
    }

    // 5. A rejected async command stops the replay and is visible to listeners.
    {
        const h = makeHarness("base\n");
        h.manager.macro = [
            ["insert", {text: "A"}],
            ["fail"],
            ["insert", {text: "C"}]
        ];
        const result = await h.manager.replayAsync(h.editor);

        check(h.session.getValue() === "Abase\n", "edits before the rejection are kept and later steps skipped");
        check(result.stopped === true && result.reason === "rejected" && result.index === 1,
            "a rejected command stops the replay at its step");
        check(result.error instanceof Error && result.error.message === "rejected on purpose",
            "the rejection is reported on the result");
        check(result.completed === 1 && result.completedCommands.join(",") === "insert",
            "steps completed before the rejection are recorded");
        check(h.events.length === 2 && h.events[1].name === "fail" &&
            h.events[1].stoppedReason === "rejected" && h.events[1].returnValue === false,
            "afterExec for the rejected step publishes its failure");
    }

    // 6. Returning false, throwing, and missing/unavailable commands each stop.
    {
        const h = makeHarness("base\n");
        h.manager.macro = [["refuse"], ["insert", {text: "C"}]];
        const refused = await h.manager.replayAsync(h.editor);
        check(refused.reason === "returned-false" && refused.index === 0,
            "a command returning false stops the replay");
        check(h.session.getValue() === "base\n", "a refused first step leaves the document unchanged");

        const h2 = makeHarness("base\n");
        h2.commands.push({
            name: "throw",
            exec() {
                throw new Error("thrown");
            }
        });
        h2.manager.addCommand(h2.commands[h2.commands.length - 1]);
        h2.manager.macro = [["throw"], ["insert", {text: "C"}]];
        const thrown = await h2.manager.replayAsync(h2.editor);
        check(thrown.reason === "threw" && thrown.error.message === "thrown",
            "a synchronous throw stops the replay and keeps the error");

        const h3 = makeHarness("base\n");
        h3.manager.macro = [["insert", {text: "A"}], ["ghost"], ["insert", {text: "C"}]];
        const missing = await h3.manager.replayAsync(h3.editor);
        check(missing.reason === "missing-command" && missing.index === 1 &&
            h3.session.getValue() === "Abase\n", "a command missing at replay time stops later steps");

        const h4 = makeHarness("base\n");
        h4.manager.addCommand({
            name: "unavailable",
            isAvailable: () => false,
            exec() {}
        });
        h4.manager.macro = [["unavailable"], ["insert", {text: "C"}]];
        const unavailable = await h4.manager.replayAsync(h4.editor);
        check(unavailable.reason === "unavailable" && unavailable.index === 0,
            "a command that is not available stops the replay");
    }

    // 7. The macro's edits form one undo group in the original session,
    //    distinct from the user edits before and after the replay.
    {
        const h = makeHarness("base\n");
        h.session.insert({row: 0, column: 0}, "user-before\n".replace("\n", ""));

        h.manager.macro = [
            ["insert", {text: "A"}],
            ["wait", {text: "B"}],
            ["insert", {text: "C"}]
        ];
        const promise = h.manager.replayAsync(h.editor);
        await tick();
        h.settled[0].resolve();
        await promise;

        const afterMacro = h.session.getValue();
        check(afterMacro === "CBAuser-beforebase\n", "the replay edits sit after the user's earlier edit");

        h.session.insert({row: 0, column: 0}, "user-after");
        check(h.session.getValue() === "user-afterCBAuser-beforebase\n",
            "the user edit after the replay applies on top");

        const undo = h.session.getUndoManager();
        undo.undo(h.session);
        check(h.session.getValue() === afterMacro, "one undo reverts only the user edit after the replay");
        undo.undo(h.session);
        check(h.session.getValue() === "user-beforebase\n",
            "the next single undo reverts the entire macro as one group");
        undo.undo(h.session);
        check(h.session.getValue() === "base\n", "the user edit before the replay has its own undo group");
    }

    // 8. Plain exec keeps its synchronous afterExec timing; replayAsync waits.
    {
        const h = makeHarness("base\n");
        let syncAfter = null;
        const listener = (e) => {
            syncAfter = e.command && e.command.name;
        };
        h.manager.on("afterExec", listener);
        h.manager.exec("insert", h.editor, {text: "S"});
        check(syncAfter === "insert", "exec publishes afterExec synchronously before exec returns");

        h.manager.macro = [["wait", {text: "W"}]];
        const promise = h.manager.replayAsync(h.editor);
        let observedWhilePending = null;
        const pendingListener = (e) => {
            if (e.macroReplay && e.macroStep && e.macroStep.index === 0)
                observedWhilePending = true;
        };
        h.manager.on("afterExec", pendingListener);
        check(observedWhilePending === null, "no afterExec for the macro step before it settles");
        h.settled[0].resolve();
        await promise;
        check(observedWhilePending === true, "the async step publishes afterExec after it settles");
        h.manager.off("afterExec", pendingListener);

        // Commands produced by an async replay must not be recorded, even
        // while recording is active.
        h.manager.macro = [];
        h.manager.toggleRecording(h.editor);
        check(h.manager.recording === true, "recording is active during the test");
        h.manager.macro.push(["insert", {text: "R"}]);
        await h.manager.replayAsync(h.editor);
        check(h.manager.macro.length === 1 && h.manager.macro[0][0] === "insert" &&
            h.manager.macro[0][1].text === "R",
            "a replay command is not recorded into an active macro");
        check(h.session.getValue().includes("R"),
            "the replayed command still applied to the document");
        h.manager.toggleRecording(h.editor);
    }
};
