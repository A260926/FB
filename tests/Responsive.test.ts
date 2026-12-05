import { Actions, BorderNode, DockLocation, IJsonModel, Model, TabNode, TabSetNode } from "../src";

const config = { collapseBelow: 800, expandAbove: 900, tabsetIds: ["outline", "tools"], borderId: "border_right" };

/** nested layout: a vertical split row containing outline and tools sits beside the body tabset */
function nestedJson(): IJsonModel {
    return {
        global: {},
        borders: [
            {
                type: "border",
                location: "right",
                show: true,
                selected: -1,
                children: [{ type: "tab", id: "r1", name: "Right1", component: "testing" }],
            },
        ],
        layout: {
            type: "row",
            weight: 100,
            children: [
                {
                    type: "row",
                    weight: 40,
                    children: [
                        {
                            type: "tabset",
                            id: "outline",
                            weight: 30,
                            children: [
                                { type: "tab", id: "o1", name: "Outline1", component: "testing" },
                                { type: "tab", id: "o2", name: "Outline2", component: "testing" },
                            ],
                        },
                        {
                            type: "tabset",
                            id: "tools",
                            weight: 70,
                            selected: 1,
                            children: [
                                { type: "tab", id: "t1", name: "Tools1", component: "testing" },
                                { type: "tab", id: "t2", name: "Tools2", component: "testing" },
                            ],
                        },
                    ],
                },
                {
                    type: "tabset",
                    id: "body",
                    weight: 60,
                    children: [{ type: "tab", id: "b1", name: "Body", component: "testing" }],
                },
            ],
        },
    };
}

const rightBorder = (model: Model) => model.getBorderSet().getBorderMap().get(DockLocation.RIGHT)!;
const borderTabNames = (model: Model) =>
    rightBorder(model)
        .getChildren()
        .map((t) => (t as TabNode).getName());
const mainTabsetIds = (model: Model) => {
    const ids: string[] = [];
    model.getRootRow()!.forEachNode((node) => {
        if (node instanceof TabSetNode) {
            ids.push(node.getId());
        }
    }, 0);
    return ids;
};
const findTabset = (model: Model, id: string) => model.getNodeById(id) as TabSetNode;
const tabNames = (tabset: TabSetNode) => tabset.getChildren().map((t) => (t as TabNode).getName());

