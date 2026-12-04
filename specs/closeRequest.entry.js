/* eslint-env mocha */
// Entry point for `npm run test:close-request`. The suite is self-contained
// (its own Karma config/webpack config) so it can drive the close-request
// flow in a browser without the coverage instrumented main suite.
import CloseRequestSpec from "./Modal.closeRequest.spec";

describe("CloseRequest", CloseRequestSpec);
