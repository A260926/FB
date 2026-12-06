import * as React from 'react';
import { fireEvent, render, act, within, cleanup } from '@testing-library/react';
import Form, { Field, List } from '../src';
import type { FormInstance } from '../src/interface';
import type { ListOperations, ListField } from '../src/List';
import { resolveRowIdentities } from '../src/utils/rowKeyUtil';
import { changeValue } from './common';

/* -------------------------------------------------------------------------- */
/*                                Test helpers                                */
/* -------------------------------------------------------------------------- */

interface Deferred<T = string> {
  promise: Promise<T>;
  resolve: (value?: T) => void;
  reject: (reason?: unknown) => void;
}

function createDeferred<T = string>(): Deferred<T> {
  let resolve!: (value?: T) => void;
  let reject!: (reason?: unknown) => void;
  const promise = new Promise<T>((res, rej) => {
    resolve = res;
    reject = rej;
  });
  return { promise, resolve, reject };
}

/** Flush microtasks + timer chains and let React commit inside `act`. */
async function flush(ms = 15) {
  await act(async () => {
    await new Promise(resolve => setTimeout(resolve, ms));
  });
}

/**
 * Trigger `validateFields` for one path inside `act` and flush startup.
 * Note: this intentionally does NOT return the validation promise — the test
 * controls the deferred validator and resolves it later.
 */
async function startValidation(form: FormInstance, path: (string | number)[]) {
  act(() => {
    const validationPromise = form.validateFields([path as any]);
    validationPromise?.catch(() => {});
  });
  await flush();
}

/**
 * A validator whose every invocation returns a fresh controllable promise.
 * Reject the deferred with a string to make async-validator surface it as the
 * rule error message (a static `message` would override the rejection).
 */
function createControlledValidator() {
  const deferreds: Deferred<string>[] = [];
  const validator = jest.fn((_rule: unknown, _value: unknown) => {
    const deferred = createDeferred<string>();
    deferreds.push(deferred);
    return deferred.promise;
  });
  return { validator, deferreds };
}

interface ConnRow {
  id: string;
  name: string;
  url: string;
}

const DEFAULT_ROWS: ConnRow[] = [
  { id: 'a', name: 'Alpha', url: 'https://a.example.com' },
  { id: 'b', name: 'Bravo', url: 'https://b.example.com' },
  { id: 'c', name: 'Charlie', url: 'https://c.example.com' },
];

interface KeyedHarnessProps {
  formRef: React.RefObject<FormInstance | null>;
  initialRows?: ConnRow[];
  getRowKey?: (row: ConnRow) => string | number;
  validator?: (rule: unknown, value: unknown) => Promise<unknown>;
  warningValidator?: (rule: unknown, value: unknown) => Promise<unknown>;
  onFieldsChange?: jest.Mock;
  onValuesChange?: jest.Mock;
  operationsRef?: React.MutableRefObject<ListOperations | null>;
  fieldsRef?: React.MutableRefObject<ListField[] | null>;
  reverseButtonTestId?: string;
  swapButtonTestId?: string;
}

/**
 * Keyed connection-list harness with real inputs, per-row meta status and
 * external reorder buttons that drive the form store directly.
 */
