"use strict";
/**
 *
 * @typedef {import("../editor").Editor} Editor
 */
var oop = require("../lib/oop");
var MultiHashHandler = require("../keyboard/hash_handler").MultiHashHandler;
var EventEmitter = require("../lib/event_emitter").EventEmitter;

/**
 * Returns a JSON serializable copy of `value`. Macro arguments are snapshotted
 * while recording so that later mutations of the caller's object cannot change
 * the recorded macro.
 * @param {any} value
 * @returns {any}
 */
function cloneMacroArgs(value) {
    if (value === undefined || value === null)
        return value;
    try {
        var json = JSON.stringify(value);
        if (json === undefined)
            return undefined;
        return JSON.parse(json);
    } catch (e) {
        // Not JSON serializable: keep the original reference rather than
        // silently dropping the argument.
        return value;
    }
}

/**
 * @param {import("../editor").Editor} editor
 * @returns {any}
 */
function getEditorSession(editor) {
    if (!editor)
        return null;
    if (typeof editor.getSession === "function")
        return editor.getSession();
    return editor.session;
}

/**
 * @param {any} command
 * @returns {string | null}
 */
function getCommandName(command) {
    if (typeof command === "string")
        return command;
    if (command && typeof command.name === "string")
        return command.name;
    return null;
}

/**
 * Forces the next document change in `session` to start a brand new undo
 * group, so that edits made by a macro replay do not merge with the user
 * edits that surround it.
 * @param {any} session
 */
function startUndoBoundary(session) {
    if (!session || session.destroyed)
        return;
    if (typeof session.markUndoGroup == "function")
        session.markUndoGroup();
    var undoManager = typeof session.getUndoManager == "function" ? session.getUndoManager() : null;
    if (undoManager && typeof undoManager.startNewGroup == "function")
        undoManager.startNewGroup();
}

/**
 * Records where a replayed macro starts in the session undo stack.
 * @param {any} session
 * @returns {{undoManager: any, index: number}|null}
 */
function captureUndoGroupStart(session) {
    var undoManager = session && typeof session.getUndoManager == "function" ? session.getUndoManager() : null;
    if (!undoManager || !Array.isArray(undoManager.$undoStack))
        return null;
    return {undoManager: undoManager, index: undoManager.$undoStack.length};
}

/**
 * Collapses every undo group created during a replay into one, so a single
 * undo reverts the whole macro even when asynchronous steps are separated by
 * the undo manager's merge timer.
 * @param {{undoManager: any, index: number}|null} start
 */
function coalesceUndoGroups(start) {
    if (!start)
        return;
    var undoManager = start.undoManager;
    var stack = undoManager.$undoStack;
    if (!Array.isArray(stack) || stack.length <= start.index + 1)
        return;

    var groups = stack.splice(start.index);
    var merged = [];
    for (var i = 0; i < groups.length; i++) {
        for (var j = 0; j < groups[i].length; j++)
            merged.push(groups[i][j]);
    }
    if (merged.length)
        stack.push(merged);
    undoManager.lastDeltas = null;
}

/**
 * @param {string} reason
 * @param {number} total
 * @returns {any}
 */
function immediateReplayResult(reason, total) {
    return {
        completed: 0,
        total: total || 0,
        stopped: true,
        reason: reason,
        command: null,
        index: null,
        completedCommands: []
    };
}

class CommandManager extends MultiHashHandler{
    /**
     * new CommandManager(platform, commands)
     * @param {import("../keyboard/hash_handler").Platform} platform Identifier for the platform; must be either `"mac"` or `"win"`
     * @param {any[]} commands A list of commands
     **/
    constructor(platform, commands) {
        super(commands, platform);
        this.byName = this.commands;
        this.setDefaultHandler("exec", function(e) {
            if (!e.args) {
                return e.command.exec(e.editor, {}, e.event, true);
            }
            return e.command.exec(e.editor, e.args, e.event, false);
        });
    }

    /**
     *
     * @param {string | string[] | import("../../ace-internal").Ace.Command} command
     * @param {Editor} editor
     * @param {any} args
     * @returns {boolean}
     */
    exec(command, editor, args) {
        if (Array.isArray(command)) {
            for (var i = command.length; i--; ) {
                if (this.exec(command[i], editor, args)) return true;
            }
            return false;
        }

        if (typeof command === "string")
            command = this.commands[command];

        var e = {editor: editor, command: command, args: args};

        if (!this.canExecute(command, editor)) {
            this._signal("commandUnavailable", e);
            return false;
        }

        e.returnValue = this._emit("exec", e);
        this._signal("afterExec", e);

        return e.returnValue === false ? false : true;
    }

