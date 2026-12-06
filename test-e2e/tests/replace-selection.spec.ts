import { expect, type Page } from '@playwright/test';
import { test } from '../bundle-test';

const { describe } = test;

const testUrl = '/test/select-multiple/index.html';
const testId = 'replace-selection';

// Reads the live selection from the Choices instance exposed by the demo page.
const getValues = (page: Page): Promise<string[]> =>
  page.evaluate(() =>
    (
      window as unknown as {
        replaceSelectionChoices: { getValue: (valueOnly?: boolean) => string[] };
      }
    ).replaceSelectionChoices.getValue(true),
  );

const getTagValues = (page: Page): Promise<string[]> =>
  page
    .getByTestId(testId)
    .locator('.choices__list--multiple [data-item]')
    .evaluateAll((els) => els.map((el) => (el as HTMLElement).dataset.value || ''));

describe(`Choices - replaceSelection`, () => {
  test.beforeEach(async ({ page }) => {
    await page.goto(testUrl);
    await page.getByTestId(testId).waitFor({ state: 'visible' });
    await page.waitForFunction(() =>
      Boolean((window as unknown as { replaceSelectionChoices?: unknown }).replaceSelectionChoices),
    );
  });

  test('commits a grouped replacement with stable order and native sync', async ({ page }) => {
    const root = page.getByTestId(testId);
    const status = root.getByTestId('replace-selection-status');
    const tags = root.locator('.choices__list--multiple [data-item]');

    await expect(tags).toHaveCount(2);
    await expect(tags.nth(0)).toContainText('London');
    await expect(tags.nth(1)).toContainText('Paris');

    await root.getByRole('button', { name: 'Replace: London + Paris + Tokyo' }).click();

    await expect(status).toContainText('OK');
    expect(await getValues(page)).toEqual(['London', 'Paris', 'Tokyo']);
    expect(await getTagValues(page)).toEqual(['London', 'Paris', 'Tokyo']);

    const nativeValues = await page.evaluate(() =>
      Array.from(
        (
          window as unknown as {
            replaceSelectionChoices: { passedElement: { element: HTMLSelectElement } };
          }
        ).replaceSelectionChoices.passedElement.element.selectedOptions,
      ).map((option) => option.value),
    );
    expect(nativeValues.sort()).toEqual(['London', 'Paris', 'Tokyo']);
  });

  test('orders retained items first and new items by request order at the end', async ({ page }) => {
    const root = page.getByTestId(testId);

    await root.getByRole('button', { name: /Replace \(reordered\)/ }).click();
    await expect(root.getByTestId('replace-selection-status')).toContainText('OK');

    // Initial selection [London, Paris]; the request adds Tokyo then Manchester
    // in request order while London/Paris keep their original order.
    expect(await getTagValues(page)).toEqual(['London', 'Paris', 'Tokyo', 'Manchester']);
  });

  test('invalid disabled/duplicate/limit requests are atomic and emit no events', async ({ page }) => {
    const root = page.getByTestId(testId);
    const status = root.getByTestId('replace-selection-status');
    const search = root.locator('input[type="search"]');
    const tags = root.locator('.choices__list--multiple [data-item]');

    await page.evaluate(() => {
      const select = document.getElementById('choices-replace-selection') as HTMLSelectElement;
      (window as unknown as { eventCounts: Record<string, number> }).eventCounts = {
        removeItem: 0,
        addItem: 0,
        change: 0,
      };
      (['removeItem', 'addItem', 'change'] as const).forEach((type) => {
        select.addEventListener(type, () => {
          const counts = (window as unknown as { eventCounts: Record<string, number> }).eventCounts;
          counts[type] += 1;
        });
      });
    });

    // Filter the dropdown to a subset before the failed replacement.
    await search.fill('lo');
    await expect(search).toHaveValue('lo');

    await root.getByRole('button', { name: /Invalid: includes disabled/ }).click();
    await expect(status).toContainText('Rejected [choice-disabled]');

    const firstFailure = await page.evaluate(() => {
      const choices = (
        window as unknown as {
          replaceSelectionChoices: {
            getValue: (valueOnly?: boolean) => string[];
            input: { element: HTMLInputElement };
            _isSearching: boolean;
          };
        }
      ).replaceSelectionChoices;

      return {
        values: choices.getValue(true),
        searchValue: choices.input.element.value,
        isSearching: choices._isSearching,
        events: (window as unknown as { eventCounts: Record<string, number> }).eventCounts,
      };
    });
    expect(firstFailure.values).toEqual(['London', 'Paris']);
    expect(firstFailure.searchValue).toBe('lo');
    expect(firstFailure.isSearching).toBe(true);
    expect(firstFailure.events).toEqual({ removeItem: 0, addItem: 0, change: 0 });
    await expect(tags).toHaveCount(2);

    // Duplicate and over-limit requests fail the same way.
    await root.getByRole('button', { name: /Invalid: duplicate London/ }).click();
    await expect(status).toContainText('Rejected [duplicate-value]');
    await root.getByRole('button', { name: /Invalid: exceeds maxItemCount/ }).click();
    await expect(status).toContainText('Rejected [max-item-count]');

    const secondFailure = await page.evaluate(() => {
      const choices = (window as unknown as { replaceSelectionChoices: { getValue: (v?: boolean) => string[] } })
        .replaceSelectionChoices;

      return {
        values: choices.getValue(true),
        events: (window as unknown as { eventCounts: Record<string, number> }).eventCounts,
      };
    });
    expect(secondFailure.values).toEqual(['London', 'Paris']);
    expect(secondFailure.events).toEqual({ removeItem: 0, addItem: 0, change: 0 });
  });

  test('replaces after search filtering using choices hidden by the filter', async ({ page }) => {
    const root = page.getByTestId(testId);
    const search = root.locator('input[type="search"]');

    await search.fill('lo');
    await expect(search).toHaveValue('lo');

    const activeValues = await page.evaluate(() =>
      (
        window as unknown as {
          replaceSelectionChoices: {
            _store: { choices: Array<{ value: string; active: boolean }> };
          };
        }
      ).replaceSelectionChoices._store.choices
        .filter((choice) => choice.active)
        .map((choice) => choice.value),
    );
    expect(activeValues).toEqual(['London']);

    await root.getByRole('button', { name: 'Replace: London + Paris + Tokyo' }).click();
    await expect(root.getByTestId('replace-selection-status')).toContainText('OK');

    // Paris and Tokyo were filtered out but still exist in the store.
    expect(await getValues(page)).toEqual(['London', 'Paris', 'Tokyo']);
    // The search text/filter state is preserved by the batch operation.
    await expect(search).toHaveValue('lo');
  });

  test('form reset restores the initial selection', async ({ page }) => {
    const root = page.getByTestId(testId);
    const tags = root.locator('.choices__list--multiple [data-item]');

    await root.getByRole('button', { name: 'Replace: London + Paris + Tokyo' }).click();
    await expect(root.getByTestId('replace-selection-status')).toContainText('OK');
    await expect(tags).toHaveCount(3);

    await root.getByRole('button', { name: 'Reset form' }).click();

    await expect(tags).toHaveCount(2);
    expect(await getTagValues(page)).toEqual(['London', 'Paris']);
    expect(await getValues(page)).toEqual(['London', 'Paris']);
  });

  test('a nested replaceSelection from a removeItem handler runs on committed state', async ({ page }) => {
    const result = await page.evaluate(() => {
      const choices = (
        window as unknown as {
          replaceSelectionChoices: {
            getValue: (v?: boolean) => string[];
            replaceSelection: (values: string[]) => unknown;
          };
        }
      ).replaceSelectionChoices;
      const select = document.getElementById('choices-replace-selection') as HTMLSelectElement;
      let nestedCalled = false;
      let innerSaw: string[] | null = null;

      select.addEventListener('removeItem', (event: Event) => {
        const detail = (event as CustomEvent).detail as { value?: string } | undefined;
        if (!nestedCalled && detail?.value === 'London') {
          nestedCalled = true;
          innerSaw = choices.getValue(true);
          choices.replaceSelection(['Tokyo', 'Lyon']);
        }
      });

      choices.replaceSelection(['Paris', 'Manchester']);

      return { final: choices.getValue(true), innerSaw, nestedCalled };
    });

    expect(result.nestedCalled).toBe(true);
    expect(result.innerSaw).toEqual(['Paris', 'Manchester']);
    expect(result.final).toEqual(['Tokyo', 'Lyon']);
  });

  test('dynamic disabling a choice is picked up and blocks replacement', async ({ page }) => {
    const root = page.getByTestId(testId);

    await root.getByRole('button', { name: 'Disable Munich' }).click();
    await expect(root.getByRole('button', { name: 'Enable Munich' })).toBeVisible();

    const rejected = await page.evaluate(() => {
      const choices = (window as unknown as { replaceSelectionChoices: { replaceSelection: (v: string[]) => void } })
        .replaceSelectionChoices;
      try {
        choices.replaceSelection(['Munich']);

        return { ok: true as const };
      } catch (error) {
        return { ok: false as const, code: (error as { code?: string }).code };
      }
    });
    expect(rejected).toEqual({ ok: false, code: 'choice-disabled' });

    // Re-enabling restores usability.
    await root.getByRole('button', { name: 'Enable Munich' }).click();
    await expect(root.getByRole('button', { name: 'Disable Munich' })).toBeVisible();

    const enabledResult = await page.evaluate(() => {
      const choices = (
        window as unknown as {
          replaceSelectionChoices: {
            replaceSelection: (values: string[]) => void;
            getValue: (valueOnly?: boolean) => string[];
          };
        }
      ).replaceSelectionChoices;
      choices.replaceSelection(['Munich']);

      return choices.getValue(true);
    });
    expect(enabledResult).toEqual(['Munich']);
  });
});
