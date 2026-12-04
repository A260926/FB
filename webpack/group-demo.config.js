const {
  pathTo,
  plugins,
  loaders
} = require('./common');


// Minimal static build of the CollapseGroup demo used by
// test/browser-group-check.js. Output is loaded via file:// in headless Chrome,
// so React is bundled (no externals / network required). CSS is embedded by
// webpack/inline-css-loader.js to keep this check build independent of the
// legacy css-loader/postcss toolchain on modern Node.
module.exports = {
  mode: 'development',
  devtool: false,

  entry: [
    // NOTE: common.pathTo only forwards its first argument, so pass the full
    // relative path in one string (a directory would resolve to example/index.js).
    pathTo('example/group-demo-entry.js')
  ],
  output: {
    filename: 'bundle.js',
    path: pathTo('test/.browser-dist')
  },
  plugins: [
    plugins.html
  ],
  module: {
    rules: [
      loaders.babel,
      {
        test: /\.css$/,
        use: [pathTo('webpack/inline-css-loader.js')]
      }
    ]
  },
  stats: 'errors-warnings'
};
