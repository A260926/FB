![Async Logo](https://raw.githubusercontent.com/caolan/async/master/logo/async-logo_readme.jpg)

![Github Actions CI status](https://github.com/caolan/async/actions/workflows/ci.yml/badge.svg)
[![NPM version](https://img.shields.io/npm/v/async.svg)](https://www.npmjs.com/package/async)
[![Coverage Status](https://coveralls.io/repos/caolan/async/badge.svg?branch=master)](https://coveralls.io/r/caolan/async?branch=master)
[![Join the chat at https://gitter.im/caolan/async](https://badges.gitter.im/Join%20Chat.svg)](https://gitter.im/caolan/async?utm_source=badge&utm_medium=badge&utm_campaign=pr-badge&utm_content=badge)
[![jsDelivr Hits](https://data.jsdelivr.com/v1/package/npm/async/badge?style=rounded)](https://www.jsdelivr.com/package/npm/async)

<!--
|Linux|Windows|MacOS|
|-|-|-|
|[![Linux Build Status](https://dev.azure.com/caolanmcmahon/async/_apis/build/status/caolan.async?branchName=master&jobName=Linux&configuration=Linux%20node_10_x)](https://dev.azure.com/caolanmcmahon/async/_build/latest?definitionId=1&branchName=master) | [![Windows Build Status](https://dev.azure.com/caolanmcmahon/async/_apis/build/status/caolan.async?branchName=master&jobName=Windows&configuration=Windows%20node_10_x)](https://dev.azure.com/caolanmcmahon/async/_build/latest?definitionId=1&branchName=master) | [![MacOS Build Status](https://dev.azure.com/caolanmcmahon/async/_apis/build/status/caolan.async?branchName=master&jobName=OSX&configuration=OSX%20node_10_x)](https://dev.azure.com/caolanmcmahon/async/_build/latest?definitionId=1&branchName=master)| -->

Async is a utility module which provides straight-forward, powerful functions for working with [asynchronous JavaScript](http://caolan.github.io/async/v3/global.html). Although originally designed for use with [Node.js](https://nodejs.org/) and installable via `npm i async`, it can also be used directly in the browser.  An ESM/MJS version is included in the main `async` package that should automatically be used with compatible bundlers such as Webpack and Rollup.

A pure ESM version of Async is available as [`async-es`](https://www.npmjs.com/package/async-es).

For Documentation, visit <https://caolan.github.io/async/>

*For Async v1.5.x documentation, go [HERE](https://github.com/caolan/async/blob/v1.5.2/README.md)*


```javascript
// for use with Node-style callbacks...
var async = require("async");

var obj = {dev: "/dev.json", test: "/test.json", prod: "/prod.json"};
var configs = {};

async.forEachOf(obj, (value, key, callback) => {
    fs.readFile(__dirname + value, "utf8", (err, data) => {
        if (err) return callback(err);
        try {
            configs[key] = JSON.parse(data);
        } catch (e) {
            return callback(e);
        }
        callback();
    });
}, err => {
    if (err) console.error(err.message);
    // configs is now a map of JSON data
    doSomethingWith(configs);
});
```

```javascript
var async = require("async");

// ...or ES2017 async functions
async.mapLimit(urls, 5, async function(url) {
    const response = await fetch(url)
    return response.body
}, (err, results) => {
    if (err) throw err
    // results is now an array of the response bodies
    console.log(results)
})
```

## `priorityAuto(tasks, concurrency)` (offline preview scheduler)

A dependency scheduler for checkpointed async-generator tasks, built on the
stable `priorityQueue` heap and the shared queue lifecycle. Tasks are an
object in declaration order:

```js
import priorityAuto from "./lib/priorityAuto.js";

const { done, setPriority, cancel } = priorityAuto({
  loadAssets: {
    deps: [],
    priority: 5,                 // smaller runs first
    async *run() {
      yield "checkpoint";        // pausable checkpoint; continuation is requeued
      return { assets: ["a.css"] }; // only the final return value is a result
    }
  },
  render: {
    deps: ["loadAssets"],        // starts only after every dep succeeded
    priority: 2,
    async *run(results) {
      return "rendered " + results.loadAssets.assets.length;
    }
  }
}, 1); // max concurrent iterator.next() / iterator.return() operations

setPriority("render", 0); // re-sorts queued (and future) segments immediately
cancel("loadAssets");    // cancels the task and all transitive successors

const { results, cancelled, errors } = await done;
// results / errors are keyed by task id (errors keep the original exception);
// cancelled is the cancelled ids in declaration order.
```

Priority changes take effect at the next checkpoint without preempting an
in-flight `next()`; a cancelled started generator gets one `return()` call and
its `finally` is awaited before its slot is released. See
[`examples/priority-auto.example.mjs`](examples/priority-auto.example.mjs)
for a runnable walkthrough and
[`test/priority-auto.test.mjs`](test/priority-auto.test.mjs) for controlled
interleaving coverage.
