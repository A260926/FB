// Dedicated browser runner for the asynchronous close-request feature
// (`beforeRequestClose` + `Modal#requestClose`). Run with:
//
//   npm run test:close-request
//
// It drives the real built React component in ChromeHeadless with two
// simultaneously open modals, controllable confirmation promises and close
// timers. The upstream suite (`npm test`) keeps using karma.conf.js.
module.exports = function(config) {
  config.set({
    frameworks: ["mocha"],

    preprocessors: {
      "./specs/closeRequest.entry.js": ["webpack"]
    },

    files: ["./specs/closeRequest.entry.js"],

    webpack: require("./scripts/webpack.close-request.config"),

    webpackMiddleware: { stats: "errors-only" },

    reporters: ["mocha"],

    mochaReporter: { showDiff: true },

    // Mocha's default 2s timeout is too tight for the timer-driven
    // close-animation scenarios in this suite.
    mocha: { timeout: 15000 },

    port: 9877,

    colors: true,

    logLevel: config.LOG_INFO,

    autoWatch: false,

    singleRun: true,

    browsers: ["ChromeHeadlessNoSandbox"],

    customLaunchers: {
      // `--no-sandbox` keeps the launcher working in container/CI and
      // locked-down host environments; the base ChromeHeadless launcher
      // already supplies `--headless`, `--disable-gpu` and a temp profile.
      ChromeHeadlessNoSandbox: {
        base: "ChromeHeadless",
        flags: ["--no-sandbox", "--disable-dev-shm-usage"]
      }
    },

    // Increase timeouts to prevent disconnected tests on slow CI machines.
    captureTimeout: 4 * 60 * 1000,
    browserNoActivityTimeout: 60 * 1000
  });
};
