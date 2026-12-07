'use strict'

var util = require('util')
var EventEmitter = require('events').EventEmitter
var serviceName = require('multicast-dns-service-types')
var dnsEqual = require('dns-equal')
var dnsTxt = require('dns-txt')

var TLD = '.local'
var WILDCARD = '_services._dns-sd._udp' + TLD

module.exports = Browser

util.inherits(Browser, EventEmitter)

/**
 * Start a browser
 *
 * The browser listens for services by querying for PTR records of a given
 * type, protocol and domain, e.g. _http._tcp.local.
 *
 * If no type is given, a wild card search is performed.
 *
 * An internal list of online services is kept which starts out empty. When
 * ever a new service is discovered, it's added to the list and an "up" event
 * is emitted with that service. When it's discovered that the service is no
 * longer available, it is removed from the list and a "down" event is emitted
 * with that service.
 *
 * An optional `opts.signal` (a Node `AbortSignal`) cancels the subscription
 * permanently. Aborting removes the response listener from the shared mdns
 * instance and the abort listener from the signal, keeps the already
 * delivered `services` snapshot and does not emit any "down" events. Once
 * cancelled, `start()` and `update()` are no-ops and no further events are
 * emitted. A signal that is already aborted produces a terminated browser
 * that never queries, never registers a response listener and never invokes
 * user callbacks.
 */
function Browser (mdns, opts, onup) {
  if (typeof opts === 'function') return new Browser(mdns, null, opts)

  EventEmitter.call(this)

  opts = opts || {}

  this._mdns = mdns
  this._signal = opts.signal || null
  this._onresponse = null
  this._onabort = null
  // `_terminated` is the permanent cancellation state, set either by an
  // aborted signal or by the owning Bonjour instance being destroyed.
  this._terminated = false
  this._serviceMap = {}
  this._txt = dnsTxt(opts.txt)

  if (!opts.type) {
    this._name = WILDCARD
    this._wildcard = true
  } else {
    this._name = serviceName.stringify(opts.type, opts.protocol || 'tcp') + TLD
    if (opts.name) this._name = opts.name + '.' + this._name
    this._wildcard = false
  }

  this.services = []

  if (onup) this.on('up', onup)

  if (this._signal) {
    if (this._signal.aborted) {
      // The subscription is cancelled before it ever starts: return a
      // terminated browser without touching the transport or the signal.
      this._terminated = true
      return
    }
    this._onabort = this._onSignalAbort.bind(this)
    this._signal.addEventListener('abort', this._onabort)
  }

  this.start()
}

Browser.prototype.start = function () {
  if (this._terminated) return
  if (this._onresponse) return

  var self = this

  // List of names for the browser to listen for. In a normal search this will
  // be the primary name stored on the browser. In case of a wildcard search
  // the names will be determined at runtime as responses come in.
  var nameMap = {}
  if (!this._wildcard) nameMap[this._name] = true

  var handler = function (packet, rinfo) {
    // A response round can be interrupted reentrantly: a user callback for the
    // event currently being dispatched may abort the signal, call stop() and
    // start() again, or destroy the owning Bonjour instance. In all those
    // cases this closure belongs to an old round and must not touch the
    // cache, emit further events or issue queries for the remainder of the
    // packet. The event currently being dispatched still runs to completion
    // through EventEmitter's listener order; only subsequent records are
    // blocked.
    if (!self._roundAlive(handler)) return

    if (self._wildcard) {
      var answers = packet.answers
      for (var a = 0; a < answers.length; a++) {
        if (!self._roundAlive(handler)) return
        var answer = answers[a]
        if (answer.type !== 'PTR' || answer.name !== self._name || answer.name in nameMap) continue
        nameMap[answer.data] = true
        self._query(answer.data, 'PTR')
      }
    }

    var names = Object.keys(nameMap)
    for (var n = 0; n < names.length; n++) {
      if (!self._roundAlive(handler)) return
      var name = names[n]

      // unregister all services shutting down
      var goodbyeNames = goodbyes(name, packet)
      for (var g = 0; g < goodbyeNames.length; g++) {
        if (!self._roundAlive(handler)) return
        self._removeService(goodbyeNames[g])
      }

      // register all new services
      var matches = buildServicesFor(name, packet, self._txt, rinfo)
      if (matches.length === 0) continue

      for (var m = 0; m < matches.length; m++) {
        if (!self._roundAlive(handler)) return
        var service = matches[m]
        if (self._serviceMap[service.fqdn]) continue // ignore already registered services
        self._addService(service)
      }
    }
  }

  this._onresponse = handler
  this._mdns.on('response', handler)
  this.update()
}