describe("responsive", () => {
    describe("configuration validation", () => {
        it("accepts a valid config", () => {
            const model = Model.fromJson(nestedJson());
            expect(() => model.configureResponsive(config)).not.toThrow();
        });

        it.each([
            ["zero collapseBelow", { ...config, collapseBelow: 0 }],
            ["negative collapseBelow", { ...config, collapseBelow: -10 }],
            ["NaN threshold", { ...config, expandAbove: Number.NaN }],
            ["infinity threshold", { ...config, collapseBelow: Number.POSITIVE_INFINITY }],
            ["equal thresholds", { ...config, collapseBelow: 900, expandAbove: 900 }],
            ["reversed thresholds", { ...config, collapseBelow: 900, expandAbove: 800 }],
            ["duplicate tabset ids", { ...config, tabsetIds: ["outline", "outline"] }],
            ["unknown tabset", { ...config, tabsetIds: ["outline", "missing"] }],
            ["wrong border id", { ...config, borderId: "border_left" }],
        ])("rejects %s", (_name, badConfig) => {
            const model = Model.fromJson(nestedJson());
            const before = JSON.stringify(model.toJson());
            expect(() => model.configureResponsive(badConfig as any)).toThrow();
            // the layout is unchanged after a rejected configuration
            expect(JSON.stringify(model.toJson())).toEqual(before);
        });

        it("rejects a tabset that lives in a sublayout", () => {
            const json = nestedJson();
            json.subLayouts = {
                pop1: {
                    type: "window",
                    rect: { x: 0, y: 0, width: 200, height: 200 },
                    layout: {
                        type: "row",
                        children: [{ type: "tabset", id: "popout-ts", children: [{ type: "tab", name: "P", component: "testing" }] }],
                    },
                },
            };
            const model = Model.fromJson(json);
            expect(() => model.configureResponsive({ ...config, tabsetIds: ["popout-ts"] })).toThrow(/main layout/);
        });

        it("rejects configs when the main layout has no right border", () => {
            const json = nestedJson();
            json.borders = [];
            const model = Model.fromJson(json);
            expect(() => model.configureResponsive(config)).toThrow(/right border/);
        });

        it("is inert when not configured", () => {
            const model = Model.fromJson(nestedJson());
            model.doAction(Actions.syncResponsiveWidth(10));
            expect(model.getResponsiveManager().isCollapsed()).toBe(false);
            expect(mainTabsetIds(model)).toEqual(["outline", "tools", "body"]);
        });
    });

    describe("collapse and expand", () => {
        it("moves the tabs into the right border in config order, keeping original border tabs first and the border closed", () => {
            const model = Model.fromJson(nestedJson());
            model.configureResponsive(config);

            model.doAction(Actions.syncResponsiveWidth(1000));
            expect(model.getResponsiveManager().isCollapsed()).toBe(false);

            model.doAction(Actions.syncResponsiveWidth(790));
            expect(model.getResponsiveManager().isCollapsed()).toBe(true);
            // original border tab first, then outline tabs, then tools tabs (config order)
            expect(borderTabNames(model)).toEqual(["Right1", "Outline1", "Outline2", "Tools1", "Tools2"]);
            // a collapsed border is not auto-opened
            expect(rightBorder(model).getSelected()).toBe(-1);
            // the managed tabsets are gone from the main tree; the body remains
            expect(mainTabsetIds(model)).toEqual(["body"]);
        });

        it("keeps an already open border open while moving tabs into it", () => {
            const json = nestedJson();
            json.borders![0].selected = 0; // the right border starts open on its own tab
            const model = Model.fromJson(json);
            model.configureResponsive(config);

            model.doAction(Actions.syncResponsiveWidth(790));
            // the border was open and stays open on its original tab
            expect(rightBorder(model).getSelectedNode()!.getName()).toBe("Right1");

            model.doAction(Actions.syncResponsiveWidth(950));
            // expanding leaves the original border tab selected (the border stays as the user had it)
            expect(rightBorder(model).getSelectedNode()!.getName()).toBe("Right1");
            expect(borderTabNames(model)).toEqual(["Right1"]);
        });

        it("keeps the collapsed state through the hysteresis band and restores the original layout above expandAbove", () => {
            const model = Model.fromJson(nestedJson());
            const original = JSON.stringify(model.toJson().layout);
            model.configureResponsive(config);

            model.doAction(Actions.syncResponsiveWidth(1000));
            model.doAction(Actions.syncResponsiveWidth(790));
            model.doAction(Actions.syncResponsiveWidth(850)); // inside the band: no change
            expect(model.getResponsiveManager().isCollapsed()).toBe(true);

            model.doAction(Actions.syncResponsiveWidth(900));
            expect(model.getResponsiveManager().isCollapsed()).toBe(false);
            // no manual edits: the original tree (nesting, order, weights, selection) is restored
            expect(JSON.stringify(model.toJson().layout)).toEqual(original);
            expect((findTabset(model, "tools").getSelectedNode() as TabNode).getName()).toBe("Tools2");
        });

        it("preserves TabNode identity when collapsing and expanding", () => {
            const model = Model.fromJson(nestedJson());
            const outline1 = model.getNodeById("o1");
            model.configureResponsive(config);

            model.doAction(Actions.syncResponsiveWidth(700));
            expect(model.getNodeById("o1")).toBe(outline1);
            expect((model.getNodeById("o1") as TabNode).getParent()).toBeInstanceOf(BorderNode);

            model.doAction(Actions.syncResponsiveWidth(950));
            expect(model.getNodeById("o1")).toBe(outline1);
            expect((model.getNodeById("o1") as TabNode).getParent()).toBe(findTabset(model, "outline"));
        });
    });

    describe("edits while collapsed", () => {
        it("does not restore a closed tab and selects the first remaining tab of the group", () => {
            const model = Model.fromJson(nestedJson());
            model.configureResponsive(config);
            model.doAction(Actions.syncResponsiveWidth(700));

            model.doAction(Actions.deleteTab("o1"));
            model.doAction(Actions.syncResponsiveWidth(950));

            const outline = findTabset(model, "outline");
            expect(tabNames(outline)).toEqual(["Outline2"]);
            expect(outline.getSelectedNode()!.getId()).toBe("o2");
            expect(model.getNodeById("o1")).toBeUndefined();
        });

        it("skips a group whose tabs were all closed but restores the other groups in relative position", () => {
            const model = Model.fromJson(nestedJson());
            model.configureResponsive(config);
            model.doAction(Actions.syncResponsiveWidth(700));

            for (const id of ["o1", "o2", "t1", "t2"]) {
                model.doAction(Actions.deleteTab(id));
            }
            model.doAction(Actions.syncResponsiveWidth(950));

            expect(model.getNodeById("outline")).toBeUndefined();
            expect(model.getNodeById("tools")).toBeUndefined();
            expect(findTabset(model, "body")).toBeDefined();
            expect(borderTabNames(model)).toEqual(["Right1"]);
        });

        it("keeps a tab dragged out of the border in its new location without duplicating it", () => {
            const model = Model.fromJson(nestedJson());
            model.configureResponsive(config);
            model.doAction(Actions.syncResponsiveWidth(700));

            // drag Tools1 from the right border into the body tabset
            model.doAction(Actions.moveNode("t1", "body", DockLocation.CENTER, -1));
            expect(borderTabNames(model)).toEqual(["Right1", "Outline1", "Outline2", "Tools2"]);

            model.doAction(Actions.syncResponsiveWidth(950));

            expect(tabNames(findTabset(model, "body"))).toEqual(["Body", "Tools1"]);
            expect(tabNames(findTabset(model, "tools"))).toEqual(["Tools2"]);
            // exactly one Tools1 node in the whole model
            let count = 0;
            model.visitNodes((node) => {
                if (node instanceof TabNode && node.getId() === "t1") {
                    count++;
                }
            });
            expect(count).toBe(1);
        });

        it("leaves tabs manually added to the border out of automatic restore management", () => {
            const model = Model.fromJson(nestedJson());
            model.configureResponsive(config);
            model.doAction(Actions.syncResponsiveWidth(700));

            model.doAction(Actions.addTab({ type: "tab", id: "manual", name: "Manual", component: "testing" }, "border_right", DockLocation.CENTER, -1));
            expect(borderTabNames(model)).toContain("Manual");

            model.doAction(Actions.syncResponsiveWidth(950));
            expect(borderTabNames(model)).toEqual(["Right1", "Manual"]);
            expect(model.getNodeById("manual")).toBeDefined();
        });

        it("keeps unrelated edits such as renaming a body tab", () => {
            const model = Model.fromJson(nestedJson());
            model.configureResponsive(config);
            model.doAction(Actions.syncResponsiveWidth(700));

            model.doAction(Actions.renameTab("b1", "Body Renamed"));
            model.doAction(Actions.syncResponsiveWidth(950));

            expect((model.getNodeById("b1") as TabNode).getName()).toBe("Body Renamed");
        });

        it("keeps a tab dragged into a brand new split tabset at its new position", () => {
            const model = Model.fromJson(nestedJson());
            model.configureResponsive(config);
            model.doAction(Actions.syncResponsiveWidth(700));

            // splitting the body creates a fresh tabset that has no position in the snapshot
            model.doAction(Actions.moveNode("t1", "body", DockLocation.RIGHT, -1));
            const newTabsetId = (model.getNodeById("t1") as TabNode).getParent()!.getId();
            expect(newTabsetId).not.toBe("tools");

            model.doAction(Actions.syncResponsiveWidth(950));

            // the dragged tab stays in the tabset created while collapsed, still a single node
            expect(tabNames(model.getNodeById(newTabsetId) as TabSetNode)).toEqual(["Tools1"]);
            expect(tabNames(findTabset(model, "tools"))).toEqual(["Tools2"]);
        });

        it("can collapse, expand and collapse again without duplicating tabs or losing state", () => {
            const model = Model.fromJson(nestedJson());
            model.configureResponsive(config);

            model.doAction(Actions.syncResponsiveWidth(700));
            expect(borderTabNames(model)).toEqual(["Right1", "Outline1", "Outline2", "Tools1", "Tools2"]);
            model.doAction(Actions.syncResponsiveWidth(950));
            expect(mainTabsetIds(model)).toEqual(["outline", "tools", "body"]);

            model.doAction(Actions.syncResponsiveWidth(700));
            expect(borderTabNames(model)).toEqual(["Right1", "Outline1", "Outline2", "Tools1", "Tools2"]);
            model.doAction(Actions.syncResponsiveWidth(950));

            // back to the original layout, with the original weights and selection
            expect(mainTabsetIds(model)).toEqual(["outline", "tools", "body"]);
            expect(findTabset(model, "outline").getWeight()).toBe(30);
            expect(findTabset(model, "tools").getWeight()).toBe(70);
            expect((findTabset(model, "tools").getSelectedNode() as TabNode).getId()).toBe("t2");
        });

        it("replaces the thresholds without restructuring while collapsed, and an invalid replacement leaves the layout untouched", () => {
            const model = Model.fromJson(nestedJson());
            model.configureResponsive(config);
            model.doAction(Actions.syncResponsiveWidth(700));
            const collapsedTree = JSON.stringify(model.toJson().layout);

            // a valid reconfiguration only changes the thresholds: the collapsed tree is untouched
            model.configureResponsive({ ...config, collapseBelow: 400, expandAbove: 500 });
            expect(JSON.stringify(model.toJson().layout)).toEqual(collapsedTree);
            // 600px is between the old thresholds but above the new expandAbove, so it now expands
            model.doAction(Actions.syncResponsiveWidth(600));
            expect(model.getResponsiveManager().isCollapsed()).toBe(false);

            model.doAction(Actions.syncResponsiveWidth(300));
            expect(() => model.configureResponsive({ ...config, expandAbove: 100 })).toThrow();
            // the rejected config changed neither the thresholds nor the collapsed tree
            expect(model.getResponsiveManager().isCollapsed()).toBe(true);
            expect(JSON.stringify(model.toJson().layout)).toEqual(collapsedTree);
        });

        it("never collapses tabsets that have been popped out into a sublayout", () => {
            const model = Model.fromJson(nestedJson());
            model.configureResponsive(config);

            // pop the whole tools tabset out into its own window
            model.doAction(Actions.popoutTabset("tools", "window"));
            expect(model.getNodeById("tools")!.getLayoutId()).not.toBe(Model.MAIN_LAYOUT_ID);

            model.doAction(Actions.syncResponsiveWidth(700));
            // only the outline group moves; the popped out tabset is never touched
            expect(borderTabNames(model)).toEqual(["Right1", "Outline1", "Outline2"]);
            expect(model.getNodeById("t1")!.getLayoutId()).not.toBe(Model.MAIN_LAYOUT_ID);

            model.doAction(Actions.syncResponsiveWidth(950));
            expect(mainTabsetIds(model)).toEqual(["outline", "body"]);
            expect(model.getNodeById("tools")!.getLayoutId()).not.toBe(Model.MAIN_LAYOUT_ID);
        });

        it("drives the feature through the model action interface and notifies change listeners", () => {
            const model = Model.fromJson(nestedJson());
            const seen: string[] = [];
            model.addChangeListener((action) => seen.push(action.type));

            model.doAction(Actions.configureResponsive(config));
            model.doAction(Actions.syncResponsiveWidth(700));
            model.doAction(Actions.syncResponsiveWidth(850)); // hysteresis: no structural action fires again
            model.doAction(Actions.syncResponsiveWidth(950));

            expect(seen).toContain(Actions.CONFIGURE_RESPONSIVE);
            expect(seen.filter((type) => type === Actions.SYNC_RESPONSIVE_WIDTH)).toHaveLength(3);
            expect(model.getResponsiveManager().isCollapsed()).toBe(false);
        });

        it("restores the active tabset when it was a collapsed group", () => {
            const model = Model.fromJson(nestedJson());
            model.configureResponsive(config);
            model.doAction(Actions.setActiveTabset("tools"));
            expect(model.getActiveTabset()!.getId()).toBe("tools");

            model.doAction(Actions.syncResponsiveWidth(700));
            expect(model.getActiveTabset()).toBeUndefined(); // the collapsed group cannot stay active

            model.doAction(Actions.syncResponsiveWidth(950));
            expect(model.getActiveTabset()!.getId()).toBe("tools");
        });
    });

    describe("persistence", () => {
        it("saves the collapse source info and restores it through toJson/fromJson", () => {
            const model = Model.fromJson(nestedJson());
            model.configureResponsive(config);
            model.doAction(Actions.syncResponsiveWidth(700));
            model.doAction(Actions.deleteTab("o1"));

            const saved = model.toJson();
            expect(saved.responsive).toEqual(config);
            expect(saved.responsiveState).toBeDefined();
            expect(saved.responsiveState!.collapsed.map((c) => c.tabsetId)).toEqual(["outline", "tools"]);

            const restored = Model.fromJson(saved);
            expect(restored.getResponsiveManager().isCollapsed()).toBe(true);
            // still collapsed straight after loading: the managed tabs remain in the border
            expect(borderTabNames(restored)).toEqual(["Right1", "Outline2", "Tools1", "Tools2"]);

            restored.doAction(Actions.syncResponsiveWidth(950));
            expect(restored.getResponsiveManager().isCollapsed()).toBe(false);
            expect(tabNames(findTabset(restored, "outline"))).toEqual(["Outline2"]);
            expect(tabNames(findTabset(restored, "tools"))).toEqual(["Tools1", "Tools2"]);
            expect(tabNames(findTabset(restored, "body"))).toEqual(["Body"]);
        });

        it("reads legacy layout json without responsive information unchanged", () => {
            const json = nestedJson();
            const model = Model.fromJson(json);
            expect(model.toJson().responsive).toBeUndefined();
            expect(model.toJson().responsiveState).toBeUndefined();
            expect(mainTabsetIds(model)).toEqual(["outline", "tools", "body"]);
        });

        it("round trips an expanded model without adding runtime state", () => {
            const model = Model.fromJson(nestedJson());
            model.configureResponsive(config);
            const saved = model.toJson();
            expect(saved.responsive).toEqual(config);
            expect(saved.responsiveState).toBeUndefined();

            const restored = Model.fromJson(saved);
            expect(restored.getResponsiveManager().isCollapsed()).toBe(false);
        });
    });
});
