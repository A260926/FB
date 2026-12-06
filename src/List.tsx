import * as React from 'react';
import { warning } from '@rc-component/util';
import type {
  InternalNamePath,
  NamePath,
  StoreValue,
  ValidatorRule,
  Meta,
  InternalFormInstance,
} from './interface';
import FieldContext from './FieldContext';
import Field from './Field';
import { move, getNamePath } from './utils/valueUtil';
import { resolveRowIdentities, type RowIdentity, type RowKey } from './utils/rowKeyUtil';
import type { ListContextProps } from './ListContext';
import ListContext from './ListContext';

export interface ListField {
  name: number;
  key: number;
  isListField: boolean;
  /**
   * The business identity returned by `getRowKey` when keyed mode is enabled.
   * `key` stays the stable React key managed by the List.
   */
  rowKey?: RowKey;
}

export interface ListOperations {
  add: (defaultValue?: StoreValue, index?: number) => void;
  remove: (index: number | number[]) => void;
  move: (from: number, to: number) => void;
}

export interface ListProps<Values = any> {
  name: NamePath<Values>;
  rules?: ValidatorRule[];
  validateTrigger?: string | string[] | false;
  initialValue?: any[];
  children?: (fields: ListField[], operations: ListOperations, meta: Meta) => React.ReactNode;

  /**
   * Provide a stable business identity for each row from its value, e.g.
   * `row => row.id`. The returned key must be a `string` or a finite
   * `number` and unique within the same List (keys are distinguished by
   * type, so `'1'` and `1` are different rows).
   *
   * When enabled, rows sharing the same identity reuse the same field key,
   * component instance and field meta (touched / errors / warnings /
   * validating) across `add`, `remove`, `move` and external value replacement
   * (`setFieldValue` / `setFieldsValue`). `name` always remains the current
   * numeric index. When omitted, List keeps its original positional key
   * behavior.
   */
  getRowKey?: (value: StoreValue) => RowKey;

  /** @private Passed by Form.List props. Do not use since it will break by path check. */
  isListField?: boolean;
}

interface KeyManager {
  /** Legacy mode: stable numeric keys aligned with row positions. */
  keys: number[];
  id: number;
  /** Keyed mode: type-discriminated identity token -> stable numeric React key. */
  rowKeyMap: Map<string, number>;
  rowId: number;
  /** Latest resolved identities, indexed by current row position. */
  rowIdentities: RowIdentity[] | null;
}

