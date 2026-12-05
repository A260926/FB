import { test, expect, Page } from "@playwright/test";
import { checkBorderTab, checkTabButton, drag, findAllTabSets, findPath, findTabButton, Location } from "./helpers";

// the demo App enables this config only for the test_responsive layout:
// { collapseBelow: 800, expandAbove: 900, tabsetIds: ["outline", "tools"], borderId: "border_right" }
// starting tree: root row [ nested row [outline, tools], body ]; right border holds one
// pre-existing tab ("Side") that must always stay ahead of the auto-moved tabs
const baseURL = "/demo";

const borderNames = async (page: Page) => {
    const buttons = page.locator('[data-layout-path^="/border/right/tb"] .flexlayout__border_button_content');
    return buttons.allInnerTexts();
};

// every tab button text in the main layout
const mainTabNames = async (page: Page) => {
    const buttons = page.locator(".flexlayout__tabset .flexlayout__tab_button_content");
    return buttons.allInnerTexts();
};

// the demo page insets the layout (10px each side plus borders), so the measured container
// width is a few px narrower than the viewport. Responsive behavior is driven by the container
// width, so translate each desired container width into the viewport size that produces it.
const measureChromeOffset = async (page: Page) => {
    const measured = await page
        .locator(".flexlayout__layout")
        .first()
        .evaluate((el) => el.getBoundingClientRect().width);
    return page.viewportSize()!.width - measured;
};

const setContainerWidth = async (page: Page, offset: number, containerWidth: number) => {
    // +2px guard: subpixel rounding must not leave the measured container just under a
    // threshold boundary (e.g. 899.6 instead of 900); the guard is well inside both bands
    await page.setViewportSize({ width: Math.round(containerWidth + offset) + 2, height: 800 });
};

