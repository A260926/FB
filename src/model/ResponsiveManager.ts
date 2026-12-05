import { DockLocation } from "./DockLocation";
import { BorderNode } from "./BorderNode";
import { IJsonRowNode, IJsonTabSetNode, IResponsiveConfig, IResponsiveRuntimeState } from "./IJsonModel";
import { Model } from "./Model";
import { RowNode } from "./RowNode";
import { TabNode } from "./TabNode";
import { TabSetNode } from "./TabSetNode";

/**
 * @internal
 *
 * Drives the optional responsive behavior: below the configured width the tabs of named
 * main-layout tabsets are moved (not recreated) into the existing right border, and above the
 * expand threshold the original row tree, weights and selection are restored from a snapshot.
 *
 * Only the main layout participates: popout/floating sublayouts are never collapsed.
 */
export class ResponsiveManager {
    private model: Model;
    private config?: IResponsiveConfig;
    /** defined while one or more groups are collapsed; undefined when fully expanded */
    private state?: IResponsiveRuntimeState;

    constructor(model: Model) {
        this.model = model;
    }

    /**
     * Validate and store the responsive configuration. Passing undefined disables the feature
     * and restores the default layout behavior. Throws (without changing anything) when the
     * configuration is invalid.
     * @param snapshotRow when restoring a model saved while collapsed, the managed tabsets are
     * not in the live tree yet; this snapshot row is checked in addition to the live tree.
     */
    configure(config?: IResponsiveConfig, snapshotRow?: IJsonRowNode) {
        if (config === undefined) {
            this.config = undefined;
            return;
        }
        this.validate(config, snapshotRow);
        this.config = { ...config, tabsetIds: [...config.tabsetIds] };
    }

    getConfig(): IResponsiveConfig | undefined {
        return this.config;
    }

    isCollapsed(): boolean {
        return this.state !== undefined;
    }

    /** @internal called by Model.fromJson for json saved while groups were collapsed */
    restoreState(state: unknown) {
        if (!this.isResponsiveState(state)) {
            return; // tolerate hand edited / malformed json the same way legacy json is tolerated
        }
        this.state = state;
    }

    /** @internal the bookkeeping that must be saved alongside the model while collapsed */
    getState(): IResponsiveRuntimeState | undefined {
        return this.state;
    }

    /**
     * Evaluate the given main-layout container width against the thresholds. Widths in the
     * hysteresis band (collapseBelow <= width < expandAbove) keep the current state.
     */
    syncWidth(width: number) {
        if (this.config === undefined || !(width > 0)) {
            return; // an unmeasured (zero width) container must not collapse the layout on mount
        }

        if (this.state !== undefined) {
            if (width >= this.config.expandAbove) {
                this.expand();
            }
        } else if (width < this.config.collapseBelow) {
            this.collapse();
        }
    }

    /**
     * Whether the given width would actually change the collapsed state, so the view layer can
     * skip dispatching on every resize in the hysteresis band.
     */
    needsWidthSync(width: number): boolean {
        if (this.config === undefined || !(width > 0)) {
            return false;
        }
        if (this.state !== undefined) {
            return width >= this.config.expandAbove;
        }
        return width < this.config.collapseBelow;
    }

    private validate(config: IResponsiveConfig, snapshotRow?: IJsonRowNode) {
        if (typeof config !== "object" || config === null) {
            throw new Error("FlexLayout responsive config must be an object");
        }
        const { collapseBelow, expandAbove, tabsetIds, borderId } = config;

        if (!Number.isFinite(collapseBelow) || !Number.isFinite(expandAbove)) {
            throw new Error("FlexLayout responsive config: collapseBelow and expandAbove must be finite numbers");
        }
        if (!(collapseBelow > 0) || !(collapseBelow < expandAbove)) {
            throw new Error("FlexLayout responsive config: require 0 < collapseBelow < expandAbove");
        }

        if (!Array.isArray(tabsetIds) || tabsetIds.length === 0) {
            throw new Error("FlexLayout responsive config: tabsetIds must be a non-empty array");
        }
        const seen = new Set<string>();
        for (const id of tabsetIds) {
            if (typeof id !== "string" || id.length === 0) {
                throw new Error("FlexLayout responsive config: tabsetIds entries must be non-empty strings");
            }
            if (seen.has(id)) {
                throw new Error(`FlexLayout responsive config: tabsetIds must be distinct, duplicate id "${id}"`);
            }
            seen.add(id);
        }

        if (borderId !== "border_right") {
            throw new Error(`FlexLayout responsive config: borderId must be "border_right", got "${String(borderId)}"`);
        }
        const border = this.model.getBorderSet().getBorderMap().get(DockLocation.RIGHT);
        if (!(border instanceof BorderNode)) {
            throw new Error("FlexLayout responsive config: the main layout has no right border (border_right) to collapse into");
        }

        for (const id of tabsetIds) {
            const node = this.model.getNodeById(id);
            if (node instanceof TabSetNode) {
                if (node.getLayoutId() !== Model.MAIN_LAYOUT_ID) {
                    throw new Error(`FlexLayout responsive config: tabset "${id}" is not part of the main layout`);
                }
                continue;
            }
            // while collapsed (or when restoring collapsed json) the managed tabsets only
            // exist in the saved snapshot, so check there instead of the live tree
            const snapshot = snapshotRow ?? this.state?.layoutJson;
            if (snapshot !== undefined && this.findTabSetJson(snapshot, id) !== undefined) {
                continue;
            }
            throw new Error(`FlexLayout responsive config: tabset "${id}" does not exist in the main layout`);
        }
    }