function List<Values = any>({
  name,
  initialValue,
  children,
  rules,
  validateTrigger,
  getRowKey,
  isListField,
}: ListProps<Values>) {
  const context = React.useContext(FieldContext);
  const wrapperListContext = React.useContext(ListContext);
  const keyRef = React.useRef<KeyManager>(null as unknown as KeyManager);

  if (!keyRef.current) {
    keyRef.current = {
      keys: [],
      id: 0,
      rowKeyMap: new Map<string, number>(),
      rowId: 0,
      rowIdentities: null,
    };
  }

  const keyManager = keyRef.current;

  const prefixName = React.useMemo<InternalNamePath>(() => {
    const parentPrefixName = getNamePath(context.prefixName) || [];
    return [...parentPrefixName, ...getNamePath(name)];
  }, [context.prefixName, name]);

  const fieldContext = React.useMemo<InternalFormInstance>(
    () => ({ ...context, prefixName }),
    [context, prefixName],
  );

  // List context
  const listContext = React.useMemo<ListContextProps>(
    () => ({
      keyed: !!getRowKey,
      getKey: (namePath: InternalNamePath) => {
        const len = prefixName.length;
        const pathName = namePath[len] as number;

        // Keyed mode: resolve the stable key through the row identity at
        // the given current position.
        if (getRowKey && keyManager.rowIdentities) {
          const identity = keyManager.rowIdentities[pathName];
          if (identity) {
            return [keyManager.rowKeyMap.get(identity.token) ?? pathName, namePath.slice(len + 1)];
          }
        }

        return [keyManager.keys[pathName], namePath.slice(len + 1)];
      },
    }),
    [keyManager, prefixName, getRowKey],
  );

  // User should not pass `children` as other type.
  if (typeof children !== 'function') {
    warning(false, 'Form.List only accepts function as children.');
    return null;
  }

  const shouldUpdate = (prevValue: StoreValue, nextValue: StoreValue, { source }) => {
    if (source === 'internal') {
      return false;
    }
    return prevValue !== nextValue;
  };

  return (
    <ListContext.Provider value={listContext}>
      <FieldContext.Provider value={fieldContext}>
        <Field
          name={[]}
          shouldUpdate={shouldUpdate}
          rules={rules}
          validateTrigger={validateTrigger}
          initialValue={initialValue}
          isList
          isListField={isListField ?? !!wrapperListContext}
        >
          {({ value = [], onChange }, meta) => {
            const { getFieldValue } = context;
            const getNewValue = () => {
              const values = getFieldValue(prefixName || []) as StoreValue[];
              return values || [];
            };
            /**
             * Always get latest value in case user update fields by `form` api.
             */
            const operations: ListOperations = {
              add: (defaultValue, index?: number) => {
                // Mapping keys
                const newValue = getNewValue();

                if (index >= 0 && index <= newValue.length) {
                  keyManager.keys = [
                    ...keyManager.keys.slice(0, index),
                    keyManager.id,
                    ...keyManager.keys.slice(index),
                  ];
                  onChange([...newValue.slice(0, index), defaultValue, ...newValue.slice(index)]);
                } else {
                  if (
                    process.env.NODE_ENV !== 'production' &&
                    (index < 0 || index > newValue.length)
                  ) {
                    warning(
                      false,
                      'The second parameter of the add function should be a valid positive number.',
                    );
                  }
                  keyManager.keys = [...keyManager.keys, keyManager.id];
                  onChange([...newValue, defaultValue]);
                }
                keyManager.id += 1;
              },
              remove: (index: number | number[]) => {
                const newValue = getNewValue();
                const indexSet = new Set(Array.isArray(index) ? index : [index]);

                if (indexSet.size <= 0) {
                  return;
                }
                keyManager.keys = keyManager.keys.filter(
                  (_, keysIndex) => !indexSet.has(keysIndex),
                );

                // Trigger store change
                onChange(newValue.filter((_, valueIndex) => !indexSet.has(valueIndex)));
              },
              move(from: number, to: number) {
                if (from === to) {
                  return;
                }
                const newValue = getNewValue();

                // Do not handle out of range
                if (from < 0 || from >= newValue.length || to < 0 || to >= newValue.length) {
                  return;
                }

                keyManager.keys = move(keyManager.keys, from, to);

                // Trigger store change
                onChange(move(newValue, from, to));
              },
            };

            let listValue = value || [];
            if (!Array.isArray(listValue)) {
              listValue = [];

              if (process.env.NODE_ENV !== 'production') {
                warning(
                  false,
                  `Current value of '${prefixName.join(' > ')}' is not an array type.`,
                );
              }
            }

            const rowValues = listValue as StoreValue[];

            // Keyed mode derives every row key from its business identity on
            // every render, so add/remove/move and external replacement all
            // converge on the same identity -> stable key mapping.
            let rowIdentities: RowIdentity[] | null = null;
            if (getRowKey) {
              rowIdentities = resolveRowIdentities(rowValues, getRowKey, prefixName);
              keyManager.rowIdentities = rowIdentities;

              // Release identities that no longer exist in this list.
              const currentTokens = new Set(rowIdentities.map(identity => identity.token));
              keyManager.rowKeyMap.forEach((_stableKey, token) => {
                if (!currentTokens.has(token)) {
                  keyManager.rowKeyMap.delete(token);
                }
              });
            } else {
              keyManager.rowIdentities = null;
            }

            return children(
              rowValues.map((rowValue, index): ListField => {
                if (getRowKey && rowIdentities) {
                  const identity = rowIdentities[index];
                  let rowKey = keyManager.rowKeyMap.get(identity.token);
                  if (rowKey === undefined) {
                    rowKey = keyManager.rowId;
                    keyManager.rowId += 1;
                    keyManager.rowKeyMap.set(identity.token, rowKey);
                  }

                  return {
                    name: index,
                    key: rowKey,
                    isListField: true,
                    rowKey: identity.raw,
                  };
                }

                let key = keyManager.keys[index];
                if (key === undefined) {
                  keyManager.keys[index] = keyManager.id;
                  key = keyManager.keys[index];
                  keyManager.id += 1;
                }

                return {
                  name: index,
                  key,
                  isListField: true,
                };
              }),
              operations,
              meta,
            );
          }}
        </Field>
      </FieldContext.Provider>
    </ListContext.Provider>
  );
}

export default List;