const KeyedHarness: React.FC<KeyedHarnessProps> = ({
  formRef,
  initialRows = DEFAULT_ROWS,
  getRowKey = row => row.id,
  validator,
  warningValidator,
  onFieldsChange,
  onValuesChange,
  operationsRef,
  fieldsRef,
  reverseButtonTestId = 'external-reverse',
  swapButtonTestId = 'external-swap-first-two',
}) => {
  const reorder = (mode: 'reverse' | 'swap') => {
    const form = formRef.current;
    if (!form) {
      return;
    }
    const current = (form.getFieldValue('connections') || []) as ConnRow[];
    const next =
      mode === 'reverse' ? [...current].reverse() : [current[1], current[0], ...current.slice(2)];
    // Alternate the two whole-group replacement APIs under test.
    if (mode === 'reverse') {
      form.setFieldsValue({ connections: next });
    } else {
      form.setFieldValue('connections', next);
    }
  };

  return (
    <Form
      ref={formRef as React.Ref<FormInstance>}
      initialValues={{ connections: initialRows }}
      onFieldsChange={onFieldsChange}
      onValuesChange={onValuesChange}
    >
      <div>
        <button type="button" data-testid={reverseButtonTestId} onClick={() => reorder('reverse')}>
          reverse via setFieldsValue
        </button>
        <button type="button" data-testid={swapButtonTestId} onClick={() => reorder('swap')}>
          swap first two via setFieldValue
        </button>

        <List name="connections" getRowKey={getRowKey}>
          {(fields, operations) => {
            if (operationsRef) {
              operationsRef.current = operations;
            }
            if (fieldsRef) {
              fieldsRef.current = fields;
            }

            return (
              <div>
                {fields.map(field => {
                  const rowId = String(field.rowKey ?? field.key);
                  return (
                    <div
                      key={field.key}
                      className="conn-row"
                      data-row-id={rowId}
                      data-index={field.name}
                    >
                      <Field name={[field.name, 'id']}>
                        <input type="hidden" aria-label={`id-${rowId}`} />
                      </Field>
                      <Field
                        name={[field.name, 'name']}
                        rules={[{ required: true, message: 'name required' }]}
                      >
                        <input aria-label={`name-${rowId}`} data-field="name" />
                      </Field>

                      <Field
                        name={[field.name, 'url']}
                        rules={[
                          ...(validator
                            ? [{ validator }]
                            : [{ required: true, message: 'url required' }]),
                          ...(warningValidator
                            ? [{ warningOnly: true as const, validator: warningValidator }]
                            : []),
                        ]}
                      >
                        {(control, meta) => (
                          <>
                            <input
                              {...control}
                              aria-label={`url-${rowId}`}
                              data-field="url"
                              data-row-id={rowId}
                              data-validating={meta.validating ? 'true' : 'false'}
                            />
                            <span
                              data-testid={`status-${rowId}`}
                              data-touched={meta.touched ? 'true' : 'false'}
                              data-validating={meta.validating ? 'true' : 'false'}
                            >
                              {meta.errors.map(error => (
                                <span key={`e-${error}`} className="row-error">
                                  {error}
                                </span>
                              ))}
                              {meta.warnings.map(warning => (
                                <span key={`w-${warning}`} className="row-warning">
                                  {warning}
                                </span>
                              ))}
                              {meta.validating && (
                                <span className="row-validating">VALIDATING</span>
                              )}
                            </span>
                          </>
                        )}
                      </Field>

                      <button
                        type="button"
                        data-testid={`remove-${rowId}`}
                        onClick={() => operations.remove(field.name)}
                      >
                        remove {rowId}
                      </button>
                    </div>
                  );
                })}
              </div>
            );
          }}
        </List>
      </div>
    </Form>
  );
};

class ErrorBoundary extends React.Component<
  { children: React.ReactNode; onError?: (error: Error) => void },
  { error: Error | null }
> {
  state = { error: null as Error | null };

  static getDerivedStateFromError(error: Error) {
    return { error };
  }

  componentDidCatch(error: Error) {
    this.props.onError?.(error);
  }

  render() {
    if (this.state.error) {
      return <div data-testid="boundary-error">{this.state.error.message}</div>;
    }
    return this.props.children;
  }
}

function getUrlInput(container: HTMLElement, rowId: string): HTMLInputElement {
  return container.querySelector(
    `input[data-field="url"][data-row-id="${rowId}"]`,
  ) as HTMLInputElement;
}

function getRow(container: HTMLElement, rowId: string): HTMLElement {
  return container.querySelector(`.conn-row[data-row-id="${rowId}"]`) as HTMLElement;
}

/* -------------------------------------------------------------------------- */
/*                                   Tests                                    */
/* -------------------------------------------------------------------------- */

