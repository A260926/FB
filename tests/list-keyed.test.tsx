import React from 'react';
import { fireEvent, render, act } from '@testing-library/react';
import Form, { Field, List } from '../src';
import type { FormInstance, StoreValue } from '../src/interface';
import type { ListOperations } from '../src/List';
import InfoField, { Input } from './common/InfoField';
import { changeValue, getInput } from './common';
import timeout from './common/timeout';

interface Deferred<T = void> {
  promise: Promise<T>;
  resolve: (value?: T) => void;
  reject: (err?: any) => void;
}

/** Controllable promise to drive async validators in tests */
function createDeferred<T = void>(): Deferred<T> {
  let resolve: Deferred<T>['resolve'];
  let reject: Deferred<T>['reject'];
  const promise = new Promise<T>((res, rej) => {
    resolve = res as Deferred<T>['resolve'];
    reject = rej;
  });
  return { promise, resolve: resolve!, reject: reject! };
}

interface Row {
  id: string | number;
  name: string;
}

const getRowKey = (row: Row) => row.id;

interface ValidateCall {
  rowId: StoreValue;
  value: StoreValue;
  deferred: Deferred;
}

/** Inputs except the hidden `id` fields, in DOM order */
const getVisibleInputs = (container: HTMLElement): HTMLInputElement[] =>
  Array.from(container.querySelectorAll('input')).filter(
    input => input.type !== 'hidden',
  ) as HTMLInputElement[];

