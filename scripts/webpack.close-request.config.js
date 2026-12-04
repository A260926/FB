const path = require("path");
const defaultConfig = require("./defaultConfig");

// Webpack config for the dedicated `npm run test:close-request` browser
// suite. It reuses the repository's Babel/JSX setup and the
// `react-modal` -> `src` alias, but has its own entry so the focused
// two-modal close-request scenario can run without the coverage
// instrumentation used by the main Karma run.
module.exports = {
  ...defaultConfig,
  plugins: [],
  entry: path.resolve(__dirname, "../specs/closeRequest.entry.js"),
  output: {
    ...defaultConfig.output,
    // Webpack 4 defaults to md4 hashing, which OpenSSL 3 (Node 17+) refuses
    // without --openssl-legacy-provider. sha256 works on every supported Node.
    hashFunction: "sha256"
  },
  module: {
    ...defaultConfig.module,
    rules: [...defaultConfig.module.rules]
  }
};
