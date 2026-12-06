function bindProps(obj, self, target) {
    for (let prop in obj) {
        let val = obj[prop];
        if (val instanceof Function)
            val = val.bind(self);
        else if (prop == "handleDOMEvents")
            val = bindProps(val, self, {});
        target[prop] = val;
    }
    return target;
}
/// Plugins bundle functionality that can be added to an editor.
/// They are part of the [editor state](#state.EditorState) and
/// may influence that state and the view that contains it.
export class Plugin {
    spec;
    /// Create a plugin.
    constructor(
    /// The plugin's [spec object](#state.PluginSpec).
    spec) {
        this.spec = spec;
        if (spec.props)
            bindProps(spec.props, this, this.props);
        this.key = spec.key ? spec.key.key : createKey("plugin");
    }
    /// The [props](#view.EditorProps) exported by this plugin.
    props = {};
    /// @internal
    key;
    /// Extract the plugin's state field from an editor state.
    getState(state) { return state[this.key]; }
}
const keys = Object.create(null);
function createKey(name) {
    if (name in keys)
        return name + "$" + ++keys[name];
    keys[name] = 0;
    return name + "$";
}
/// A key is used to [tag](#state.PluginSpec.key) plugins in a way
/// that makes it possible to find them, given an editor state.
/// Assigning a key does mean only one plugin of that type can be
/// active in a state.
export class PluginKey {
    /// @internal
    key;
    /// Create a plugin key.
    constructor(name = "key") { this.key = createKey(name); }
    /// Get the active plugin with this key, if any, from an editor
    /// state.
    get(state) { return state.config.pluginsByKey[this.key]; }
    /// Get the plugin's state from an editor state.
    getState(state) { return state[this.key]; }
}
