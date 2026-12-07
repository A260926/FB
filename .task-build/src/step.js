"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.StepResult = exports.Step = void 0;
const prosemirror_model_1 = require("prosemirror-model");
const map_1 = require("./map");
const stepsByID = Object.create(null);
/// A step object represents an atomic change. It generally applies
/// only to the document it was created for, since the positions
/// stored in it will only make sense for that document.
///
/// New steps are defined by creating classes that extend `Step`,
/// overriding the `apply`, `invert`, `map`, `getMap` and `fromJSON`
/// methods, and registering your class with a unique
/// JSON-serialization identifier using
/// [`Step.jsonID`](#transform.Step^jsonID).
class Step {
    /// Get the step map that represents the changes made by this step,
    /// and which can be used to transform between positions in the old
    /// and the new document.
    getMap() { return map_1.StepMap.empty; }
    /// Try to merge this step with another one, to be applied directly
    /// after it. Returns the merged step when possible, null if the
    /// steps can't be merged.
    merge(other) { return null; }
    /// Deserialize a step from its JSON representation. Will call
    /// through to the step class' own implementation of this method.
    static fromJSON(schema, json) {
        if (!json || !json.stepType)
            throw new RangeError("Invalid input for Step.fromJSON");
        let type = stepsByID[json.stepType];
        if (!type)
            throw new RangeError(`No step type ${json.stepType} defined`);
        return type.fromJSON(schema, json);
    }
    /// To be able to serialize steps to JSON, each step needs a string
    /// ID to attach to its JSON representation. Use this method to
    /// register an ID for your step classes. Try to pick something
    /// that's unlikely to clash with steps from other modules.
    static jsonID(id, stepClass) {
        if (id in stepsByID)
            throw new RangeError("Duplicate use of step JSON ID " + id);
        stepsByID[id] = stepClass;
        stepClass.prototype.jsonID = id;
        return stepClass;
    }
}
exports.Step = Step;
/// The result of [applying](#transform.Step.apply) a step. Contains either a
/// new document or a failure value.
class StepResult {
    /// @internal
    constructor(
    /// The transformed document, if successful.
    doc, 
    /// The failure message, if unsuccessful.
    failed) {
        this.doc = doc;
        this.failed = failed;
    }
    /// Create a successful step result.
    static ok(doc) { return new StepResult(doc, null); }
    /// Create a failed step result.
    static fail(message) { return new StepResult(null, message); }
    /// Call [`Node.replace`](#model.Node.replace) with the given
    /// arguments. Create a successful result if it succeeds, and a
    /// failed one if it throws a `ReplaceError`.
    static fromReplace(doc, from, to, slice) {
        try {
            return StepResult.ok(doc.replace(from, to, slice));
        }
        catch (e) {
            if (e instanceof prosemirror_model_1.ReplaceError)
                return StepResult.fail(e.message);
            throw e;
        }
    }
}
exports.StepResult = StepResult;
