/*eslint-env node*/

const path = require('path');
const HtmlWebpackPlugin = require('html-webpack-plugin');
require('webpack-dev-server');

const root = path.resolve(__dirname, '../..');

module.exports = {
  mode: 'development',
  entry: path.resolve(__dirname, 'demo.ts'),
  devtool: 'eval-source-map',
  resolve: {
    extensions: ['.ts', '.js'],
    extensionAlias: {
      '.js': ['.ts', '.js'],
    },
  },
  module: {
    rules: [
      {
        test: /\.ts$/,
        include: [path.resolve(root, 'src'), __dirname],
        use: ['babel-loader'],
      },
      {
        test: /\.css$/,
        use: ['style-loader', 'css-loader'],
      },
      {
        test: /\.styl$/,
        include: path.resolve(root, 'src/assets'),
        use: ['style-loader', 'css-loader', 'stylus-loader'],
      },
    ],
  },
  plugins: [
    new HtmlWebpackPlugin({
      template: path.resolve(__dirname, 'index.html'),
      inject: 'body',
    }),
  ],
  devServer: {
    port: process.env.DEMO_PORT || 9082,
    hot: false,
    allowedHosts: 'all',
    client: {
      overlay: false,
    },
  },
  stats: 'minimal',
};
