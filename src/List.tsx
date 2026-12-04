import * as React from 'react';
import { warning } from '@rc-component/util';
import type {
  InternalNamePath,
  NamePath,
  Store,
  StoreValue,
  ValidatorRule,
  Meta,
  InternalFormInstance,
} from './interface';
import FieldContext from './FieldContext';
import Field from './Field';
import { move, getNamePath, getValue } from './utils/valueUtil';
import type { ListContextProps } from './ListContext';
import ListContext from './ListContext';

export interface ListField {
  name: number;
  key: number;
  isListField: boolean;
}

export interface ListOperations {
  add: (defaultValue?: StoreValue, index?: number) => void;
  remove: (index: number | number[]) => void;
  move: (from: number, to: number) => void;
}

/** Business identity of a list row. Must be a `string` or a finite `number`. */
export type ListRowKey = string | number;

export interface ListProps<Values = any> {
  name: NamePath<Values>;
  rules?: ValidatorRule[];
  validateTrigger?: string | string[] | false;
  initialValue?: any[];
  children?: (fields: ListField[], operations: ListOperations, meta: Meta) => React.ReactNode;

  /**
   * Derive the business identity of a row from its value.
   * Rows keeping the same identity reuse `field.key`, component instance and
   * field meta (touched / errors / warnings / validating) across
   * `add` / `remove` / `move` operations and external
   * `setFieldValue` / `setFieldsValue` updates, while `name` always stays the
   * current index. Identity is type sensitive: `string` and `number` keys are
   * different identities. Must return a `string` or a finite `number` which is
   * unique within the same list, otherwise an error is thrown.
   */
  getRowKey?: (value: StoreValue) => ListRowKey;

  /** @private Passed by Form.List props. Do not use since it will break by path check. */
  isListField?: boolean;
}

interface KeyManager {
  /** Internal keys aligned with current row indexes */
  keys: number[];
  id: number;
  /** Keyed list only: typed row key => internal key */
  keyMap: Map<string, number>;
}

/**
 * Row identity is type sensitive: `string` and `number` keys
 * are different identities even when they look the same.
 */
const toTypedRowKey = (rowKey: StoreValue): string | null => {
  if (typeof rowKey === 'string') {
    return `string:${rowKey}`;
  }
  if (typeof rowKey === 'number' && Number.isFinite(rowKey)) {
    return `number:${rowKey}`;
  }
  return null;
};