    private getBorder(): BorderNode {
        return this.model.getBorderSet().getBorderMap().get(DockLocation.RIGHT)!;
    }

    private collapse() {
        const root = this.model.getRootRow()!;
        const border = this.getBorder();
        const mainLayout = this.model.getMainLayout();

        // snapshot the fully expanded tree first: it carries the nesting, order, weights and
        // tabset attributes needed to restore the original layout without manual editing
        const layoutJson = root.toJson();
        const collapsed: IResponsiveRuntimeState["collapsed"] = [];
        const managedSet = new Set(this.config!.tabsetIds);
        const activeTabset = mainLayout.getActiveTabSet();
        const activeTabsetId = activeTabset && managedSet.has(activeTabset.getId()) ? activeTabset.getId() : undefined;

        for (const tabsetId of this.config!.tabsetIds) {
            const node = this.model.getNodeById(tabsetId);
            // only main-layout tabsets participate, and each group collapses at most once
            if (!(node instanceof TabSetNode) || node.getLayoutId() !== Model.MAIN_LAYOUT_ID) {
                continue;
            }

            if (node.isMaximized()) {
                mainLayout.setMaximizedTabSet(undefined);
            }
            if (mainLayout.getActiveTabSet() === node) {
                mainLayout.setActiveTabSet(undefined);
            }

            const selectedTabId = node.getSelectedNode()?.getId();
            const tabIds = node.getChildren().map((child) => child.getId());

            // move the existing TabNodes in their current order; drop() reparents them, so the
            // tab identity, input state and order are preserved. select=false leaves the border
            // selection alone and never opens a collapsed border.
            for (const tab of [...node.getChildren()] as TabNode[]) {
                border.drop(tab, DockLocation.CENTER, -1, false);
            }

            collapsed.push({ tabsetId, tabIds, selectedTabId });
        }

        // empty collapsed tabsets are removed by tidy; restoration rebuilds them from the snapshot
        this.model.tidy();
        this.model.updateIdMap();
        this.state = { collapsed, layoutJson, activeTabsetId };
    }

