import OrderedMap from "orderedmap";
import { Node, TextNode } from "./node";
import { Fragment } from "./fragment";
import { Mark } from "./mark";
import { ContentMatch } from "./content";
// For node types where all attrs have a default value (or which don't
// have any attributes), build up a single reusable default attribute
// object, and use it for all nodes that don't specify specific
// attributes.
function defaultAttrs(attrs) {
    let defaults = Object.create(null);
    for (let attrName in attrs) {
        let attr = attrs[attrName];
        if (!attr.hasDefault)
            return null;
        defaults[attrName] = attr.default;
    }
    return defaults;
}
function computeAttrs(attrs, value) {
    let built = Object.create(null);
    for (let name in attrs) {
        let given = value && value[name];
        if (given === undefined) {
            let attr = attrs[name];
            if (attr.hasDefault)
                given = attr.default;
            else
                throw new RangeError("No value supplied for attribute " + name);
        }
        built[name] = given;
    }
    return built;
}
export function checkAttrs(attrs, values, type, name) {
    for (let name in values)
        if (!(name in attrs))
            throw new RangeError(`Unsupported attribute ${name} for ${type} of type ${name}`);
    for (let name in attrs) {
        let attr = attrs[name];
        if (attr.validate)
            attr.validate(values[name]);
    }
}
function initAttrs(typeName, attrs) {
    let result = Object.create(null);
    if (attrs)
        for (let name in attrs)
            result[name] = new Attribute(typeName, name, attrs[name]);
    return result;
}
/// Node types are objects allocated once per `Schema` and used to
/// [tag](#model.Node.type) `Node` instances. They contain information
/// about the node type, such as its name and what kind of node it
/// represents.
export class NodeType {
    name;
    schema;
    spec;
    /// @internal
    groups;
    /// @internal
    attrs;
    /// @internal
    defaultAttrs;
    /// @internal
    constructor(
    /// The name the node type has in this schema.
    name, 
    /// A link back to the `Schema` the node type belongs to.
    schema, 
    /// The spec that this type is based on
    spec) {
        this.name = name;
        this.schema = schema;
        this.spec = spec;
        this.groups = spec.group ? spec.group.split(" ") : [];
        this.attrs = initAttrs(name, spec.attrs);
        this.defaultAttrs = defaultAttrs(this.attrs);
        this.contentMatch = null;
        this.inlineContent = null;
        this.isBlock = !(spec.inline || name == "text");
        this.isText = name == "text";
    }
    /// True if this is a block type
    isBlock;
    /// True if this is the text node type.
    isText;
    /// True if this is an inline type.
    get isInline() { return !this.isBlock; }
    /// True if this is a textblock type, a block that contains inline
    /// content.
    get isTextblock() { return this.isBlock && this.inlineContent; }
    /// True for node types that allow no content.
    get isLeaf() { return this.contentMatch == ContentMatch.empty; }
    /// True when this node is an atom, i.e. when it does not have
    /// directly editable content.
    get isAtom() { return this.isLeaf || !!this.spec.atom; }
    /// Return true when this node type is part of the given
    /// [group](#model.NodeSpec.group).
    isInGroup(group) {
        return this.groups.indexOf(group) > -1;
    }
    /// The set of marks allowed in this node. `null` means all marks
    /// are allowed.
    markSet = null;
    /// The node type's [whitespace](#model.NodeSpec.whitespace) option.
    get whitespace() {
        return this.spec.whitespace || (this.spec.code ? "pre" : "normal");
    }
    /// Tells you whether this node type has any required attributes.
    hasRequiredAttrs() {
        for (let n in this.attrs)
            if (this.attrs[n].isRequired)
                return true;
        return false;
    }
    /// Indicates whether this node allows some of the same content as
    /// the given node type.
    compatibleContent(other) {
        return this == other || this.contentMatch.compatible(other.contentMatch);
    }
    /// @internal
    computeAttrs(attrs) {
        if (!attrs && this.defaultAttrs)
            return this.defaultAttrs;
        else
            return computeAttrs(this.attrs, attrs);
    }
    /// Create a `Node` of this type. The given attributes are
    /// checked and defaulted (you can pass `null` to use the type's
    /// defaults entirely, if no required attributes exist). `content`
    /// may be a `Fragment`, a node, an array of nodes, or
    /// `null`. Similarly `marks` may be `null` to default to the empty
    /// set of marks.
    create(attrs = null, content, marks) {
        if (this.isText)
            throw new Error("NodeType.create can't construct text nodes");
        return new Node(this, this.computeAttrs(attrs), Fragment.from(content), Mark.setFrom(marks));
    }
    /// Like [`create`](#model.NodeType.create), but check the given content
    /// against the node type's content restrictions, and throw an error
    /// if it doesn't match.
    createChecked(attrs = null, content, marks) {
        content = Fragment.from(content);
        this.checkContent(content);
        return new Node(this, this.computeAttrs(attrs), content, Mark.setFrom(marks));
    }
    /// Like [`create`](#model.NodeType.create), but see if it is
    /// necessary to add nodes to the start or end of the given fragment
    /// to make it fit the node. If no fitting wrapping can be found,
    /// return null. Note that, due to the fact that required nodes can
    /// always be created, this will always succeed if you pass null or
    /// `Fragment.empty` as content.
    createAndFill(attrs = null, content, marks) {
        attrs = this.computeAttrs(attrs);
        content = Fragment.from(content);
        if (content.size) {
            let before = this.contentMatch.fillBefore(content);
            if (!before)
                return null;
            content = before.append(content);
        }
        let matched = this.contentMatch.matchFragment(content);
        let after = matched && matched.fillBefore(Fragment.empty, true);
        if (!after)
            return null;
        return new Node(this, attrs, content.append(after), Mark.setFrom(marks));
    }
    /// Returns true if the given fragment is valid content for this node
    /// type.
    validContent(content) {
        let result = this.contentMatch.matchFragment(content);
        if (!result || !result.validEnd)
            return false;
        for (let i = 0; i < content.childCount; i++)
            if (!this.allowsMarks(content.child(i).marks))
                return false;
        return true;
    }
    /// Throws a RangeError if the given fragment is not valid content for this
    /// node type.
    /// @internal
    checkContent(content) {
        if (!this.validContent(content))
            throw new RangeError(`Invalid content for node ${this.name}: ${content.toString().slice(0, 50)}`);
    }
    /// @internal
    checkAttrs(attrs) {
        checkAttrs(this.attrs, attrs, "node", this.name);
    }
    /// Check whether the given mark type is allowed in this node.
    allowsMarkType(markType) {
        return this.markSet == null || this.markSet.indexOf(markType) > -1;
    }
    /// Test whether the given set of marks are allowed in this node.
    allowsMarks(marks) {
        if (this.markSet == null)
            return true;
        for (let i = 0; i < marks.length; i++)
            if (!this.allowsMarkType(marks[i].type))
                return false;
        return true;
    }
    /// Removes the marks that are not allowed in this node from the given set.
    allowedMarks(marks) {
        if (this.markSet == null)
            return marks;
        let copy;
        for (let i = 0; i < marks.length; i++) {
            if (!this.allowsMarkType(marks[i].type)) {
                if (!copy)
                    copy = marks.slice(0, i);
            }
            else if (copy) {
                copy.push(marks[i]);
            }
        }
        return !copy ? marks : copy.length ? copy : Mark.none;
    }
    /// @internal
    static compile(nodes, schema) {
        let result = Object.create(null);
        nodes.forEach((name, spec) => result[name] = new NodeType(name, schema, spec));
        let topType = schema.spec.topNode || "doc";
        if (!result[topType])
            throw new RangeError("Schema is missing its top node type ('" + topType + "')");
        if (!result.text)
            throw new RangeError("Every schema needs a 'text' type");
        for (let _ in result.text.attrs)
            throw new RangeError("The text node type should not have attributes");
        return result;
    }
}
function validateType(typeName, attrName, type) {
    let types = type.split("|");
    return (value) => {
        let name = value === null ? "null" : typeof value;
        if (types.indexOf(name) < 0)
            throw new RangeError(`Expected value of type ${types} for attribute ${attrName} on type ${typeName}, got ${name}`);
    };
}
// Attribute descriptors
class Attribute {
    hasDefault;
    default;
    validate;
    constructor(typeName, attrName, options) {
        this.hasDefault = Object.prototype.hasOwnProperty.call(options, "default");
        this.default = options.default;
        this.validate = typeof options.validate == "string" ? validateType(typeName, attrName, options.validate) : options.validate;
    }
    get isRequired() {
        return !this.hasDefault;
    }
}
// Marks
/// Like nodes, marks (which are associated with nodes to signify
/// things like emphasis or being part of a link) are
/// [tagged](#model.Mark.type) with type objects, which are
/// instantiated once per `Schema`.
export class MarkType {
    name;
    rank;
    schema;
    spec;
    /// @internal
    attrs;
    /// @internal
    instance;
    /// @internal
    constructor(
    /// The name of the mark type.
    name, 
    /// @internal
    rank, 
    /// The schema that this mark type instance is part of.
    schema, 
    /// The spec on which the type is based.
    spec) {
        this.name = name;
        this.rank = rank;
        this.schema = schema;
        this.spec = spec;
        this.attrs = initAttrs(name, spec.attrs);
        this.excluded = null;
        let defaults = defaultAttrs(this.attrs);
        this.instance = defaults ? new Mark(this, defaults) : null;
    }
    /// Create a mark of this type. `attrs` may be `null` or an object
    /// containing only some of the mark's attributes. The others, if
    /// they have defaults, will be added.
    create(attrs = null) {
        if (!attrs && this.instance)
            return this.instance;
        return new Mark(this, computeAttrs(this.attrs, attrs));
    }
    /// @internal
    static compile(marks, schema) {
        let result = Object.create(null), rank = 0;
        marks.forEach((name, spec) => result[name] = new MarkType(name, rank++, schema, spec));
        return result;
    }
    /// When there is a mark of this type in the given set, a new set
    /// without it is returned. Otherwise, the input set is returned.
    removeFromSet(set) {
        for (var i = 0; i < set.length; i++)
            if (set[i].type == this) {
                set = set.slice(0, i).concat(set.slice(i + 1));
                i--;
            }
        return set;
    }
    /// Tests whether there is a mark of this type in the given set.
    isInSet(set) {
        for (let i = 0; i < set.length; i++)
            if (set[i].type == this)
                return set[i];
    }
    /// @internal
    checkAttrs(attrs) {
        checkAttrs(this.attrs, attrs, "mark", this.name);
    }
    /// Queries whether a given mark type is
    /// [excluded](#model.MarkSpec.excludes) by this one.
    excludes(other) {
        return this.excluded.indexOf(other) > -1;
    }
}
/// A document schema. Holds [node](#model.NodeType) and [mark
/// type](#model.MarkType) objects for the nodes and marks that may
/// occur in conforming documents, and provides functionality for
/// creating and deserializing such documents.
///
/// When given, the type parameters provide the names of the nodes and
/// marks in this schema.
export class Schema {
    /// The [spec](#model.SchemaSpec) on which the schema is based,
    /// with the added guarantee that its `nodes` and `marks`
    /// properties are
    /// [`OrderedMap`](https://code.haverbeke.berlin/marijn/orderedmap) instances
    /// (not raw objects).
    spec;
    /// An object mapping the schema's node names to node type objects.
    nodes;
    /// A map from mark names to mark type objects.
    marks;
    /// The [linebreak
    /// replacement](#model.NodeSpec.linebreakReplacement) node defined
    /// in this schema, if any.
    linebreakReplacement = null;
    /// Construct a schema from a schema [specification](#model.SchemaSpec).
    constructor(spec) {
        let instanceSpec = this.spec = {};
        for (let prop in spec)
            instanceSpec[prop] = spec[prop];
        instanceSpec.nodes = OrderedMap.from(spec.nodes),
            instanceSpec.marks = OrderedMap.from(spec.marks || {}),
            this.nodes = NodeType.compile(this.spec.nodes, this);
        this.marks = MarkType.compile(this.spec.marks, this);
        let contentExprCache = Object.create(null);
        for (let prop in this.nodes) {
            if (prop in this.marks)
                throw new RangeError(prop + " can not be both a node and a mark");
            let type = this.nodes[prop], contentExpr = type.spec.content || "", markExpr = type.spec.marks;
            type.contentMatch = contentExprCache[contentExpr] ||
                (contentExprCache[contentExpr] = ContentMatch.parse(contentExpr, this.nodes));
            type.inlineContent = type.contentMatch.inlineContent;
            if (type.spec.linebreakReplacement) {
                if (this.linebreakReplacement)
                    throw new RangeError("Multiple linebreak nodes defined");
                if (!type.isInline || !type.isLeaf)
                    throw new RangeError("Linebreak replacement nodes must be inline leaf nodes");
                this.linebreakReplacement = type;
            }
            type.markSet = markExpr == "_" ? null :
                markExpr ? gatherMarks(this, markExpr.split(" ")) :
                    markExpr == "" || !type.inlineContent ? [] : null;
        }
        for (let prop in this.marks) {
            let type = this.marks[prop], excl = type.spec.excludes;
            type.excluded = excl == null ? [type] : excl == "" ? [] : gatherMarks(this, excl.split(" "));
        }
        this.nodeFromJSON = json => Node.fromJSON(this, json);
        this.markFromJSON = json => Mark.fromJSON(this, json);
        this.topNodeType = this.nodes[this.spec.topNode || "doc"];
        this.cached.wrappings = Object.create(null);
    }
    /// The type of the [default top node](#model.SchemaSpec.topNode)
    /// for this schema.
    topNodeType;
    /// An object for storing whatever values modules may want to
    /// compute and cache per schema. (If you want to store something
    /// in it, try to use property names unlikely to clash.)
    cached = Object.create(null);
    /// Create a node in this schema. The `type` may be a string or a
    /// `NodeType` instance. Attributes will be extended with defaults,
    /// `content` may be a `Fragment`, `null`, a `Node`, or an array of
    /// nodes.
    node(type, attrs = null, content, marks) {
        if (typeof type == "string")
            type = this.nodeType(type);
        else if (!(type instanceof NodeType))
            throw new RangeError("Invalid node type: " + type);
        else if (type.schema != this)
            throw new RangeError("Node type from different schema used (" + type.name + ")");
        return type.createChecked(attrs, content, marks);
    }
    /// Create a text node in the schema. Empty text nodes are not
    /// allowed.
    text(text, marks) {
        let type = this.nodes.text;
        return new TextNode(type, type.defaultAttrs, text, Mark.setFrom(marks));
    }
    /// Create a mark with the given type and attributes.
    mark(type, attrs) {
        if (typeof type == "string")
            type = this.marks[type];
        return type.create(attrs);
    }
    /// Deserialize a node from its JSON representation. This method is
    /// bound.
    nodeFromJSON;
    /// Deserialize a mark from its JSON representation. This method is
    /// bound.
    markFromJSON;
    /// @internal
    nodeType(name) {
        let found = this.nodes[name];
        if (!found)
            throw new RangeError("Unknown node type: " + name);
        return found;
    }
}
function gatherMarks(schema, marks) {
    let found = [];
    for (let i = 0; i < marks.length; i++) {
        let name = marks[i], mark = schema.marks[name], ok = mark;
        if (mark) {
            found.push(mark);
        }
        else {
            for (let prop in schema.marks) {
                let mark = schema.marks[prop];
                if (name == "_" || (mark.spec.group && mark.spec.group.split(" ").indexOf(name) > -1))
                    found.push(ok = mark);
            }
        }
        if (!ok)
            throw new SyntaxError("Unknown mark type: '" + marks[i] + "'");
    }
    return found;
}
