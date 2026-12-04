// Tiny CSS loader for the standalone CollapseGroup browser-check bundle
// (webpack/group-demo.config.js). It embeds the raw CSS and injects it into
// the page at runtime, so the check build does not depend on the old
// css-loader/postcss combination under modern Node. The main example build
// (webpack/dev.config.js) keeps using style-loader + css-loader.
module.exports = function inlineCssLoader(source) {
  const css = JSON.stringify(source);
  return [
    `const css = ${css};`,
    'if (typeof document !== "undefined") {',
    '  const style = document.createElement("style");',
    '  style.setAttribute("data-group-demo-css", "");',
    '  style.textContent = css;',
    '  document.head.appendChild(style);',
    '}',
    'export default css;'
  ].join('\n');
};