    /**
     *
     * @param {string | import("../../ace-internal").Ace.Command} command
     * @param {Editor} editor
     * @returns {boolean}
     */
    canExecute(command, editor) {
        if (typeof command === "string")
            command = this.commands[command];

        if (!command)
            return false;

        if (editor && editor.$readOnly && !command.readOnly)
            return false;

        if (this.$checkCommandState != false && command.isAvailable && !command.isAvailable(editor))
            return false;

        return true;
    }


    /**
     * @param {Editor} editor
     * @returns {boolean}
     */
    toggleRecording(editor) {
        if (this.$inReplay || this.$inAsyncReplay)
            return;

        editor && editor._emit("changeStatus");
        if (this.recording) {
            this.macro.pop();
            this.off("exec", this.$addCommandToMacro);

            if (!this.macro.length)
                this.macro = this.oldMacro;

            return this.recording = false;
        }
        if (!this.$addCommandToMacro) {
            this.$addCommandToMacro = function(e) {
                // Commands produced by a replay must never be recorded again.
                if (this.$inReplay || this.$inAsyncReplay || e.macroReplay)
                    return;
                var name = getCommandName(e.command);
                var args = cloneMacroArgs(e.args);
                this.macro.push(name ? [name, args] : [e.command, args]);
            }.bind(this);
        }

        this.oldMacro = this.macro;
        this.macro = [];
        this.on("exec", this.$addCommandToMacro);
        return this.recording = true;
    }

