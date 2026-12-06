import {expect, test} from '@playwright/test';

// The joint-anchor demo exercises the real DOM platform with laid-out text
// fragments inside a scroll container. Geometry assertions are evaluated in
// the browser against the actual scroll port and highlight rects.
test.describe('joint anchor annotation demo', () => {
  test.beforeEach(async ({page}) => {
    await page.goto('http://localhost:1234/joint-anchor');
    await page.waitForSelector('[data-testid="joint-popover"]');
    await expect(
      page.locator('[data-testid="joint-anchor-id"]'),
    ).not.toHaveText('—');
  });

  test('anchors the popover and arrow to a visible fragment line', async ({
    page,
  }) => {
    const anchorId = await page
      .locator('[data-testid="joint-popover"]')
      .getAttribute('data-anchor-fragment');
    expect(anchorId).toBeTruthy();

    // The chosen fragment must actually intersect the visible scroll port.
    const visibility = await page.evaluate((id) => {
      const scroller = document.querySelector(
        '[data-testid="joint-scroll"]',
      ) as HTMLElement;
      const mark = document.querySelector(
        `[data-fragment-id="${id}"]`,
      ) as HTMLElement;
      const port = scroller.getBoundingClientRect();
      const rect = mark.getBoundingClientRect();
      const intersection = {
        top: Math.max(rect.top, port.top),
        bottom: Math.min(rect.bottom, port.bottom),
        left: Math.max(rect.left, port.left),
        right: Math.min(rect.right, port.right),
      };
      return {
        intersects:
          intersection.bottom > intersection.top &&
          intersection.right > intersection.left,
        // The mark may wrap across lines; at least one client rect (line box)
        // must be visible in the port.
        visibleLineCount: Array.from(mark.getClientRects()).filter((line) => {
          return (
            line.bottom > port.top &&
            line.top < port.bottom &&
            line.right > port.left &&
            line.left < port.right
          );
        }).length,
      };
    }, anchorId);

    expect(visibility.intersects).toBe(true);
    expect(visibility.visibleLineCount).toBeGreaterThan(0);

    // The arrow middleware must have produced an along-axis offset.
    const arrowStyle = await page
      .locator('[data-testid="joint-arrow"]')
      .getAttribute('style');
    expect(arrowStyle).toMatch(/(left|top):\s*[\d.]+px/);

    // The popover itself is laid out and inside the page viewport.
    const cardBox = await page
      .locator('[data-testid="joint-popover"]')
      .boundingBox();
    expect(cardBox).not.toBeNull();
    expect(cardBox!.width).toBeGreaterThan(100);
    expect(cardBox!.height).toBeGreaterThan(40);
  });

  test('scrolls to a fragment and keeps the popover anchored to visible text', async ({
    page,
  }) => {
    const scroller = page.locator('[data-testid="joint-scroll"]');
    const scrollTopBefore = await scroller.evaluate(
      (el) => (el as HTMLElement).scrollTop,
    );

    await page.click('[data-testid="joint-scroll-to-f4"]');
    await page.waitForFunction(
      () => {
        const el = document.querySelector(
          '[data-testid="joint-scroll"]',
        ) as HTMLElement;
        return el.scrollTop > 100;
      },
      undefined,
      {timeout: 5000},
    );

    const scrollTopAfter = await scroller.evaluate(
      (el) => (el as HTMLElement).scrollTop,
    );
    expect(scrollTopAfter).toBeGreaterThan(scrollTopBefore);

    // Give the scroll-driven re-computation a tick to commit.
    await page.waitForTimeout(150);

    const anchorId = await page
      .locator('[data-testid="joint-popover"]')
      .getAttribute('data-anchor-fragment');
    const visible = await page.evaluate((id) => {
      const port = (
        document.querySelector('[data-testid="joint-scroll"]') as HTMLElement
      ).getBoundingClientRect();
      const mark = document.querySelector(
        `[data-fragment-id="${id}"]`,
      ) as HTMLElement;
      return Array.from(mark.getClientRects()).some(
        (line) =>
          line.bottom > port.top &&
          line.top < port.bottom &&
          line.right > port.left &&
          line.left < port.right,
      );
    }, anchorId);
    expect(visible).toBe(true);

    // The state readout stays consistent with the card attribute.
    const stateText = await page
      .locator('[data-testid="joint-state"]')
      .textContent();
    expect(stateText).toContain(`"fragment":"${anchorId}"`);
  });

  test('placement controls recompute the stack and the arrow axis matches the result', async ({
    page,
  }) => {
    // The joint locator minimizes overflow across the candidate placements;
    // the button selects the preferred ordering (and wins zero-overflow ties).
    // Assert the pipeline stays healthy and the arrow axis matches the final
    // resultant placement rather than forcing the clicked side.
    for (const preferred of ['right', 'top', 'left', 'bottom'] as const) {
      await page.click(`[data-testid="joint-placement-${preferred}"]`);
      await page.waitForTimeout(120);
      const placement = await page
        .locator('[data-testid="joint-popover"]')
        .getAttribute('data-anchor-placement');
      expect(['top', 'bottom', 'left', 'right']).toContain(
        placement?.split('-')[0],
      );

      const arrowStyle =
        (await page
          .locator('[data-testid="joint-arrow"]')
          .getAttribute('style')) ?? '';
      const axis = placement?.split('-')[0];
      if (axis === 'top' || axis === 'bottom') {
        expect(arrowStyle).toMatch(/left:\s*[\d.]+px/);
      } else {
        expect(arrowStyle).toMatch(/top:\s*[\d.]+px/);
      }
    }
  });

  test('reports the evaluated visible candidate count in the state readout', async ({
    page,
  }) => {
    const stateText =
      (await page.locator('[data-testid="joint-state"]').textContent()) ?? '';
    const state = JSON.parse(stateText) as {
      fragment: string | null;
      candidate: string | null;
      candidates: number;
      hidden: boolean;
      stale: boolean;
    };
    expect(state.hidden).toBe(false);
    expect(state.stale).toBe(false);
    expect(state.fragment).toMatch(/^f[1-5]$/);
    // At least one visible line candidate was evaluated after clipping.
    expect(state.candidates).toBeGreaterThanOrEqual(1);
    expect(state.candidate).toContain(state.fragment ?? '');
  });
});