test.describe("responsive collapse/restore", () => {
    test.beforeEach(async ({ page }) => {
        await page.setViewportSize({ width: 1000, height: 800 });
        await page.goto(baseURL + "?layout=test_responsive");
        await expect(page).toHaveTitle(/FlexLayout Demo/);
        // three main-layout tabsets: outline and tools nested in a row, body beside them
        await expect(findAllTabSets(page)).toHaveCount(3);
        await expect(findPath(page, "/r0/ts0")).toBeVisible();
        await expect(findPath(page, "/r0/ts1")).toBeVisible();
        await expect(findPath(page, "/ts1")).toBeVisible();
    });

    test("collapses below the threshold, holds through the hysteresis band and restores above it", async ({ page }) => {
        const offset = await measureChromeOffset(page);

        // 1000px: above both thresholds, nothing is collapsed and the border only has its own tab
        await expect(await borderNames(page)).toEqual(["Side"]);
        await checkTabButton(page, "/r0/ts1", 1, true, "Tools2"); // tools selection restored from json

        // 790px: below collapseBelow - outline and tools move into the right border, in config
        // order, after the pre-existing border tab; the body tabset keeps the main area
        await setContainerWidth(page, offset, 790);
        await expect(findAllTabSets(page)).toHaveCount(1);
        await expect(findPath(page, "/ts0")).toBeVisible();
        await expect(await borderNames(page)).toEqual(["Side", "Outline1", "Outline2", "Tools1", "Tools2"]);
        // the border is not auto-opened: none of its tabs is selected
        await checkBorderTab(page, "/border/right", 0, false, "Side");
        await checkBorderTab(page, "/border/right", 1, false, "Outline1");
        await checkBorderTab(page, "/border/right", 4, false, "Tools2");

        // 850px: inside the hysteresis band, the collapsed state is held
        await setContainerWidth(page, offset, 850);
        await expect(findAllTabSets(page)).toHaveCount(1);
        await expect(await borderNames(page)).toEqual(["Side", "Outline1", "Outline2", "Tools1", "Tools2"]);

        // 900px: at expandAbove the original nested layout comes back
        await setContainerWidth(page, offset, 900);
        await expect(findAllTabSets(page)).toHaveCount(3);
        await expect(findPath(page, "/r0/ts0")).toBeVisible();
        await expect(findPath(page, "/r0/ts1")).toBeVisible();
        await expect(findPath(page, "/ts1")).toBeVisible();
        await expect(await borderNames(page)).toEqual(["Side"]);
        // the tabset and its selected tab are restored with their identities
        await checkTabButton(page, "/r0/ts0", 0, true, "Outline1");
        await checkTabButton(page, "/r0/ts1", 1, true, "Tools2");
        await checkTabButton(page, "/ts1", 0, true, "Body");

        // no duplicated tabs anywhere
        const names = [...(await mainTabNames(page)), ...(await borderNames(page))];
        expect(new Set(names).size).toBe(names.length);
    });

    test("keeps edits made while collapsed after saving, rebuilding the model and expanding", async ({ page }) => {
        const offset = await measureChromeOffset(page);
        await setContainerWidth(page, offset, 790);
        await expect(await borderNames(page)).toEqual(["Side", "Outline1", "Outline2", "Tools1", "Tools2"]);

        // close one collapsed tab (Outline1) directly from the border strip (hover reveals
        // its close button, as in the existing border tests)
        await findTabButton(page, "/border/right", 1).hover();
        await findPath(page, "/border/right/tb1/button/close").click();
        await expect(await borderNames(page)).toEqual(["Side", "Outline2", "Tools1", "Tools2"]);

        // drag another tab (Tools1) out of the border into the body tabset: it stays there
        await drag(page, findTabButton(page, "/border/right", 2), findPath(page, "/ts0/t0"), Location.CENTER);
        await expect(await borderNames(page)).toEqual(["Side", "Outline2", "Tools2"]);
        await checkTabButton(page, "/ts0", 0, false, "Body");
        await checkTabButton(page, "/ts0", 1, true, "Tools1"); // the moved tab is auto-selected

        // rename the body tab while collapsed (selection stays on Tools1)
        await findPath(page, "/ts0/tb0").dblclick();
        const textbox = findPath(page, "/ts0/tb0/textbox");
        await expect(textbox).toBeVisible();
        await textbox.fill("Body Renamed");
        await textbox.press("Enter");
        await checkTabButton(page, "/ts0", 0, false, "Body Renamed");
        await checkTabButton(page, "/ts0", 1, true, "Tools1");

        // the collapse source information travels with the saved model json
        const saved = await page.evaluate(() => (window as any).__flexModel().toJson());
        expect(saved.responsive).toEqual({ collapseBelow: 800, expandAbove: 900, tabsetIds: ["outline", "tools"], borderId: "border_right" });
        expect(saved.responsiveState.collapsed.map((c: any) => c.tabsetId)).toEqual(["outline", "tools"]);

        // rebuild the model from the saved json (same action as the demo's To-From JSON button):
        // the restored model stays collapsed at the narrow width and every edit is retained
        await page.getByRole("button", { name: "To-From JSON" }).click();
        await expect(findAllTabSets(page)).toHaveCount(1);
        await expect(await borderNames(page)).toEqual(["Side", "Outline2", "Tools2"]);
        await checkTabButton(page, "/ts0", 0, false, "Body Renamed");
        await checkTabButton(page, "/ts0", 1, true, "Tools1");

        // expand again: the closed tab does not reappear, the dragged tab stays in the body,
        // the rename survives and no tab is duplicated
        await setContainerWidth(page, offset, 900);
        await expect(findAllTabSets(page)).toHaveCount(3);
        await checkTabButton(page, "/r0/ts0", 0, true, "Outline2"); // closed group's first remaining tab is selected
        await expect(findTabButton(page, "/r0/ts0", 1)).toHaveCount(0);
        await checkTabButton(page, "/r0/ts1", 0, true, "Tools2");
        await expect(findTabButton(page, "/r0/ts1", 1)).toHaveCount(0);
        await checkTabButton(page, "/ts1", 0, false, "Body Renamed");
        await checkTabButton(page, "/ts1", 1, true, "Tools1");
        await expect(await borderNames(page)).toEqual(["Side"]);

        const names = [...(await mainTabNames(page)), ...(await borderNames(page))];
        expect(new Set(names).size).toBe(names.length);
        expect(names).not.toContain("Outline1");
    });
});
