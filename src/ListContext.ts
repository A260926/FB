import * as React from 'react';
import type { InternalNamePath } from './interface';

export interface ListContextProps {
  getKey: (namePath: InternalNamePath) => [InternalNamePath[number], InternalNamePath];
  /**
   * Whether the owning `Form.List` is running with `getRowKey`.
   * Row fields under a keyed list keep their meta state bound to the
   * business identity instead of the positional index.
   */
  keyed?: boolean;
}

const ListContext = React.createContext<ListContextProps | null>(null);

export default ListContext;
