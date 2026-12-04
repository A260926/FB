import * as React from 'react';
import type { InternalNamePath, Store } from './interface';

export interface ListContextProps {
  getKey: (namePath: InternalNamePath) => [InternalNamePath[number], InternalNamePath];

  /**
   * @private Internal usage. Only exists when current or ancestor `Form.List`
   * is keyed by `getRowKey`.
   * Translate a `prevStore` based name path to the position of the same row
   * identity in `nextStore`. Returns `null` when the row no longer exists.
   */
  translatePath?: (
    namePath: InternalNamePath,
    prevStore: Store,
    nextStore: Store,
  ) => InternalNamePath | null;
}

const ListContext = React.createContext<ListContextProps | null>(null);

export default ListContext;