    /**
     * Replays the recorded macro asynchronously, running commands in recording
     * order and waiting for each command to settle before starting the next.
     *
     * Commands are resolved by name against the commands registered at replay
     * time. A missing/unavailable command, a command returning `false`, a
     * synchronous throw, or a rejected promise stops the replay; the returned
     * result reports how many steps completed and why the remainder stopped.
     *
     * The editor session is pinned when the replay starts. If the editor
     * switches session or is destroyed while a command is pending, no further
     * command runs against the new document. Completed edits are not rolled
     * back; they share a single undo group in the original session, separate
     * from user edits before and after the replay.
     *
     * Calling this again before the current replay settles returns the same
     * promise.
     *
     * @param {Editor} editor
     * @returns {Promise<{completed: number, total: number, stopped: boolean, reason: string|null, command: string|null, index: number|null, completedCommands: string[], error?: any}>}
     */
    replayAsync(editor) {
        if (this.$asyncReplayPromise)
            return this.$asyncReplayPromise;

        // Unlike synchronous replay(), do not toggle recording off: commands
        // run by the replay are suppressed from the active recording by the
        // `$inAsyncReplay` guard in `$addCommandToMacro`.
        var macro = this.macro;
        if (this.$inReplay)
            return Promise.resolve(immediateReplayResult("replay-in-progress", macro ? macro.length : 0));
        if (!macro)
            return Promise.resolve(immediateReplayResult("no-macro", 0));

        var session = getEditorSession(editor);
        if (!session || session.destroyed)
            return Promise.resolve(immediateReplayResult("no-session", macro.length));

        var steps = macro.map(function(x) {
            if (typeof x == "string")
                return {name: x, args: undefined, hasArgs: false};
            return {
                name: getCommandName(x[0]),
                args: cloneMacroArgs(x[1]),
                hasArgs: x.length > 1 && x[1] !== undefined
            };
        });

        var self = this;
        var total = steps.length;
        var completed = 0;
        var completedCommands = [];
        var index = 0;
        var finished = false;

        var result = {
            completed: 0,
            total: total,
            stopped: false,
            reason: null,
            command: null,
            index: null,
            completedCommands: completedCommands
        };

        var resolveReplay;
        var replayPromise = this.$asyncReplayPromise = new Promise(function(resolve) {
            resolveReplay = resolve;
        });
        this.$inAsyncReplay = true;
        this.$inReplay = true;
        startUndoBoundary(session);
        var undoStart = captureUndoGroupStart(session);

        function finish(reason, step, error) {
            if (finished)
                return;
            finished = true;
            result.completed = completed;
            result.stopped = !!reason;
            result.reason = reason || null;
            result.command = step ? step.name : null;
            result.index = reason ? index : null;
            if (error !== undefined)
                result.error = error;

            self.$inAsyncReplay = false;
            self.$inReplay = false;
            self.$asyncReplayPromise = null;
            coalesceUndoGroups(undoStart);
            // Separate any later user edits from the macro's undo group.
            startUndoBoundary(session);
            resolveReplay(result);
        }

        /**
         * Builds the event for `afterExec` for a step of the replay.
         */
        function replayEvent(step, command) {
            return {
                editor: editor,
                command: command || null,
                args: step && step.hasArgs ? step.args : undefined,
                macroReplay: true
            };
        }

        function publish(e, step, reason, error, returnValue) {
            e.macroReplay = true;
            e.macroStep = {
                index: index,
                name: step ? step.name : null,
                total: total
            };
            e.macroStoppedReason = reason || null;
            if (reason)
                e.returnValue = false;
            else if (returnValue !== undefined)
                e.returnValue = returnValue;
            if (error !== undefined)
                e.error = error;
            try {
                self._signal("afterExec", e);
            } catch (listenerError) {
                // A faulty listener must not abort or hang the replay.
                if (!e.listenerError)
                    e.listenerError = listenerError;
            }
        }

        /**
         * A step did not run (session changed/destroyed, missing or
         * unavailable command). Its `afterExec` event carries the recorded step
         * name and the reason so listeners know where the replay stopped.
         */
        function stopBefore(reason, step, e, error) {
            publish(e || replayEvent(step), step, reason, error);
            finish(reason, step, error);
        }

        function stepCompleted(step, e, returnValue) {
            publish(e, step, null, undefined, returnValue);
            completed++;
            completedCommands.push(step.name);
            index++;

            if (index >= total)
                return finish(null);

            // A command may have switched the editor's document while it was
            // running; stop the remaining steps instead of applying them to the
            // new session.
            var nextStep = steps[index];
            if (!editor || editor.destroyed)
                return stopBefore("editor-destroyed", nextStep);
            if (getEditorSession(editor) !== session || session.destroyed)
                return stopBefore("session-changed", nextStep);
            run();
        }

        function run() {
            if (index >= total)
                return finish(null);

            var step = steps[index];

            if (!editor || editor.destroyed)
                return stopBefore("editor-destroyed", step);
            if (getEditorSession(editor) !== session || session.destroyed)
                return stopBefore("session-changed", step);

            var command = step.name ? self.commands[step.name] : null;
            if (!command) {
                self._signal("commandUnavailable", replayEvent(step, null));
                return stopBefore("missing-command", step);
            }
            if (!self.canExecute(command, editor)) {
                self._signal("commandUnavailable", replayEvent(step, command));
                return stopBefore("unavailable", step);
            }

            var e = replayEvent(step, command);

            var returnValue;
            try {
                returnValue = self._emit("exec", e);
            } catch (error) {
                return stopBefore("threw", step, e, error);
            }

            if (returnValue === false)
                return stopBefore("returned-false", step, e);

            if (returnValue && typeof returnValue.then == "function") {
                returnValue.then(function(value) {
                    if (value === false)
                        return stopBefore("returned-false", step, e);
                    stepCompleted(step, e, value);
                }, function(error) {
                    stopBefore("rejected", step, e, error);
                });
                return;
            }

            // A synchronous command is settled; defer one microtask so the
            // replay loop does not recurse and so session changes made during
            // the command are observed first.
            Promise.resolve().then(function() {
                stepCompleted(step, e, returnValue === undefined ? true : returnValue);
            });
        }

        run();
        return replayPromise;
    }

    /**
     * @param {Editor} editor
     */
    replay(editor) {
        if (this.$inReplay || !this.macro)
            return;

        if (this.recording)
            return this.toggleRecording(editor);

        try {
            this.$inReplay = true;
            this.macro.forEach(function(x) {
                if (typeof x == "string")
                    this.exec(x, editor);
                else
                    this.exec(x[0], editor, x[1]);
            }, this);
        } finally {
            this.$inReplay = false;
        }
    }

    trimMacro(m) {
        return m.map(function(x){
            if (typeof x[0] != "string")
                x[0] = x[0].name;
            if (!x[1])
                x = x[0];
            return x;
        });
    }

}
oop.implement(CommandManager.prototype, EventEmitter);

exports.CommandManager = CommandManager;
