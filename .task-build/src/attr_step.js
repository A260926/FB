"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.DocAttrStep = exports.AttrStep = void 0;
const prosemirror_model_1 = require("prosemirror-model");
const step_1 = require("./step");
const map_1 = require("./map");
/// Update an attribute in a specific node.
class AttrStep extends step_1.Step {
    /// Construct an attribute step.
    constructor(
    /// The position of the target node.
    pos, 
    /// The attribute to set.
    attr, 
    // The attribute's new value.
    value) {
        super();
        this.pos = pos;
        this.attr = attr;
        this.value = value;
    }
    apply(doc) {
        let node = doc.nodeAt(this.pos);
        if (!node)
            return step_1.StepResult.fail("No node at attribute step's position");
        let attrs = Object.create(null);
        for (let name in node.attrs)
            attrs[name] = node.attrs[name];
        attrs[this.attr] = this.value;
        let updated = node.type.create(attrs, null, node.marks);
        return step_1.StepResult.fromReplace(doc, this.pos, this.pos + 1, new prosemirror_model_1.Slice(prosemirror_model_1.Fragment.from(updated), 0, node.isLeaf ? 0 : 1));
    }
    getMap() {
        return map_1.StepMap.empty;
    }
    invert(doc) {
        return new AttrStep(this.pos, this.attr, doc.nodeAt(this.pos).attrs[this.attr]);
    }
    map(mapping) {
        let pos = mapping.mapResult(this.pos, 1);
        return pos.deletedAfter ? null : new AttrStep(pos.pos, this.attr, this.value);
    }
    toJSON() {
        return { stepType: "attr", pos: this.pos, attr: this.attr, value: this.value };
    }
    static fromJSON(schema, json) {
        if (typeof json.pos != "number" || typeof json.attr != "string")
            throw new RangeError("Invalid input for AttrStep.fromJSON");
        return new AttrStep(json.pos, json.attr, json.value);
    }
}
exports.AttrStep = AttrStep;
step_1.Step.jsonID("attr", AttrStep);
/// Update an attribute in the doc node.
class DocAttrStep extends step_1.Step {
    /// Construct an attribute step.
    constructor(
    /// The attribute to set.
    attr, 
    // The attribute's new value.
    value) {
        super();
        this.attr = attr;
        this.value = value;
    }
    apply(doc) {
        let attrs = Object.create(null);
        for (let name in doc.attrs)
            attrs[name] = doc.attrs[name];
        attrs[this.attr] = this.value;
        let updated = doc.type.create(attrs, doc.content, doc.marks);
        return step_1.StepResult.ok(updated);
    }
    getMap() {
        return map_1.StepMap.empty;
    }
    invert(doc) {
        return new DocAttrStep(this.attr, doc.attrs[this.attr]);
    }
    map(mapping) {
        return this;
    }
    toJSON() {
        return { stepType: "docAttr", attr: this.attr, value: this.value };
    }
    static fromJSON(schema, json) {
        if (typeof json.attr != "string")
            throw new RangeError("Invalid input for DocAttrStep.fromJSON");
        return new DocAttrStep(json.attr, json.value);
    }
}
exports.DocAttrStep = DocAttrStep;
step_1.Step.jsonID("docAttr", DocAttrStep);