describe('Form.List getRowKey', () => {
  it('keeps the original positional behavior when getRowKey is not used', async () => {
    let operations: ListOperations | null = null;
    const formRef = React.createRef<FormInstance>();

    const { container } = render(
      <Form ref={formRef} initialValues={{ list: ['', '', ''] }}>
        <List name="list">
          {(fields, ops) => {
            operations = ops;
            return (
              <div>
                {fields.map(field => (
                  <Field {...field} key={field.key}>
                    <input data-key={String(field.key)} aria-label={`legacy-${field.key}`} />
                  </Field>
                ))}
              </div>
            );
          }}
        </List>
      </Form>,
    );

    const keyAt = (index: number) =>
      (container.querySelectorAll('input')[index] as HTMLInputElement).getAttribute('data-key');

    expect([0, 1, 2].map(keyAt)).toEqual(['0', '1', '2']);

    act(() => {
      operations!.move(2, 0);
    });
    // Positional key queue follows the operation, exactly as before.
    expect([0, 1, 2].map(keyAt)).toEqual(['2', '0', '1']);
    expect(formRef.current?.getFieldsValue()).toEqual({ list: ['', '', ''] });

    await changeValue(container.querySelectorAll('input')[0] as HTMLInputElement, 'moved');
    // The input now at position 0 is the row whose key is 2 (originally index 2).
    expect(formRef.current?.getFieldsValue()).toEqual({ list: ['moved', '', ''] });
    expect(formRef.current?.isFieldTouched(['list', 0])).toBeTruthy();
    expect(formRef.current?.isFieldTouched(['list', 1])).toBeFalsy();
    expect(formRef.current?.isFieldTouched(['list', 2])).toBeFalsy();

    act(() => {
      operations!.remove(0);
    });
    expect(container.querySelectorAll('input')).toHaveLength(2);
    expect([0, 1].map(keyAt)).toEqual(['0', '1']);
    expect(formRef.current?.getFieldsValue()).toEqual({ list: ['', ''] });
  });

  it('reuses the same field key, DOM input and meta for an identity after external replacement', async () => {
    const formRef = React.createRef<FormInstance>();
    const operationsRef = { current: null } as React.MutableRefObject<ListOperations | null>;
    const fieldsRef = { current: null } as React.MutableRefObject<ListField[] | null>;

    const { container, getByTestId } = render(
      <KeyedHarness formRef={formRef} operationsRef={operationsRef} fieldsRef={fieldsRef} />,
    );

    const keyOf = (id: string) => fieldsRef.current!.find(field => field.rowKey === id)!.key;
    const keyABefore = keyOf('a');
    const keyBBefore = keyOf('b');

    const inputABefore = getUrlInput(container, 'a');
    const inputBBefore = getUrlInput(container, 'b');
    expect(inputABefore.value).toBe('https://a.example.com');

    // Mark row a touched through a real input interaction.
    await changeValue(inputABefore, 'https://a-new.example.com');
    expect(formRef.current?.isFieldTouched(['connections', 0, 'url'])).toBeTruthy();

    // External whole-group replacement via setFieldsValue with reversed order.
    act(() => {
      fireEvent.click(getByTestId('external-reverse'));
    });
    await flush();

    // Identity -> stable field.key mapping is preserved.
    expect(keyOf('a')).toBe(keyABefore);
    expect(keyOf('b')).toBe(keyBBefore);
    // `name` is still the current numeric index.
    expect(fieldsRef.current!.map(f => [f.name, f.rowKey])).toEqual([
      [0, 'c'],
      [1, 'b'],
      [2, 'a'],
    ]);

    // The very same input DOM nodes are reused (React moves the keyed subtree).
    expect(getUrlInput(container, 'a')).toBe(inputABefore);
    expect(getUrlInput(container, 'b')).toBe(inputBBefore);
    expect(getRow(container, 'a').getAttribute('data-index')).toBe('2');
    expect(getRow(container, 'b').getAttribute('data-index')).toBe('1');

    // Touched state follows the identity to the new path.
    expect(formRef.current?.isFieldTouched(['connections', 2, 'url'])).toBeTruthy();
    expect(formRef.current?.isFieldTouched(['connections', 0, 'url'])).toBeFalsy();
    expect(formRef.current?.getFieldValue(['connections', 2, 'url'])).toBe(
      'https://a-new.example.com',
    );

    // getFieldsValue / submit-shaped values use the new order.
    expect(formRef.current?.getFieldsValue()).toEqual({
      connections: [
        { id: 'c', name: 'Charlie', url: 'https://c.example.com' },
        { id: 'b', name: 'Bravo', url: 'https://b.example.com' },
        { id: 'a', name: 'Alpha', url: 'https://a-new.example.com' },
      ],
    });

    // Another external replacement via setFieldValue swaps a and c back.
    act(() => {
      formRef.current!.setFieldValue('connections', [
        DEFAULT_ROWS[0],
        DEFAULT_ROWS[1],
        DEFAULT_ROWS[2],
      ]);
    });
    await flush();
    expect(fieldsRef.current!.map(f => f.rowKey)).toEqual(['a', 'b', 'c']);
    expect(getUrlInput(container, 'a')).toBe(inputABefore);
    expect(formRef.current?.isFieldTouched(['connections', 0, 'url'])).toBeTruthy();
  });

  it('submits values in the new order after keyed reorder', async () => {
    const formRef = React.createRef<FormInstance>();
    const onFinish = jest.fn();

    const { container, getByTestId } = render(
      <Form ref={formRef} initialValues={{ connections: DEFAULT_ROWS }} onFinish={onFinish}>
        <button
          type="button"
          data-testid="reverse"
          onClick={() => {
            formRef.current!.setFieldsValue({
              connections: [...formRef.current!.getFieldValue('connections')].reverse(),
            });
          }}
        >
          reverse
        </button>
        <List name="connections" getRowKey={(row: ConnRow) => row.id}>
          {fields =>
            fields.map(field => (
              <React.Fragment key={field.key}>
                <Field name={[field.name, 'id']}>
                  <input type="hidden" data-row-id={String(field.rowKey)} />
                </Field>
                <Field name={[field.name, 'url']}>
                  <input data-row-id={String(field.rowKey)} />
                </Field>
              </React.Fragment>
            ))
          }
        </List>
        <button type="submit">submit</button>
      </Form>,
    );

    act(() => {
      fireEvent.click(getByTestId('reverse'));
    });
    await flush();

    fireEvent.submit(container.querySelector('form')!);
    await flush(30);

    expect(onFinish).toHaveBeenCalledTimes(1);
    expect(onFinish.mock.calls[0][0].connections.map((row: ConnRow) => row.id)).toEqual([
      'c',
      'b',
      'a',
    ]);
  });

  const renderBadList = (rows: any[], getRowKey: (row: any) => unknown, matcher: RegExp) => {
    const consoleErrorSpy = jest.spyOn(console, 'error').mockImplementation(() => {});
    const onError = jest.fn();
    const { getByTestId } = render(
      <ErrorBoundary onError={onError}>
        <Form initialValues={{ connections: rows }}>
          <List name="connections" getRowKey={getRowKey as any}>
            {fields => fields.map(field => <div key={field.key}>{String(field.rowKey)}</div>)}
          </List>
        </Form>
      </ErrorBoundary>,
    );
    expect(getByTestId('boundary-error').textContent).toMatch(matcher);
    expect(onError).toHaveBeenCalled();
    cleanup();
    consoleErrorSpy.mockRestore();
  };

  it('throws an explicit error when the row key is missing', () => {
    renderBadList(
      [{ name: 'no-id' }],
      row => row.id,
      /getRowKey[\s\S]*at index 0[\s\S]*must return a string or a finite number/,
    );
  });

  it('throws an explicit error for an invalid key type or non-finite number', () => {
    renderBadList([{ id: { nested: true } }], row => row.id, /received object/);
    renderBadList([{ id: Number.NaN }], row => row.id, /received number NaN/);
    renderBadList([{ id: Infinity }], row => row.id, /received number Infinity/);
    renderBadList([{ id: null }], row => row.id, /received null/);
  });

  it('throws an explicit error when row keys are duplicated', () => {
    renderBadList(
      [{ id: 'dup' }, { id: 'dup' }],
      row => row.id,
      /Duplicate row key "dup"[\s\S]*index 0 and 1/,
    );
  });

  it('distinguishes string and number keys as different identities', () => {
    const consoleSpy = jest.spyOn(console, 'error').mockImplementation(() => {});
    const { container } = render(
      <Form initialValues={{ connections: [{ id: '1' }, { id: 1 }] }}>
        <List name="connections" getRowKey={(row: { id: string | number }) => row.id}>
          {fields =>
            fields.map(field => (
              <div key={field.key} data-key={String(field.key)}>
                {String(field.rowKey)}
              </div>
            ))
          }
        </List>
      </Form>,
    );
    expect(container.querySelectorAll('[data-key]')).toHaveLength(2);
    expect(container.textContent?.match(/1/g)).toHaveLength(2);
    consoleSpy.mockRestore();

    // Unit-level validation covers the same contract.
    expect(() => resolveRowIdentities([{ id: 'x' }, { id: 'x' }], r => r.id, ['list'])).toThrow(
      /Duplicate row key/,
    );
    expect(() => resolveRowIdentities([{ id: null }], r => r.id, ['list'])).toThrow(/null/);
    const identities = resolveRowIdentities([{ id: '1' }, { id: 1 }], r => r.id, ['list']);
    expect(identities.map(i => i.token)).toEqual(['string:1', 'number:1']);
  });

  it('attributes an in-flight async error to the identity at its new path after reorder and reports current names', async () => {
    const controlled = createControlledValidator();
    const onFieldsChange = jest.fn();
    const formRef = React.createRef<FormInstance>();

    const { container, getByTestId } = render(
      <KeyedHarness
        formRef={formRef}
        validator={controlled.validator}
        onFieldsChange={onFieldsChange}
      />,
    );

    // Start async validation for row `a` while it sits at index 0.
    await startValidation(formRef.current!, ['connections', 0, 'url']);
    expect(controlled.validator).toHaveBeenCalledTimes(1);
    expect(controlled.deferreds).toHaveLength(1);
    expect(formRef.current?.isFieldValidating(['connections', 0, 'url'])).toBeTruthy();
    expect(getByTestId('status-a').getAttribute('data-validating')).toBe('true');

    // Pure reorder (values unchanged): swap a (0) and b (1) via setFieldValue.
    act(() => {
      fireEvent.click(getByTestId('external-swap-first-two'));
    });
    await flush();

    // Reorder alone must not rerun the async rules.
    expect(controlled.validator).toHaveBeenCalledTimes(1);

    // validating follows identity to the new index of `a` (now 1).
    expect(formRef.current?.isFieldValidating(['connections', 1, 'url'])).toBeTruthy();
    expect(formRef.current?.isFieldValidating(['connections', 0, 'url'])).toBeFalsy();
    expect(getRow(container, 'a').getAttribute('data-index')).toBe('1');
    expect(getByTestId('status-a').getAttribute('data-validating')).toBe('true');
    expect(getByTestId('status-b').getAttribute('data-validating')).toBe('false');

    // The in-flight result resolves with an error owned by identity `a`.
    await act(async () => {
      controlled.deferreds[0].reject('ERROR_A_AT_NEW_PATH');
      await new Promise(resolve => setTimeout(resolve, 20));
    });
    await flush();

    // Public queries use the current paths.
    expect(formRef.current?.getFieldError(['connections', 1, 'url'])).toEqual([
      'ERROR_A_AT_NEW_PATH',
    ]);
    expect(formRef.current?.getFieldError(['connections', 0, 'url'])).toEqual([]);
    expect(formRef.current?.getFieldError(['connections', 2, 'url'])).toEqual([]);

    // Rendered error belongs to row a's container only.
    expect(getByTestId('status-a').textContent).toContain('ERROR_A_AT_NEW_PATH');
    expect(within(getRow(container, 'a')).getByText('ERROR_A_AT_NEW_PATH')).toBeTruthy();
    expect(getByTestId('status-b').textContent).not.toContain('ERROR_A_AT_NEW_PATH');
    expect(getByTestId('status-c').textContent).not.toContain('ERROR_A_AT_NEW_PATH');

    // onFieldsChange payload names must be the current paths, not old indices.
    const changedFields = onFieldsChange.mock.calls.flatMap(call => call[0] as any[]);
    const aFields = changedFields.filter(
      field => JSON.stringify(field.name) === JSON.stringify(['connections', 1, 'url']),
    );
    expect(aFields.length).toBeGreaterThan(0);
    const aErrorField = aFields.find(field => field.errors?.includes('ERROR_A_AT_NEW_PATH'));
    expect(aErrorField).toBeTruthy();
    // No payload may attach A's result to the old index-0 path.
    const staleOldPath = changedFields.find(
      field =>
        JSON.stringify(field.name) === JSON.stringify(['connections', 0, 'url']) &&
        field.errors?.includes('ERROR_A_AT_NEW_PATH'),
    );
    expect(staleOldPath).toBeFalsy();
  });

  it('invalidates the old async result when the value changes and validates the new value', async () => {
    const controlled = createControlledValidator();
    const formRef = React.createRef<FormInstance>();

    const { container, getByTestId } = render(
      <KeyedHarness formRef={formRef} validator={controlled.validator} />,
    );

    const urlA = getUrlInput(container, 'a');

    // Real typing triggers the original onChange trigger -> first validation.
    await changeValue(urlA, 'first-value');
    expect(controlled.deferreds).toHaveLength(1);
    const firstDeferred = controlled.deferreds[0];

    // Reorder a to the end-ish position (swap a/b -> a at index 1).
    act(() => {
      fireEvent.click(getByTestId('external-swap-first-two'));
    });
    await flush();
    expect(getRow(container, 'a').getAttribute('data-index')).toBe('1');

    // Type a new value into the same identity's input at its new path.
    const urlAAtNewPosition = getUrlInput(container, 'a');
    expect(urlAAtNewPosition).toBe(urlA);
    await changeValue(urlAAtNewPosition, 'second-value');
    expect(controlled.deferreds).toHaveLength(2);
    const secondDeferred = controlled.deferreds[1];

    // Old result resolves after the new validation started: it must be void.
    await act(async () => {
      firstDeferred.reject('OLD_ERROR_FIRST_VALUE');
      await new Promise(resolve => setTimeout(resolve, 20));
    });
    await flush();

    expect(getByTestId('status-a').textContent).not.toContain('OLD_ERROR_FIRST_VALUE');
    expect(formRef.current?.getFieldError(['connections', 1, 'url'])).toEqual([]);
    expect(formRef.current?.isFieldValidating(['connections', 1, 'url'])).toBeTruthy();

    // The new in-flight result lands on the current path.
    await act(async () => {
      secondDeferred.reject('NEW_ERROR_SECOND_VALUE');
      await new Promise(resolve => setTimeout(resolve, 20));
    });
    await flush();

    expect(formRef.current?.getFieldError(['connections', 1, 'url'])).toEqual([
      'NEW_ERROR_SECOND_VALUE',
    ]);
    expect(getByTestId('status-a').textContent).toContain('NEW_ERROR_SECOND_VALUE');
    expect(getByTestId('status-b').textContent).not.toContain('NEW_ERROR_SECOND_VALUE');
    expect(formRef.current?.getFieldValue(['connections', 1, 'url'])).toBe('second-value');
  });

  it('releases a deleted identity; a recreated same-key row is not polluted by the old promise', async () => {
    const controlled = createControlledValidator();
    const onFieldsChange = jest.fn();
    const formRef = React.createRef<FormInstance>();
    const operationsRef = { current: null } as React.MutableRefObject<ListOperations | null>;

    const { container, getByTestId } = render(
      <KeyedHarness
        formRef={formRef}
        validator={controlled.validator}
        onFieldsChange={onFieldsChange}
        operationsRef={operationsRef}
      />,
    );

    // Start validation on row `a` (index 0) and keep its promise pending.
    await startValidation(formRef.current!, ['connections', 0, 'url']);
    const oldDeferred = controlled.deferreds[0];
    expect(formRef.current?.isFieldValidating(['connections', 0, 'url'])).toBeTruthy();

    // Delete identity `a` for real.
    act(() => {
      fireEvent.click(getByTestId('remove-a'));
    });
    await flush();
    expect(container.querySelector('[data-row-id="a"]')).toBeFalsy();
    expect(formRef.current?.getFieldValue('connections').map((row: ConnRow) => row.id)).toEqual([
      'b',
      'c',
    ]);

    // Immediately create a brand new row that reuses business key `a`,
    // inserted at index 0 — the same path the old validation captured.
    act(() => {
      operationsRef.current!.add({ id: 'a', name: 'New Alpha', url: 'new-a-url' }, 0);
    });
    await flush();

    const newRowA = getRow(container, 'a');
    expect(newRowA).toBeTruthy();
    expect(newRowA.getAttribute('data-index')).toBe('0');
    expect(getUrlInput(container, 'a').value).toBe('new-a-url');
    // The new entity owns the current index-0 path and is not validating yet.
    expect(formRef.current?.isFieldValidating(['connections', 0, 'url'])).toBeFalsy();
    expect(formRef.current?.getFieldError(['connections', 0, 'url'])).toEqual([]);

    // Now the OLD promise settles with an error carrying the old identity.
    await act(async () => {
      oldDeferred.reject('STALE_ERROR_FROM_DELETED_A');
      await new Promise(resolve => setTimeout(resolve, 20));
    });
    await flush();

    // It must not pollute the recreated row through queries, DOM or onFieldsChange.
    expect(formRef.current?.getFieldError(['connections', 0, 'url'])).toEqual([]);
    expect(getByTestId('status-a').textContent).not.toContain('STALE_ERROR_FROM_DELETED_A');
    expect(newRowA.querySelector('.row-error')).toBeFalsy();

    const changedFields = onFieldsChange.mock.calls.flatMap(call => call[0] as any[]);
    const polluted = changedFields.find(
      field =>
        JSON.stringify(field.name) === JSON.stringify(['connections', 0, 'url']) &&
        field.errors?.includes('STALE_ERROR_FROM_DELETED_A'),
    );
    expect(polluted).toBeFalsy();

    // The new row can run its own validation and receive its own result.
    // The harness validator factory creates a fresh deferred per call.
    const newUrlInput = getUrlInput(container, 'a');
    await changeValue(newUrlInput, 'new-a-value');
    expect(controlled.deferreds.length).toBe(2);
    const newDeferred = controlled.deferreds[1];
    await act(async () => {
      newDeferred.reject('FRESH_ERROR_NEW_A');
      await new Promise(resolve => setTimeout(resolve, 20));
    });
    await flush();

    expect(formRef.current?.getFieldError(['connections', 0, 'url'])).toEqual([
      'FRESH_ERROR_NEW_A',
    ]);
    expect(getByTestId('status-a').textContent).toContain('FRESH_ERROR_NEW_A');
  });

  it('keeps nested keyed lists isolated by ancestor identity and moves inner state with the outer row', async () => {
    const innerControlled = createControlledValidator();
    const onFieldsChange = jest.fn();
    const formRef = React.createRef<FormInstance>();

    const outerRows = [
      {
        id: 'A',
        endpoints: [{ id: 'shared', label: 'A-shared-label', code: 'A-code' }],
      },
      {
        id: 'B',
        endpoints: [{ id: 'shared', label: 'B-shared-label', code: 'B-code' }],
      },
    ];

    const { container, getByTestId } = render(
      <Form
        ref={formRef as React.Ref<FormInstance>}
        initialValues={{ connections: outerRows }}
        onFieldsChange={onFieldsChange}
      >
        <button
          type="button"
          data-testid="outer-reverse"
          onClick={() => {
            const current = formRef.current!.getFieldValue('connections') as any[];
            formRef.current!.setFieldsValue({ connections: [...current].reverse() });
          }}
        >
          reverse outer
        </button>

        <List name="connections" getRowKey={(row: any) => row.id}>
          {outerFields =>
            outerFields.map(outerField => {
              const outerId = String(outerField.rowKey);
              return (
                <div
                  key={outerField.key}
                  data-outer-id={outerId}
                  data-outer-index={outerField.name}
                >
                  <span data-testid={`outer-label-${outerId}`}>
                    outer {outerId} @ {outerField.name}
                  </span>
                  <List
                    name={[outerField.name, 'endpoints']}
                    getRowKey={(endpoint: any) => endpoint.id}
                  >
                    {innerFields =>
                      innerFields.map(innerField => (
                        <div key={innerField.key} data-inner-id={String(innerField.rowKey)}>
                          <Field name={[innerField.name, 'label']} rules={[{ required: true }]}>
                            <input
                              aria-label={`label-${outerId}-${String(innerField.rowKey)}`}
                              data-outer={outerId}
                              data-inner={String(innerField.rowKey)}
                            />
                          </Field>
                          <Field
                            name={[innerField.name, 'code']}
                            rules={[{ validator: innerControlled.validator }]}
                          >
                            {(control, meta) => (
                              <>
                                <input
                                  {...control}
                                  aria-label={`code-${outerId}-${String(innerField.rowKey)}`}
                                  data-outer={outerId}
                                  data-inner={String(innerField.rowKey)}
                                  data-field="inner-code"
                                />
                                <span
                                  data-testid={`inner-status-${outerId}-${String(innerField.rowKey)}`}
                                >
                                  {meta.errors.join('|')}
                                  {meta.validating ? 'VALIDATING' : ''}
                                </span>
                              </>
                            )}
                          </Field>
                        </div>
                      ))
                    }
                  </List>
                </div>
              );
            })
          }
        </List>
      </Form>,
    );

    const outerA = container.querySelector('[data-outer-id="A"]') as HTMLElement;
    const outerB = container.querySelector('[data-outer-id="B"]') as HTMLElement;
    const innerCodeA = outerA.querySelector('input[data-field="inner-code"]') as HTMLInputElement;
    const innerCodeB = outerB.querySelector('input[data-field="inner-code"]') as HTMLInputElement;

    expect((outerA.querySelector('input[aria-label^="label-"]') as HTMLInputElement).value).toBe(
      'A-shared-label',
    );
    expect((outerB.querySelector('input[aria-label^="label-"]') as HTMLInputElement).value).toBe(
      'B-shared-label',
    );

    // Same inner key `shared` exists in both outer lists: validate only A's.
    await startValidation(formRef.current!, ['connections', 0, 'endpoints', 0, 'code']);
    expect(innerControlled.deferreds).toHaveLength(1);
    expect(formRef.current?.isFieldValidating(['connections', 0, 'endpoints', 0, 'code'])).toBe(
      true,
    );
    expect(formRef.current?.isFieldValidating(['connections', 1, 'endpoints', 0, 'code'])).toBe(
      false,
    );

    // Swap the outer rows. Inner lists must travel with their ancestor identity.
    act(() => {
      fireEvent.click(getByTestId('outer-reverse'));
    });
    await flush();

    expect(outerA.getAttribute('data-outer-index')).toBe('1');
    expect(outerB.getAttribute('data-outer-index')).toBe('0');
    // The inner input nodes are reused inside the moved outer subtrees.
    expect(outerA.querySelector('input[data-field="inner-code"]')).toBe(innerCodeA);
    expect(outerB.querySelector('input[data-field="inner-code"]')).toBe(innerCodeB);

    // Inner validation state followed outer A to its new ancestor path.
    expect(formRef.current?.isFieldValidating(['connections', 1, 'endpoints', 0, 'code'])).toBe(
      true,
    );
    expect(formRef.current?.isFieldValidating(['connections', 0, 'endpoints', 0, 'code'])).toBe(
      false,
    );
    expect(getByTestId('inner-status-A-shared').textContent).toContain('VALIDATING');
    expect(getByTestId('inner-status-B-shared').textContent).not.toContain('VALIDATING');

    // Resolve A's inner validation; the result lands on A's new nested path.
    await act(async () => {
      innerControlled.deferreds[0].reject('INNER_A_ERROR');
      await new Promise(resolve => setTimeout(resolve, 20));
    });
    await flush();

    expect(formRef.current?.getFieldError(['connections', 1, 'endpoints', 0, 'code'])).toEqual([
      'INNER_A_ERROR',
    ]);
    expect(formRef.current?.getFieldError(['connections', 0, 'endpoints', 0, 'code'])).toEqual([]);
    expect(getByTestId('inner-status-A-shared').textContent).toContain('INNER_A_ERROR');
    expect(within(outerA).getByText('INNER_A_ERROR')).toBeTruthy();
    expect(getByTestId('inner-status-B-shared').textContent).not.toContain('INNER_A_ERROR');

    // Nested values follow the outer order and each inner list stays isolated.
    // `getFieldsValue(true)` returns the raw store including unbound data.
    const values = formRef.current!.getFieldsValue(true) as any;
    expect(values.connections.map((row: any) => row.id)).toEqual(['B', 'A']);
    expect(values.connections[0].endpoints[0].label).toBe('B-shared-label');
    expect(values.connections[1].endpoints[0].label).toBe('A-shared-label');

    const changedFields = onFieldsChange.mock.calls.flatMap(call => call[0] as any[]);
    const innerAErrorField = changedFields.find(
      field =>
        JSON.stringify(field.name) === JSON.stringify(['connections', 1, 'endpoints', 0, 'code']) &&
        field.errors?.includes('INNER_A_ERROR'),
    );
    expect(innerAErrorField).toBeTruthy();
  });

  it('keeps input focus on the identity through an external reorder', async () => {
    const formRef = React.createRef<FormInstance>();

    const { container, getByTestId } = render(
      <Form
        ref={formRef as React.Ref<FormInstance>}
        initialValues={{
          items: [
            { id: 'a', value: 'A' },
            { id: 'b', value: 'B' },
            { id: 'c', value: 'C' },
          ],
        }}
      >
        <button
          type="button"
          data-testid="reverse-items"
          onClick={() => {
            const current = formRef.current!.getFieldValue('items') as any[];
            formRef.current!.setFieldsValue({ items: [...current].reverse() });
          }}
        >
          reverse
        </button>
        <List name="items" getRowKey={(row: { id: string }) => row.id}>
          {fields =>
            fields.map(field => (
              <Field key={field.key} name={[field.name, 'value']}>
                <input
                  aria-label={`item-${String(field.rowKey)}`}
                  data-row-id={String(field.rowKey)}
                />
              </Field>
            ))
          }
        </List>
      </Form>,
    );

    const inputA = container.querySelector('input[aria-label="item-a"]') as HTMLInputElement;
    act(() => {
      inputA.focus();
    });
    expect(document.activeElement).toBe(inputA);

    act(() => {
      fireEvent.click(getByTestId('reverse-items'));
    });
    await flush();

    // The focused DOM node is the same instance and now sits at A's new index.
    expect(document.activeElement).toBe(inputA);
    expect(container.querySelectorAll('input[aria-label^="item-"]')[2]).toBe(inputA);
    expect((container.querySelector('input[aria-label="item-a"]') as HTMLInputElement).value).toBe(
      'A',
    );
    expect(
      (
        container.querySelectorAll('input[aria-label^="item-"]')[0] as HTMLInputElement
      ).getAttribute('aria-label'),
    ).toBe('item-c');
  });

  it('moves warnings with the identity when a warning-only async rule settles', async () => {
    const controlled = createControlledValidator();
    const formRef = React.createRef<FormInstance>();

    const { getByTestId } = render(
      <KeyedHarness formRef={formRef} warningValidator={controlled.validator} />,
    );

    await startValidation(formRef.current!, ['connections', 0, 'url']);

    act(() => {
      fireEvent.click(getByTestId('external-swap-first-two'));
    });
    await flush();
    expect(formRef.current?.isFieldValidating(['connections', 1, 'url'])).toBeTruthy();

    await act(async () => {
      controlled.deferreds[0].reject('WARNING_FOLLOWS_A');
      await new Promise(resolve => setTimeout(resolve, 20));
    });
    await flush();

    expect(formRef.current?.getFieldWarning(['connections', 1, 'url'])).toEqual([
      'WARNING_FOLLOWS_A',
    ]);
    expect(formRef.current?.getFieldWarning(['connections', 0, 'url'])).toEqual([]);
    expect(getByTestId('status-a').textContent).toContain('WARNING_FOLLOWS_A');
    expect(getByTestId('status-b').textContent).not.toContain('WARNING_FOLLOWS_A');
  });
});