describe('Form.List getRowKey', () => {
  /**
   * Render a keyed list of `{ id, name }` rows.
   * The `id` is registered as a hidden field so `getFieldsValue` and submit
   * return full rows. When `validatorCalls` is provided, every row gets an
   * async validator whose promises are pushed into it in order.
   */
  const setupKeyedList = (options: {
    initialList: Row[];
    validatorCalls?: ValidateCall[];
    formProps?: Record<string, any>;
  }) => {
    const { initialList, validatorCalls, formProps } = options;
    const formRef = React.createRef<FormInstance>();

    const { container } = render(
      <Form ref={formRef} initialValues={{ list: initialList }} {...formProps}>
        <List name="list" getRowKey={getRowKey}>
          {fields =>
            fields.map(field => (
              <div className="row" key={field.key}>
                <Field name={[field.name, 'id']}>
                  <input type="hidden" />
                </Field>
                <InfoField
                  name={[field.name, 'name']}
                  rules={
                    validatorCalls
                      ? [
                          {
                            validator: (_, value) => {
                              const deferred = createDeferred();
                              validatorCalls.push({
                                rowId: formRef.current.getFieldValue(['list', field.name, 'id']),
                                value,
                                deferred,
                              });
                              return deferred.promise;
                            },
                          },
                        ]
                      : undefined
                  }
                >
                  <Input data-key={field.key} />
                </InfoField>
              </div>
            ))
          }
        </List>
      </Form>,
    );

    return { container, formRef };
  };

  const getFieldByInputValue = (container: HTMLElement, value: string): HTMLElement => {
    const fieldElements = container.querySelectorAll('.field');
    for (let i = 0; i < fieldElements.length; i += 1) {
      const input = fieldElements[i].querySelector('input');
      if (input && input.value === value) {
        return fieldElements[i] as HTMLElement;
      }
    }
    return null;
  };

  it('keeps field.key and meta with row identity on external reorder', async () => {
    const { container, formRef } = setupKeyedList({
      initialList: [
        { id: 'a', name: 'A' },
        { id: 'b', name: 'B' },
      ],
    });

    const keyOfInput = (index: number) =>
      getVisibleInputs(container)[index].getAttribute('data-key');

    const keyA = keyOfInput(0);
    const keyB = keyOfInput(1);

    // Touch row `a`
    await changeValue(getVisibleInputs(container)[0], 'A1');
    expect(formRef.current.isFieldTouched(['list', 0, 'name'])).toBeTruthy();
    expect(formRef.current.isFieldTouched(['list', 1, 'name'])).toBeFalsy();

    // External reorder with `setFieldsValue`
    act(() => {
      formRef.current.setFieldsValue({
        list: [
          { id: 'b', name: 'B' },
          { id: 'a', name: 'A1' },
        ],
      });
    });

    // `name` is the current index while `key` follows the identity
    expect(getVisibleInputs(container)[0]).toHaveValue('B');
    expect(getVisibleInputs(container)[1]).toHaveValue('A1');
    expect(keyOfInput(0)).toBe(keyB);
    expect(keyOfInput(1)).toBe(keyA);

    // Touched follows the identity
    expect(formRef.current.isFieldTouched(['list', 0, 'name'])).toBeFalsy();
    expect(formRef.current.isFieldTouched(['list', 1, 'name'])).toBeTruthy();

    // Values are returned in the new order
    expect(formRef.current.getFieldsValue()).toEqual({
      list: [
        { id: 'b', name: 'B' },
        { id: 'a', name: 'A1' },
      ],
    });

    // Same through `setFieldValue`
    act(() => {
      formRef.current.setFieldValue('list', [
        { id: 'a', name: 'A1' },
        { id: 'b', name: 'B' },
      ]);
    });

    expect(getVisibleInputs(container)[0]).toHaveValue('A1');
    expect(getVisibleInputs(container)[1]).toHaveValue('B');
    expect(keyOfInput(0)).toBe(keyA);
    expect(keyOfInput(1)).toBe(keyB);
    expect(formRef.current.isFieldTouched(['list', 0, 'name'])).toBeTruthy();
    expect(formRef.current.isFieldTouched(['list', 1, 'name'])).toBeFalsy();
  });

  it('in-flight validation result lands on the row new path after reorder', async () => {
    const validatorCalls: ValidateCall[] = [];
    const onFieldsChange = jest.fn();

    const { container, formRef } = setupKeyedList({
      initialList: [
        { id: 'a', name: 'A' },
        { id: 'b', name: 'B' },
      ],
      validatorCalls,
      formProps: { onFieldsChange },
    });

    // Trigger async validation of row `a` by real input interaction
    await changeValue(getVisibleInputs(container)[0], 'A1');
    expect(validatorCalls).toHaveLength(1);
    expect(validatorCalls[0].rowId).toBe('a');
    expect(validatorCalls[0].value).toBe('A1');

    // Row `a` is validating
    expect(getFieldByInputValue(container, 'A1').querySelector('.validating')).toBeTruthy();

    // Pure reorder while validating
    act(() => {
      formRef.current.setFieldsValue({
        list: [
          { id: 'b', name: 'B' },
          { id: 'a', name: 'A1' },
        ],
      });
    });

    // Async rule is not re-run for a pure reorder
    expect(validatorCalls).toHaveLength(1);

    // `validating` follows the row to its new position
    expect(getVisibleInputs(container)[1]).toHaveValue('A1');
    expect(getFieldByInputValue(container, 'A1').querySelector('.validating')).toBeTruthy();
    expect(formRef.current.isFieldValidating(['list', 1, 'name'])).toBeTruthy();
    expect(formRef.current.isFieldValidating(['list', 0, 'name'])).toBeFalsy();

    // In-flight validation finishes: result lands on the new path
    await act(async () => {
      validatorCalls[0].deferred.reject(new Error('name taken'));
      await timeout();
    });

    expect(formRef.current.getFieldError(['list', 1, 'name'])).toEqual(['name taken']);
    expect(formRef.current.getFieldError(['list', 0, 'name'])).toEqual([]);
    expect(getFieldByInputValue(container, 'A1').querySelector('.errors li').textContent).toBe(
      'name taken',
    );
    expect(getFieldByInputValue(container, 'B').querySelector('.errors li')).toBeFalsy();

    // `onFieldsChange` reports the current path
    const lastChangedFields = onFieldsChange.mock.calls[onFieldsChange.mock.calls.length - 1][0];
    const changedField = lastChangedFields.find(
      (field: any) => (field.name as (string | number)[]).join('.') === 'list.1.name',
    );
    expect(changedField).toBeTruthy();
    expect(changedField.errors).toEqual(['name taken']);
  });

  it('value change invalidates the in-flight validation result', async () => {
    const validatorCalls: ValidateCall[] = [];

    const { container, formRef } = setupKeyedList({
      initialList: [
        { id: 'a', name: 'A' },
        { id: 'b', name: 'B' },
      ],
      validatorCalls,
    });

    await changeValue(getVisibleInputs(container)[0], 'A1');
    expect(validatorCalls).toHaveLength(1);

    // Reorder and change row `a` value at the same time
    act(() => {
      formRef.current.setFieldsValue({
        list: [
          { id: 'b', name: 'B' },
          { id: 'a', name: 'A-NEW' },
        ],
      });
    });

    // Old validation is outdated, external update itself triggers nothing
    expect(validatorCalls).toHaveLength(1);
    expect(formRef.current.isFieldValidating(['list', 1, 'name'])).toBeFalsy();

    // Old promise result is dropped
    await act(async () => {
      validatorCalls[0].deferred.reject(new Error('stale error'));
      await timeout();
    });

    expect(formRef.current.getFieldError(['list', 1, 'name'])).toEqual([]);
    expect(getFieldByInputValue(container, 'A-NEW').querySelector('.errors li')).toBeFalsy();

    // New value is validated by the original trigger
    await changeValue(getVisibleInputs(container)[1], 'A2');
    expect(validatorCalls).toHaveLength(2);
    expect(validatorCalls[1].rowId).toBe('a');
    expect(validatorCalls[1].value).toBe('A2');

    await act(async () => {
      validatorCalls[1].deferred.reject(new Error('bad name'));
      await timeout();
    });
    expect(formRef.current.getFieldError(['list', 1, 'name'])).toEqual(['bad name']);
  });

  it('setFieldValue replacing the list with changed value invalidates in-flight validation', async () => {
    const validatorCalls: ValidateCall[] = [];

    const { container, formRef } = setupKeyedList({
      initialList: [
        { id: 'a', name: 'A' },
        { id: 'b', name: 'B' },
      ],
      validatorCalls,
    });

    await changeValue(getVisibleInputs(container)[0], 'A1');
    expect(validatorCalls).toHaveLength(1);

    // Replace the whole list with a changed value for row `a`
    act(() => {
      formRef.current.setFieldValue('list', [
        { id: 'b', name: 'B' },
        { id: 'a', name: 'A-NEW' },
      ]);
    });

    expect(formRef.current.isFieldValidating(['list', 1, 'name'])).toBeFalsy();

    // Old promise result can not pollute the row
    await act(async () => {
      validatorCalls[0].deferred.reject(new Error('stale error'));
      await timeout();
    });

    expect(formRef.current.getFieldError(['list', 1, 'name'])).toEqual([]);
    expect(getFieldByInputValue(container, 'A-NEW').querySelector('.errors li')).toBeFalsy();
  });

  it('removed identity releases validation and recreated row with the same key stays clean', async () => {
    const validatorCalls: ValidateCall[] = [];

    const { container, formRef } = setupKeyedList({
      initialList: [{ id: 'a', name: 'A' }],
      validatorCalls,
    });

    await changeValue(getVisibleInputs(container)[0], 'A1');
    expect(validatorCalls).toHaveLength(1);

    const oldKey = getVisibleInputs(container)[0].getAttribute('data-key');

    // Remove the row, then recreate a row with the same key
    act(() => {
      formRef.current.setFieldValue('list', []);
    });
    expect(getVisibleInputs(container)).toHaveLength(0);

    act(() => {
      formRef.current.setFieldValue('list', [{ id: 'a', name: 'A2' }]);
    });
    expect(getVisibleInputs(container)).toHaveLength(1);

    // Recreated row is a fresh field
    expect(getVisibleInputs(container)[0].getAttribute('data-key')).not.toBe(oldKey);
    expect(formRef.current.isFieldValidating(['list', 0, 'name'])).toBeFalsy();

    // Old promise can not pollute the recreated row
    await act(async () => {
      validatorCalls[0].deferred.reject(new Error('stale error'));
      await timeout();
    });

    expect(formRef.current.getFieldError(['list', 0, 'name'])).toEqual([]);
    expect(container.querySelector('.errors li')).toBeFalsy();
    expect(container.querySelector('.validating')).toBeFalsy();
  });

  it('nested lists keep identities isolated per ancestor row', async () => {
    const validatorCalls: {
      user: StoreValue;
      phone: StoreValue;
      value: StoreValue;
      deferred: Deferred;
    }[] = [];
    const formRef = React.createRef<FormInstance>();

    const { container } = render(
      <Form
        ref={formRef}
        initialValues={{
          users: [
            {
              id: 'u1',
              phones: [
                { pid: 'p1', num: '111' },
                { pid: 'p2', num: '222' },
              ],
            },
            // Same inner key `p1` in another list is an independent identity
            { id: 'u2', phones: [{ pid: 'p1', num: '333' }] },
          ],
        }}
      >
        <List name="users" getRowKey={(user: any) => user.id}>
          {userFields =>
            userFields.map(userField => (
              <div className="user" key={userField.key}>
                <List name={[userField.name, 'phones']} getRowKey={(phone: any) => phone.pid}>
                  {phoneFields =>
                    phoneFields.map(phoneField => (
                      <InfoField
                        key={phoneField.key}
                        name={[phoneField.name, 'num']}
                        rules={[
                          {
                            validator: (_, value) => {
                              const deferred = createDeferred();
                              validatorCalls.push({
                                user: formRef.current.getFieldValue([
                                  'users',
                                  userField.name,
                                  'id',
                                ]),
                                phone: formRef.current.getFieldValue([
                                  'users',
                                  userField.name,
                                  'phones',
                                  phoneField.name,
                                  'pid',
                                ]),
                                value,
                                deferred,
                              });
                              return deferred.promise;
                            },
                          },
                        ]}
                      >
                        <Input />
                      </InfoField>
                    ))
                  }
                </List>
              </div>
            ))
          }
        </List>
      </Form>,
    );

    // Validate `u1.phones[0]` and `u2.phones[0]` (both inner key `p1`)
    await changeValue(getInput(container, 0), '111x');
    await changeValue(getInput(container, 2), '333x');
    expect(validatorCalls).toHaveLength(2);
    expect(validatorCalls[0].user).toBe('u1');
    expect(validatorCalls[0].phone).toBe('p1');
    expect(validatorCalls[1].user).toBe('u2');
    expect(validatorCalls[1].phone).toBe('p1');

    // `u2` row finishes with an error first
    await act(async () => {
      validatorCalls[1].deferred.reject(new Error('u2 num taken'));
      await timeout();
    });
    expect(formRef.current.getFieldError(['users', 1, 'phones', 0, 'num'])).toEqual([
      'u2 num taken',
    ]);

    // Reorder the outer list: `[u1, u2]` => `[u2, u1]`
    act(() => {
      formRef.current.setFieldValue('users', [
        { id: 'u2', phones: [{ pid: 'p1', num: '333x' }] },
        {
          id: 'u1',
          phones: [
            { pid: 'p1', num: '111x' },
            { pid: 'p2', num: '222' },
          ],
        },
      ]);
    });

    // No async rule is re-run for a pure reorder
    expect(validatorCalls).toHaveLength(2);

    // Values move with their rows
    expect(getInput(container, 0)).toHaveValue('333x');
    expect(getInput(container, 1)).toHaveValue('111x');
    expect(getInput(container, 2)).toHaveValue('222');

    // Inner state follows its own row instead of being swapped
    expect(formRef.current.getFieldError(['users', 0, 'phones', 0, 'num'])).toEqual([
      'u2 num taken',
    ]);
    expect(formRef.current.getFieldError(['users', 1, 'phones', 0, 'num'])).toEqual([]);
    expect(formRef.current.isFieldValidating(['users', 1, 'phones', 0, 'num'])).toBeTruthy();

    // In-flight validation of `u1.p1` lands on its new path
    await act(async () => {
      validatorCalls[0].deferred.reject(new Error('u1 num taken'));
      await timeout();
    });
    expect(formRef.current.getFieldError(['users', 1, 'phones', 0, 'num'])).toEqual([
      'u1 num taken',
    ]);
    expect(formRef.current.getFieldError(['users', 0, 'phones', 0, 'num'])).toEqual([
      'u2 num taken',
    ]);

    // Reorder the inner list of `u1`: error follows the inner identity
    act(() => {
      formRef.current.setFieldValue(
        ['users', 1, 'phones'],
        [
          { pid: 'p2', num: '222' },
          { pid: 'p1', num: '111x' },
        ],
      );
    });
    expect(formRef.current.getFieldError(['users', 1, 'phones', 1, 'num'])).toEqual([
      'u1 num taken',
    ]);
    expect(formRef.current.getFieldError(['users', 1, 'phones', 0, 'num'])).toEqual([]);
  });

  it('input focus follows the row identity on reorder', () => {
    const formRef = React.createRef<FormInstance>();
    const { container } = render(
      <Form
        ref={formRef}
        initialValues={{
          list: [
            { id: 'a', name: 'A' },
            { id: 'b', name: 'B' },
            { id: 'c', name: 'C' },
          ],
        }}
      >
        <List name="list" getRowKey={getRowKey}>
          {fields =>
            fields.map(field => (
              <Field key={field.key} name={[field.name, 'name']}>
                <Input />
              </Field>
            ))
          }
        </List>
      </Form>,
    );

    const inputB = getInput(container, 1);
    expect(inputB).toHaveValue('B');

    act(() => {
      inputB.focus();
    });
    expect(document.activeElement).toBe(inputB);

    // External reorder
    act(() => {
      formRef.current.setFieldValue('list', [
        { id: 'b', name: 'B' },
        { id: 'a', name: 'A' },
        { id: 'c', name: 'C' },
      ]);
    });

    // The focused input moves with its row and keeps focus
    expect(getInput(container, 0)).toBe(inputB);
    expect(document.activeElement).toBe(inputB);
    expect((document.activeElement as HTMLInputElement).value).toBe('B');
  });

  it('operations add/remove/move keep row identity', async () => {
    const validatorCalls: ValidateCall[] = [];
    let operations: ListOperations;
    const formRef = React.createRef<FormInstance>();

    const { container } = render(
      <Form
        ref={formRef}
        initialValues={{
          list: [
            { id: 'a', name: 'A' },
            { id: 'b', name: 'B' },
            { id: 'c', name: 'C' },
          ],
        }}
      >
        <List name="list" getRowKey={getRowKey}>
          {(fields, opts) => {
            operations = opts;
            return fields.map(field => (
              <div className="row" key={field.key}>
                <Field name={[field.name, 'id']}>
                  <input type="hidden" />
                </Field>
                <InfoField
                  name={[field.name, 'name']}
                  rules={[
                    {
                      validator: (_, value) => {
                        const deferred = createDeferred();
                        validatorCalls.push({
                          rowId: formRef.current.getFieldValue(['list', field.name, 'id']),
                          value,
                          deferred,
                        });
                        return deferred.promise;
                      },
                    },
                  ]}
                >
                  <Input data-key={field.key} />
                </InfoField>
              </div>
            ));
          }}
        </List>
      </Form>,
    );

    const keyOfInput = (index: number) =>
      getVisibleInputs(container)[index].getAttribute('data-key');

    // Make row `b` errored
    await changeValue(getVisibleInputs(container)[1], 'B1');
    expect(validatorCalls).toHaveLength(1);
    await act(async () => {
      validatorCalls[0].deferred.reject(new Error('err B'));
      await timeout();
    });
    expect(formRef.current.getFieldError(['list', 1, 'name'])).toEqual(['err B']);

    const keyB = keyOfInput(1);

    // Move row `b` to the top: error and key follow
    act(() => {
      operations.move(1, 0);
    });
    expect(keyOfInput(0)).toBe(keyB);
    expect(formRef.current.getFieldError(['list', 0, 'name'])).toEqual(['err B']);
    expect(formRef.current.getFieldsValue().list.map((row: Row) => row.id)).toEqual([
      'b',
      'a',
      'c',
    ]);
    // Pure move does not re-run the async rule
    expect(validatorCalls).toHaveLength(1);

    // Add a new row at the top
    act(() => {
      operations.add({ id: 'd', name: 'D' }, 0);
    });
    expect(getVisibleInputs(container)).toHaveLength(4);
    expect(formRef.current.getFieldError(['list', 1, 'name'])).toEqual(['err B']);
    expect(formRef.current.getFieldsValue().list.map((row: Row) => row.id)).toEqual([
      'd',
      'b',
      'a',
      'c',
    ]);

    // Remove row `a`: row `b` keeps its state
    act(() => {
      operations.remove(2);
    });
    expect(formRef.current.getFieldError(['list', 1, 'name'])).toEqual(['err B']);
    expect(formRef.current.getFieldsValue().list.map((row: Row) => row.id)).toEqual([
      'd',
      'b',
      'c',
    ]);

    // Remove row `b`: its state is released
    act(() => {
      operations.remove(1);
    });
    expect(formRef.current.getFieldError(['list', 0, 'name'])).toEqual([]);
    expect(formRef.current.getFieldError(['list', 1, 'name'])).toEqual([]);
    expect(container.querySelector('.errors li')).toBeFalsy();
    expect(formRef.current.getFieldsValue().list.map((row: Row) => row.id)).toEqual(['d', 'c']);
  });

  it('getFieldsValue and submit return values in the new order', async () => {
    const onFinish = jest.fn();
    const formRef = React.createRef<FormInstance>();

    const { container } = render(
      <Form
        ref={formRef}
        onFinish={onFinish}
        initialValues={{
          list: [
            { id: 'a', name: 'A' },
            { id: 'b', name: 'B' },
          ],
        }}
      >
        <List name="list" getRowKey={getRowKey}>
          {fields =>
            fields.map(field => (
              <div className="row" key={field.key}>
                <Field name={[field.name, 'id']}>
                  <input type="hidden" />
                </Field>
                <Field name={[field.name, 'name']}>
                  <Input />
                </Field>
              </div>
            ))
          }
        </List>
      </Form>,
    );

    act(() => {
      formRef.current.setFieldsValue({
        list: [
          { id: 'b', name: 'B' },
          { id: 'a', name: 'A' },
        ],
      });
    });

    expect(formRef.current.getFieldsValue()).toEqual({
      list: [
        { id: 'b', name: 'B' },
        { id: 'a', name: 'A' },
      ],
    });

    fireEvent.submit(container.querySelector('form'));
    await act(async () => {
      await timeout();
    });

    expect(onFinish).toHaveBeenCalledWith({
      list: [
        { id: 'b', name: 'B' },
        { id: 'a', name: 'A' },
      ],
    });
  });

  describe('row key validation', () => {
    let errorSpy: jest.SpyInstance;

    beforeEach(() => {
      errorSpy = jest.spyOn(console, 'error').mockImplementation(() => {});
    });

    afterEach(() => {
      errorSpy.mockRestore();
    });

    const renderList = (list: any[], rowKeyOf: (row: any) => any) =>
      render(
        <Form initialValues={{ list }}>
          <List name="list" getRowKey={rowKeyOf}>
            {fields =>
              fields.map(field => (
                <Field key={field.key} name={[field.name, 'name']}>
                  <Input data-key={field.key} />
                </Field>
              ))
            }
          </List>
        </Form>,
      );

    it('throws when the row key is missing', () => {
      expect(() => renderList([{ name: 'A' }], row => row.id)).toThrow(
        /Form\.List 'list' requires a row key/,
      );
    });

    it('throws when the row key is invalid', () => {
      expect(() => renderList([{ id: NaN, name: 'A' }], row => row.id)).toThrow(
        /a string or a finite number/,
      );
      expect(() => renderList([{ id: Infinity, name: 'A' }], row => row.id)).toThrow(
        /a string or a finite number/,
      );
      expect(() => renderList([{ id: {}, name: 'A' }], row => row.id)).toThrow(
        /a string or a finite number/,
      );
    });

    it('throws when row keys are duplicated', () => {
      expect(() =>
        renderList(
          [
            { id: 'a', name: 'A' },
            { id: 'a', name: 'A2' },
          ],
          row => row.id,
        ),
      ).toThrow(/duplicate row key/);
    });

    it('string and number keys are different identities', () => {
      // Same text but different types should not be treated as duplicates
      const { container } = renderList(
        [
          { id: '1', name: 'A' },
          { id: 1, name: 'B' },
        ],
        row => row.id,
      );
      expect(container.querySelectorAll('input')).toHaveLength(2);

      const key0 = getInput(container, 0).getAttribute('data-key');
      const key1 = getInput(container, 1).getAttribute('data-key');
      expect(key0).not.toBe(key1);
    });
  });

  it('without getRowKey keeps existing positional behavior', async () => {
    const formRef = React.createRef<FormInstance>();
    const { container } = render(
      <Form
        ref={formRef}
        initialValues={{
          list: [
            { id: 'a', name: 'A' },
            { id: 'b', name: 'B' },
          ],
        }}
      >
        <List name="list">
          {fields =>
            fields.map(field => (
              <Field key={field.key} name={[field.name, 'name']}>
                <Input data-key={field.key} />
              </Field>
            ))
          }
        </List>
      </Form>,
    );

    const key0 = getInput(container, 0).getAttribute('data-key');
    const key1 = getInput(container, 1).getAttribute('data-key');

    // Focus row `b`
    const inputB = getInput(container, 1);
    act(() => {
      inputB.focus();
    });
    expect(document.activeElement).toBe(inputB);

    // External reorder: keys stay positional
    act(() => {
      formRef.current.setFieldValue('list', [
        { id: 'b', name: 'B' },
        { id: 'a', name: 'A' },
      ]);
    });

    expect(getInput(container, 0).getAttribute('data-key')).toBe(key0);
    expect(getInput(container, 1).getAttribute('data-key')).toBe(key1);
    expect(getInput(container, 0)).toHaveValue('B');
    expect(getInput(container, 1)).toHaveValue('A');

    // Focus stays at the position instead of following row `b`
    expect(document.activeElement).toBe(inputB);
    expect(getInput(container, 1)).toBe(inputB);
    expect((document.activeElement as HTMLInputElement).value).toBe('A');
  });
});
