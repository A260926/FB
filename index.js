'use strict'

var Registry = require('./lib/registry')
var Server = require('./lib/mdns-server')
var Browser = require('./lib/browser')

module.exports = Bonjour

function Bonjour (opts) {
  if (!(this instanceof Bonjour)) return new Bonjour(opts)
  this._server = new Server(opts)
  this._registry = new Registry(this._server)
  // Every browser created through this instance, so destroy() can terminate
  // all subscriptions - including ones that were paused with stop().
  this._browsers = []
  this._destroyed = false
}

Bonjour.prototype.publish = function (opts) {
  return this._registry.publish(opts)
}

Bonjour.prototype.unpublishAll = function (cb) {
  this._registry.unpublishAll(cb)
}

Bonjour.prototype.find = function (opts, onup) {
  if (this._destroyed) throw new Error('Bonjour instance has been destroyed')
  var browser = new Browser(this._server.mdns, opts, onup)
  this._browsers.push(browser)
  return browser
}

Bonjour.prototype.findOne = function (opts, cb) {
  if (this._destroyed) throw new Error('Bonjour instance has been destroyed')
  var browser = new Browser(this._server.mdns, opts)
  this._browsers.push(browser)
  browser.once('up', function (service) {
    browser.stop()
    // The one-shot subscription is complete: release the abort listener so a
    // later abort of the signal cannot touch this finished browser (or any
    // other subscription sharing the signal).
    browser._detachSignal()
    if (cb) cb(service)
  })
  return browser
}

Bonjour.prototype.destroy = function () {
  // Destroying twice must be a safe no-op.
  if (this._destroyed) return
  this._destroyed = true

  // Terminate every browser this instance created, including paused ones:
  // detach their response and signal listeners and make start/update inert.
  this._browsers.forEach(function (browser) {
    browser._terminate()
  })
  this._browsers = []

  this._registry.destroy()
  this._server.mdns.destroy()
}
