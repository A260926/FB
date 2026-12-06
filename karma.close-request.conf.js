const base = require("./karma.conf");
const webpackConfig = require("./scripts/webpack.close-request.config");

module.exports = function(config) {
  base(config);

  config.set({
    // Only the asynchronous close-request browser suite: two simultaneously
    // open modals, a controllable confirmation promise and a close timer.
    preprocessors: {
      "./src/*.js": ["coverage"],
      "./src/**/*.js": ["coverage"],
      "./specs/closeRequest.browser.entry.js": ["webpack", "sourcemap"]
    },

    files: ["./specs/closeRequest.browser.entry.js"],
    webpack: webpackConfig,

    reporters: ["mocha"],
    mochaReporter: { showDiff: true },

    // The headless browser must be able to bind Karma's local port. Allow
    // overriding the list with the standard KARMA_BROWSERS variable.
    browsers: process.env.KARMA_BROWSERS
      ? process.env.KARMA_BROWSERS.split(",")
      : ["ChromeHeadless"],

    singleRun: true,
    autoWatch: false
  });
};
