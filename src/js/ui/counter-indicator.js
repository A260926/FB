/** @type {import('./ui-element.js').UIElementData} UIElementData */
export const counterIndicator = {
  name: 'counter',
  order: 5,
  onInit: (counterElement, pswp) => {
    pswp.on('change', () => { // eslint-disable-line no-unused-vars
      const range = pswp.getVisiblePageRange();
      const first = range.start + 1;
      const last = range.end + 1;

      counterElement.innerText = (first === last ? String(first) : `${first}–${last}`)
                                  + pswp.options.indexIndicatorSep
                                  + pswp.getNumItems();
    });
  }
};
