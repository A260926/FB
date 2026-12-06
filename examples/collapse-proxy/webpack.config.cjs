const path = require('path');

const repoRoot = path.resolve(__dirname, '..', '..');

module.exports = {
  mode: 'development',
  entry: path.resolve(__dirname, 'app.js'),
  output: {
    path: path.resolve(__dirname, 'dist'),
    filename: 'app.js'
  },
  resolve: {
    mainFields: [ 'dev:module', 'module', 'main' ],
    modules: [
      path.join(repoRoot, 'node_modules'),
      repoRoot
    ]
  },
  module: {
    rules: [
      {
        test: /\.css$/,
        type: 'asset/source'
      }
    ]
  },
  devtool: 'eval-source-map'
};