Browser.prototype.stop = function () {
  if (!this._onresponse) return

  this._mdns.removeListener('response', this._onresponse)
  this._onresponse = null
}

Browser.prototype.update = function () {
  // A terminated browser never queries again, even if update() is called
  // directly after cancellation or destruction.
  if (this._terminated) return
  this._mdns.query(this._name, 'PTR')
}

// Issue a query through the shared mdns transport. All browser-originated
// queries go through this so a cancelled round cannot send after interruption.
Browser.prototype._query = function (name, type) {
  if (this._terminated) return
  this._mdns.query(name, type)
}

// A response round is alive only while its own handler is still the
// registered response listener and the browser has not been terminated.
// Replacing the handler via stop()/start() or clearing it via cancellation
// therefore invalidates the in-flight round without needing a generation
// counter.
Browser.prototype._roundAlive = function (handler) {
  return !this._terminated && this._onresponse === handler
}

Browser.prototype._onSignalAbort = function () {
  this._terminate()
}

// Permanently cancel this subscription: detach the transport listener and
// the signal listener. The services snapshot is intentionally left intact
// and no down events are synthesized.
Browser.prototype._terminate = function () {
  if (this._terminated) return
  this._terminated = true
  this.stop()
  this._detachSignal()
}

// Remove the abort listener registered on the optional signal. Called by
// _terminate() and by findOne once its first service has been delivered, so
// a completed subscription leaves no listeners behind.
Browser.prototype._detachSignal = function () {
  if (this._signal && this._onabort) {
    this._signal.removeEventListener('abort', this._onabort)
  }
  this._onabort = null
}

Browser.prototype._addService = function (service) {
  this.services.push(service)
  this._serviceMap[service.fqdn] = true
  this.emit('up', service)
}

Browser.prototype._removeService = function (fqdn) {
  var service, index
  this.services.some(function (s, i) {
    if (dnsEqual(s.fqdn, fqdn)) {
      service = s
      index = i
      return true
    }
  })
  if (!service) return
  this.services.splice(index, 1)
  delete this._serviceMap[fqdn]
  this.emit('down', service)
}

// PTR records with a TTL of 0 is considered a "goodbye" announcement. I.e. a
// DNS response broadcasted when a service shuts down in order to let the
// network know that the service is no longer going to be available.
//
// For more info see:
// https://tools.ietf.org/html/rfc6762#section-8.4
//
// This function returns an array of all resource records considered a goodbye
// record
function goodbyes (name, packet) {
  return packet.answers.concat(packet.additionals)
    .filter(function (rr) {
      return rr.type === 'PTR' && rr.ttl === 0 && dnsEqual(rr.name, name)
    })
    .map(function (rr) {
      return rr.data
    })
}

function buildServicesFor (name, packet, txt, referer) {
  var records = packet.answers.concat(packet.additionals).filter(function (rr) {
    return rr.ttl > 0 // ignore goodbye messages
  })

  return records
    .filter(function (rr) {
      return rr.type === 'PTR' && dnsEqual(rr.name, name)
    })
    .map(function (ptr) {
      var service = {
        addresses: []
      }

      records
        .filter(function (rr) {
          return (rr.type === 'SRV' || rr.type === 'TXT') && dnsEqual(rr.name, ptr.data)
        })
        .forEach(function (rr) {
          if (rr.type === 'SRV') {
            var parts = rr.name.split('.')
            var name = parts[0]
            var types = serviceName.parse(parts.slice(1, -1).join('.'))
            service.name = name
            service.fqdn = rr.name
            service.host = rr.data.target
            service.referer = referer
            service.port = rr.data.port
            service.type = types.name
            service.protocol = types.protocol
            service.subtypes = types.subtypes
          } else if (rr.type === 'TXT') {
            var txtData = rr.data

            // dns-packet@5 may decode TXT to an array of chunks.
            // Convert to a wire-format buffer so dns-txt can decode it.
            if (Array.isArray(txtData)) {
              txtData = Buffer.concat(txtData.map(function (chunk) {
                return Buffer.isBuffer(chunk) ? chunk : Buffer.from(chunk)
              }))
            } else if (!Buffer.isBuffer(txtData)) {
              txtData = Buffer.from(txtData)
            }

            service.rawTxt = txtData
            service.txt = txt.decode(txtData)
          }
        })

      if (!service.name) return

      records
        .filter(function (rr) {
          return (rr.type === 'A' || rr.type === 'AAAA') && dnsEqual(rr.name, service.host)
        })
        .forEach(function (rr) {
          service.addresses.push(rr.data)
        })

      return service
    })
    .filter(function (rr) {
      return !!rr
    })
}
