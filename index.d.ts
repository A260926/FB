interface KeySpaceDuplicateInfo {
    key: any;
    side?: 'from' | 'to';
    boundary: HTMLElement | Node | null;
    boundaryKey?: any;
    boundaryLabel?: string | null;
    nodes: Node[];
}

interface MorphDomOptions {
    getNodeKey?: (node: Node) => any;
    /**
     * Optional callback that marks key-space boundaries (for example each
     * independent <form> on a page). Return a truthy value for an element that
     * starts a new key space for its descendants (a string/number is used as
     * the boundary identity in diagnostics; `true` falls back to the node's
     * key). Each boundary owns its own descendant key index, so the same key
     * may be reused inside different boundaries and nodes are only reused
     * within their own logical key space. The boundary element itself is still
     * indexed in its parent space and can be moved by an outer key. When
     * omitted the whole tree shares one key lookup (the historical behavior).
     */
    getKeySpaceBoundary?: (node: Node) => any;
    /**
     * Called for every duplicate key detected inside a single key space during
     * the pre-update indexing pass. If this callback is not provided and a
     * duplicate exists, morphdom throws an error that names the containing
     * boundary before any DOM mutation, so a failed update never leaves a
     * half-updated page.
     */
    onDuplicateKey?: (info: KeySpaceDuplicateInfo) => void;
    onBeforeNodeAdded?: (node: Node) => false | Node;
    onNodeAdded?: (node: Node) => void;
    onBeforeElUpdated?: (fromEl: HTMLElement, toEl: HTMLElement) => boolean | HTMLElement | void;
    onElUpdated?: (el: HTMLElement) => void;
    onBeforeNodeDiscarded?: (node: Node) => boolean;
    onNodeDiscarded?: (node: Node) => void;
    onBeforeElChildrenUpdated?: (fromEl: HTMLElement, toEl: HTMLElement) => boolean;
    skipFromChildren?: (fromEl: HTMLElement, toEl?: HTMLElement) => boolean;
    addChild?: (parent: HTMLElement, child: HTMLElement) => void;
    childrenOnly?: boolean;
}

declare function morphdom(
    fromNode: Node,
    toNode: Node | string,
    options?: MorphDomOptions,
): Node;

export default morphdom;
