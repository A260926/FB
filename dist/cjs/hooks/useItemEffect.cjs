'use strict';

var useIsomorphicLayoutEffect = require('./useIsomorphicLayoutEffect.cjs');

const useItemEffect = (isDisabled, itemRef, updateItems, focusRef) => {
  useIsomorphicLayoutEffect.useLayoutEffect(() => {
    if (process.env.NODE_ENV !== 'production' && !updateItems) {
      throw new Error(`[React-Menu] This menu item or submenu should be rendered under a menu: ${itemRef.current.outerHTML}`);
    }
    if (isDisabled) return;
    const item = itemRef.current;
    updateItems(item, true, focusRef && focusRef.current);
    return () => {
      updateItems(item);
    };
  }, [isDisabled, itemRef, updateItems, focusRef]);
};

exports.useItemEffect = useItemEffect;
