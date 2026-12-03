module.exports = {
  rootDir: '..',
  testMatch: ['<rootDir>/test/**/*.test.js'],
  testEnvironment: 'jest-environment-jsdom-fourteen',
  testTimeout: 30000,
  globals: {__DEV__: true},
  setupFiles: ['dotenv/config'],
  setupFilesAfterEnv: ['<rootDir>/test/setup.js'],
};