    private expand() {
        const state = this.state!;
        const root = this.model.getRootRow()!;
        const border = this.getBorder();

        // 1. detach the managed tabs that are still in the border (closed or dragged-away tabs
        //    are simply absent). Tabs manually added to the border are untouched.
        const survivingByGroup = new Map<string, TabNode[]>();
        for (const group of state.collapsed) {
            const surviving: TabNode[] = [];
            for (const tabId of group.tabIds) {
                const node = this.model.getNodeById(tabId);
                if (node instanceof TabNode && node.getParent() === border) {
                    border.removeChild(node);
                    surviving.push(node);
                }
            }
            survivingByGroup.set(group.tabsetId, surviving);
        }
        if (border.getSelected() >= border.getChildren().length) {
            // keep a closed border closed; otherwise clamp onto a remaining tab
            border.setSelected(border.getChildren().length === 0 ? -1 : border.getChildren().length - 1);
        }

        // 2. record the main-tree tabsets currently in use so content created while collapsed
        //    (e.g. a tab dragged out of the border into a brand new split tabset) is not lost,
        //    then detach the whole main tree: the empty managed shells and the rows tidied away
        //    at collapse time must not block the rebuilt tabsets reclaiming their original ids
        const managedIds = new Set(state.collapsed.map((group) => group.tabsetId));
        const liveTabsets: TabSetNode[] = [];
        const liveById = new Map<string, TabSetNode>();
        root.forEachNode((node) => {
            if (node instanceof TabSetNode && !managedIds.has(node.getId())) {
                liveTabsets.push(node);
                liveById.set(node.getId(), node);
            }
        }, 0);
        root.removeAll();
        this.model.updateIdMap();

        // 3. rebuild the collapsed tabsets with the same ids/attributes and only the surviving
        //    tabs (an all-closed/all-moved group is not restored)
        const rebuilt = new Map<string, { tabset: TabSetNode; surviving: TabNode[]; selectedTabId?: string }>();
        for (const group of state.collapsed) {
            const surviving = survivingByGroup.get(group.tabsetId)!;
            if (surviving.length === 0) {
                continue;
            }
            const snapshot = this.findTabSetJson(state.layoutJson, group.tabsetId);
            if (snapshot === undefined) {
                continue;
            }
            const tabset = new TabSetNode(this.model, snapshot);
            for (const tab of surviving) {
                tabset.addChild(tab);
            }
            rebuilt.set(group.tabsetId, { tabset, surviving, selectedTabId: group.selectedTabId });
        }

        // 4. rebuild the snapshot tree inside the existing root row (its id stays registered,
        //    so it cannot be rebuilt), reusing live non-managed tabsets (which keep any manual
        //    edits such as renames or tabs dragged into them) and the rebuilt managed tabsets
        const incorporated = new Set<TabSetNode>();
        this.buildChildren(state.layoutJson, root, rebuilt, incorporated, liveById);

        // 5. tabsets created during the collapse that have no snapshot position stay in the
        //    main tree (the dragged-out tabs they host must remain where the user put them)
        for (const tabset of liveTabsets) {
            if (!incorporated.has(tabset)) {
                root.addChild(tabset);
                incorporated.add(tabset);
            }
        }

        this.model.tidy();

        // 6. restore selection: the tab selected at collapse, else the first remaining tab
        for (const [, entry] of rebuilt) {
            let index = entry.selectedTabId ? entry.surviving.findIndex((tab) => tab.getId() === entry.selectedTabId) : -1;
            if (index === -1) {
                index = 0;
            }
            entry.tabset.setSelected(index);
        }
        // restore the active tabset when it was a managed group that still exists; an active
        // non-managed tabset (or one dragged away by the user) is left untouched
        if (state.activeTabsetId && rebuilt.has(state.activeTabsetId)) {
            this.model.getMainLayout().setActiveTabSet(rebuilt.get(state.activeTabsetId)!.tabset);
        }

        this.model.updateIdMap();
        this.state = undefined;
    }

    private findTabSetJson(row: IJsonRowNode, tabsetId: string): IJsonTabSetNode | undefined {
        for (const child of row.children ?? []) {
            if (child.type === "row") {
                const found = this.findTabSetJson(child, tabsetId);
                if (found !== undefined) {
                    return found;
                }
            } else if (child.id === tabsetId) {
                return child as IJsonTabSetNode;
            }
        }
        return undefined;
    }

    /**
     * Populate an existing row from its snapshot. Managed tabsets are replaced by the rebuilt
     * instances; non-managed tabsets are the live nodes (looked up in liveById) so manual
     * edits are kept. Empty branches (fully closed groups, manually deleted tabsets) prune
     * themselves away and are not attached to their parent row.
     */
    private buildChildren(snapshot: IJsonRowNode, target: RowNode, rebuilt: Map<string, { tabset: TabSetNode }>, incorporated: Set<TabSetNode>, liveById: Map<string, TabSetNode>) {
        for (const snapChild of snapshot.children ?? []) {
            if (snapChild.type === "row") {
                const sub = new RowNode(this.model, snapChild);
                this.buildChildren(snapChild, sub, rebuilt, incorporated, liveById);
                if (sub.getChildren().length > 0) {
                    target.addChild(sub);
                }
                continue;
            }

            const id = snapChild.id;
            if (id !== undefined && rebuilt.has(id)) {
                const entry = rebuilt.get(id)!;
                target.addChild(entry.tabset);
                incorporated.add(entry.tabset);
                continue;
            }

            const live = id !== undefined ? liveById.get(id) : undefined;
            if (live instanceof TabSetNode) {
                target.addChild(live);
                incorporated.add(live);
            }
        }
    }

    private isResponsiveState(value: unknown): value is IResponsiveRuntimeState {
        if (typeof value !== "object" || value === null) {
            return false;
        }
        const candidate = value as IResponsiveRuntimeState;
        return Array.isArray(candidate.collapsed) && typeof candidate.layoutJson === "object" && candidate.layoutJson !== null;
    }
}