function List<Values = any>({
  name,
  initialValue,
  children,
  rules,
  validateTrigger,
  isListField,
  getRowKey,
}: ListProps<Values>) {
  const context = React.useContext(FieldContext);
  const wrapperListContext = React.useContext(ListContext);
  const keyRef = React.useRef<KeyManager>({ keys: [], id: 0, keyMap: new Map() });

  const keyManager = keyRef.current;

  const prefixName = React.useMemo<InternalNamePath>(() => {
    const parentPrefixName = getNamePath(context.prefixName) || [];
    return [...parentPrefixName, ...getNamePath(name)];
  }, [context.prefixName, name]);

  const fieldContext = React.useMemo<InternalFormInstance>(
    () => ({ ...context, prefixName }),
    [context, prefixName],
  );

  const listDesc = `'${prefixName.join(' > ')}'`;

  /**
   * Keyed list only: get typed row key of a row value.
   * Throws an explicit error when the key is missing or invalid.
   */
  const getTypedRowKey = (rowValue: StoreValue, index: number): string => {
    const rowKey = getRowKey(rowValue);

    if (rowKey === undefined || rowKey === null) {
      throw new Error(
        `Form.List ${listDesc} requires a row key but \`getRowKey\` returned \`${rowKey}\` for the row at index ${index}.`,
      );
    }

    const typedKey = toTypedRowKey(rowKey);

    if (typedKey === null) {
      throw new Error(
        `Form.List ${listDesc} requires \`getRowKey\` to return a string or a finite number as the row key, but got \`${String(
          rowKey,
        )}\` (${typeof rowKey}) for the row at index ${index}.`,
      );
    }

    return typedKey;
  };

  // List context
  const listContext = React.useMemo<ListContextProps>(() => {
    /**
     * Translate a `prevStore` based name path to the position of the same row
     * identity in `nextStore`. Ancestor keyed lists translate first so nested
     * lists stay isolated by ancestor row identity.
     */
    const translatePath =
      getRowKey || wrapperListContext?.translatePath
        ? (
            namePath: InternalNamePath,
            prevStore: Store,
            nextStore: Store,
          ): InternalNamePath | null => {
            const ancestorPath = wrapperListContext?.translatePath
              ? wrapperListContext.translatePath(namePath, prevStore, nextStore)
              : namePath;

            if (ancestorPath === null || !getRowKey) {
              return ancestorPath;
            }

            const len = prefixName.length;

            // Not a row sub path of current list
            if (namePath.length <= len) {
              return ancestorPath;
            }

            try {
              const rowIndex = namePath[len];
              const prevListValue = getValue(prevStore, prefixName);
              const nextListValue = getValue(nextStore, ancestorPath.slice(0, len));

              if (!Array.isArray(prevListValue) || !Array.isArray(nextListValue)) {
                return ancestorPath;
              }

              const typedKey = toTypedRowKey(getRowKey(prevListValue[rowIndex]));

              if (typedKey === null) {
                return ancestorPath;
              }

              let nextRowIndex = -1;
              for (let i = 0; i < nextListValue.length; i += 1) {
                if (toTypedRowKey(getRowKey(nextListValue[i])) === typedKey) {
                  nextRowIndex = i;
                  break;
                }
              }

              // Row of the identity is removed
              if (nextRowIndex === -1) {
                return null;
              }

              return [...ancestorPath.slice(0, len), nextRowIndex, ...ancestorPath.slice(len + 1)];
            } catch {
              // `getRowKey` may throw on a broken row value.
              // List render will report the explicit error.
              return ancestorPath;
            }
          }
        : undefined;

    return {
      getKey: (namePath: InternalNamePath) => {
        const len = prefixName.length;
        const pathName = namePath[len];
        return [keyManager.keys[pathName], namePath.slice(len + 1)];
      },
      translatePath,
    };
  }, [keyManager, prefixName, getRowKey, wrapperListContext]);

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
                  if (!getRowKey) {
                    keyManager.keys = [
                      ...keyManager.keys.slice(0, index),
                      keyManager.id,
                      ...keyManager.keys.slice(index),
                    ];
                  }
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
                  if (!getRowKey) {
                    keyManager.keys = [...keyManager.keys, keyManager.id];
                  }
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
                if (!getRowKey) {
                  keyManager.keys = keyManager.keys.filter(
                    (_, keysIndex) => !indexSet.has(keysIndex),
                  );
                }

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

                if (!getRowKey) {
                  keyManager.keys = move(keyManager.keys, from, to);
                }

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

            /**
             * Keyed list: align internal keys with row identities.
             * Identities missing from the current value are released, so a row
             * recreated with the same key always starts with a fresh field.
             */
            let keyedKeys: number[] | null = null;
            if (getRowKey) {
              const prevKeyMap = keyManager.keyMap;
              const nextKeyMap = new Map<string, number>();

              keyedKeys = (listValue as StoreValue[]).map((rowValue, index) => {
                const typedKey = getTypedRowKey(rowValue, index);

                if (nextKeyMap.has(typedKey)) {
                  throw new Error(
                    `Form.List ${listDesc} found duplicate row key \`${String(
                      getRowKey(rowValue),
                    )}\` at index ${index}. Row keys must be unique within the same list.`,
                  );
                }

                let key = prevKeyMap.get(typedKey);
                if (key === undefined) {
                  key = keyManager.id;
                  keyManager.id += 1;
                }
                nextKeyMap.set(typedKey, key);
                return key;
              });

              keyManager.keyMap = nextKeyMap;
              keyManager.keys = keyedKeys;
            }

            return children(
              (listValue as StoreValue[]).map((__, index): ListField => {
                let key = keyedKeys ? keyedKeys[index] : keyManager.keys[index];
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
