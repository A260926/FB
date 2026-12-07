// Webpack build/serve for the Constraints Lab interactive example.
// Run:
//   npm run constraints-lab:build   -> bundle into constraints-lab/dist
//   npm run constraints-lab:serve  -> dev server on http://localhost:3100
const path = require('path');
const HtmlWebpackPlugin = require('html-webpack-plugin');

const labDir = __dirname;
const repoRoot = path.resolve(labDir, '..');

module.exports = {
    mode: 'development',
    entry: [
        path.resolve(labDir, 'demo.css'),
        path.resolve(repoRoot, 'src/less/goldenlayout-base.less'),
        path.resolve(repoRoot, 'src/less/themes/goldenlayout-light-theme.less'),
        path.resolve(labDir, 'demo.ts'),
    ],
    output: {
        filename: '[name].bundle.js',
        path: path.resolve(labDir, 'dist'),
        clean: true,
    },
    devtool: 'cheap-module-source-map',
    resolve: {
        extensions: ['.ts', '.tsx', '.js', '.json'],
    },
    module: {
        rules: [
            {
                test: /\.tsx?$/,
                use: {
                    loader: 'ts-loader',
                    options: {
                        configFile: path.resolve(labDir, 'tsconfig.json'),
                    },
                },
                exclude: /node_modules/,
            },
            {
                test: /\.css$/,
                use: ['style-loader', 'css-loader'],
            },
            {
                test: /\.less$/,
                use: ['style-loader', 'css-loader', 'less-loader'],
            },
            {
                test: /\.(png|jpe?g|gif|svg)$/,
                type: 'asset/resource',
            },
        ],
    },
    plugins: [
        new HtmlWebpackPlugin({
            template: path.resolve(labDir, 'index.html'),
        }),
    ],
    devServer: {
        port: 3100,
        static: {
            directory: path.resolve(labDir, 'dist'),
        },
        devMiddleware: {
            writeToDisk: true,
        },
    },
};
