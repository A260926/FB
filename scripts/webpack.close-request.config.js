const path = require("path");
const defaultConfig = require("./defaultConfig");

module.exports = {
  ...defaultConfig,
  plugins: [],
  entry: path.resolve(__dirname, "../specs/closeRequest.browser.entry.js"),
  devtool: "inline-source-map",
  module: {
    ...defaultConfig.module,
    rules: [...defaultConfig.module.rules]
  }
};
