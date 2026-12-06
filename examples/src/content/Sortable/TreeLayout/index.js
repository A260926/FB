// eslint-disable-next-line import/no-unresolved
import {TreeSortable} from '@shopify/draggable';

const Classes = {
  collapsed: 'TreeLayoutNode--isCollapsed',
  toggle: 'TreeLayoutToggle',
};

export default function TreeLayout() {
  const container = document.querySelector('#TreeLayout .TreeLayout');

  if (!container) {
    return false;
  }

  const treeSortable = new TreeSortable(container, {
    handle: '[data-row]',
    mirror: {
      constrainDimensions: true,
    },
  });

  // tree:move fires before every actual candidate change and can be canceled:
  // treeSortable.on('tree:move', (event) => event.cancel());

  // The panel owns the expand buttons; TreeSortable only observes the result
  container.querySelectorAll('[data-node]').forEach((node) => {
    const toggle = node.querySelector(`.${Classes.toggle}`);

    if (!toggle) {
      return;
    }

    toggle.addEventListener('click', (event) => {
      event.stopPropagation();
      treeSortable.setExpanded(node, treeSortable.isCollapsed(node));
      node.classList.toggle(Classes.collapsed);
    });

    node.classList.toggle(Classes.collapsed, treeSortable.isCollapsed(node));
  });

  return treeSortable;
}
