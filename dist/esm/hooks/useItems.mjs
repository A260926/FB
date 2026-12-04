import { useState, useRef, useCallback } from 'react';
import { noScrollFocus, HoverActionTypes } from '../utils/constants.mjs';
import { indexOfNode } from '../utils/utils.mjs';

const useItems = (menuRef, recoveryLevel) => {
  const [hoverItem, setHoverItemState] = useState();
  const stateRef = useRef({
    items: [],
    hoverIndex: -1,
    sorted: false,
    focusMap: new WeakMap()
  });
  const mutableState = stateRef.current;
  const hoverItemRef = useRef();
  const setHoverItem = useCallback(item => {
    if (typeof item === 'function') {
      const nextItem = item(hoverItemRef.current);
      hoverItemRef.current = nextItem;
      setHoverItemState(item);
    } else {
      hoverItemRef.current = item;
      setHoverItemState(item);
    }
    if (recoveryLevel) recoveryLevel.hoverEntry = hoverItemRef.current;
  }, [recoveryLevel]);
  const updateItems = useCallback((item, isMounted, focusElement) => {
    const {
      items
    } = mutableState;
    if (!item) {
      mutableState.items = [];
    } else if (isMounted) {
      items.push(item);
      mutableState.focusMap.set(item, focusElement || item);
    } else {
      const index = items.indexOf(item);
      if (index > -1) {
        items.splice(index, 1);
        mutableState.focusMap.delete(item);
        if (recoveryLevel) {
          recoveryLevel.recordLoss(item);
        } else if (item.contains(document.activeElement)) {
          menuRef.current.focus(noScrollFocus);
          setHoverItem();
        }
      }
    }
    mutableState.hoverIndex = -1;
    mutableState.sorted = false;
  }, [mutableState, menuRef, recoveryLevel, setHoverItem]);
  const dispatch = useCallback((actionType, item, nextIndex) => {
    const {
      items,
      hoverIndex
    } = mutableState;
    const sortItems = () => {
      if (mutableState.sorted) return;
      const orderedNodes = menuRef.current.querySelectorAll('.szh-menu__item');
      items.sort((a, b) => indexOfNode(orderedNodes, a) - indexOfNode(orderedNodes, b));
      mutableState.sorted = true;
    };
    let index = -1,
      newItem = undefined;
    switch (actionType) {
      case HoverActionTypes.RESET:
        break;
      case HoverActionTypes.SET:
        newItem = item;
        break;
      case HoverActionTypes.UNSET:
        newItem = prevItem => prevItem === item ? undefined : prevItem;
        break;
      case HoverActionTypes.FIRST:
        sortItems();
        index = 0;
        newItem = items[index];
        break;
      case HoverActionTypes.LAST:
        sortItems();
        index = items.length - 1;
        newItem = items[index];
        break;
      case HoverActionTypes.SET_INDEX:
        sortItems();
        index = nextIndex;
        newItem = items[index];
        break;
      case HoverActionTypes.INCREASE:
        sortItems();
        index = hoverIndex;
        if (index < 0) index = items.indexOf(item);
        index++;
        if (index >= items.length) index = 0;
        newItem = items[index];
        break;
      case HoverActionTypes.DECREASE:
        sortItems();
        index = hoverIndex;
        if (index < 0) index = items.indexOf(item);
        index--;
        if (index < 0) index = items.length - 1;
        newItem = items[index];
        break;
      default:
        if (process.env.NODE_ENV !== 'production') throw new Error(`[React-Menu] Unknown hover action type: ${actionType}`);
    }
    if (!newItem) index = -1;
    setHoverItem(newItem);
    mutableState.hoverIndex = index;
  }, [menuRef, mutableState, setHoverItem]);
  return {
    hoverItem,
    dispatch,
    updateItems,
    stateRef
  };
};

export { useItems };
