'use strict'

const test = require('node:test')
const assert = require('node:assert/strict')
const dgram = require('node:dgram')
const { once, getEventListeners, EventEmitter } = require('node:events')
const dns = require('dns-packet')
const Bonjour = require('../')

// Deterministic loopback fixture, mirroring support/baseline.test.js: a real
// UDP socket is handed to Bonjour together with a real dns-packet codec, so
// every packet below goes through the same encode/decode entry points as the
// baseline discovery tests. No devices on the LAN are involved.
function records (name, ttl = 120) {
  const fqdn = name + '._http._tcp.local'
  return [
    { name: '_http._tcp.local', type: 'PTR', ttl, data: fqdn },
    { name: fqdn, type: 'SRV', ttl, data: { port: 8080, target: name + '.local' } },
    { name: name + '.local', type: 'A', ttl, data: '127.0.0.2' }
  ]
}

// A single wildcard response: one PTR pointing at the concrete http type plus
// the full PTR/SRV/A records for every named instance of that type.
function wildcardPacket (names) {
  const rr = [
    { name: '_services._dns-sd._udp.local', type: 'PTR', ttl: 120, data: '_http._tcp.local' }
  ]
  names.forEach((name) => {
    const fqdn = name + '._http._tcp.local'
    rr.push(
      { name: '_http._tcp.local', type: 'PTR', ttl: 120, data: fqdn },
      { name: fqdn, type: 'SRV', ttl: 120, data: { port: 8080, target: name + '.local' } },
      { name: name + '.local', type: 'A', ttl: 120, data: '127.0.0.3' }
    )
  })
  return rr
}

function goodbye (name) {
  return { name: '_http._tcp.local', type: 'PTR', ttl: 0, data: name + '._http._tcp.local' }
}

async function setup (t) {
  const socket = dgram.createSocket('udp4')
  socket.bind(0, '127.0.0.1')
  await once(socket, 'listening')

  const client = Bonjour({
    socket,
    port: socket.address().port,
    ip: '127.0.0.1',
    multicast: false,
    bind: false
  })
  const sender = dgram.createSocket('udp4')
  t.after(() => {
    client.destroy()
    sender.close()
  })

  const mdns = client._server.mdns

  // Record every query the browser layer actually hands to the mdns
  // transport (mdns.query encodes and sends a DNS query on the UDP socket).
  const queries = []
  const rawQuery = mdns.query.bind(mdns)
  mdns.query = function (q, type) {
    queries.push(typeof q === 'string' ? { name: q, type } : q)
    return rawQuery(q, type)
  }

  async function send (rr) {
    const received = once(mdns, 'response')
    const wire = dns.encode({ type: 'response', answers: Array.isArray(rr) ? rr : [rr] })
    await new Promise((resolve, reject) => {
      sender.send(wire, socket.address().port, '127.0.0.1', (err) => (err ? reject(err) : resolve()))
    })
    await received
  }

  function signalAbortListeners (signal) {
    return getEventListeners(signal, 'abort').length
  }

  return { client, mdns, socket, sender, send, queries, signalAbortListeners }
}

test('pre-aborted signal yields a terminated browser that never starts or calls back', { timeout: 5000 }, async (t) => {
  const { client, mdns, send, queries, signalAbortListeners } = await setup(t)

  const ac = new AbortController()
  ac.abort()
  const ups = []
  const browser = client.find({ type: 'http', signal: ac.signal }, (service) => ups.push(service.name))

  // Same return type / shape as a normal find().
  assert.equal(typeof browser, 'object')
  assert.ok(browser instanceof EventEmitter)
  assert.ok(Array.isArray(browser.services))

  // No response subscription and no abort listener were registered.
  assert.equal(mdns.listenerCount('response'), 0)
  assert.equal(signalAbortListeners(ac.signal), 0)
  assert.equal(queries.length, 0)

  // Termination is permanent: start/update must not query or subscribe.
  browser.start()
  browser.start()
  browser.update()
  browser.update()
  assert.equal(mdns.listenerCount('response'), 0)
  assert.equal(queries.length, 0)

  // A later packet cannot reach the user callback or the cache.
  await send(records('Late'))
  assert.deepEqual(ups, [])
  assert.deepEqual(browser.services, [])
  assert.equal(mdns.listenerCount('response'), 0)
  assert.equal(queries.length, 0)

  // findOne with an already aborted signal likewise never delivers.
  const acOne = new AbortController()
  acOne.abort()
  let oneCalls = 0
  const one = client.findOne({ type: 'http', signal: acOne.signal }, () => { oneCalls++ })
  assert.equal(oneCalls, 0)
  assert.equal(mdns.listenerCount('response'), 0)
  one.start()
  one.update()
  assert.equal(oneCalls, 0)
  assert.equal(queries.length, 0)
})

test('abort inside an up callback interrupts the rest of the same packet', { timeout: 5000 }, async (t) => {
  const { client, mdns, send, queries, signalAbortListeners } = await setup(t)

  const ac = new AbortController()
  const ups = []
  const browser = client.find({ type: 'http', signal: ac.signal }, (service) => ups.push(service.name))
  browser.on('up', (service) => {
    if (service.name === 'Alpha') ac.abort()
  })

  assert.equal(mdns.listenerCount('response'), 1)
  assert.equal(signalAbortListeners(ac.signal), 1)
  assert.equal(queries[0].name, '_http._tcp.local')
  const queriesAtAbort = queries.length

  // One UDP/DNS response carrying both Alpha and Beta.
  await send([...records('Alpha'), ...records('Beta')])

  // The in-flight Alpha event is delivered; Beta is blocked before cache/event.
  assert.deepEqual(ups, ['Alpha'])
  assert.deepEqual(browser.services.map((s) => s.name), ['Alpha'])
  assert.equal(browser.services[0].name, 'Alpha')

  // The subscription's transport and signal listeners are gone.
  assert.equal(mdns.listenerCount('response'), 0)
  assert.equal(signalAbortListeners(ac.signal), 0)

  // Cancelled browser: start/update produce no queries or events.
  browser.start()
  browser.update()
  assert.equal(queries.length, queriesAtAbort)

  await send(records('Gamma'))
  assert.deepEqual(ups, ['Alpha'])
  assert.deepEqual(browser.services.map((s) => s.name), ['Alpha'])
  assert.equal(mdns.listenerCount('response'), 0)
  assert.equal(queries.length, queriesAtAbort)
})

test('stop then start inside an up callback retires the old round and the new round continues', { timeout: 5000 }, async (t) => {
  const { client, mdns, send, queries } = await setup(t)

  const ups = []
  const browser = client.find({ type: 'http' }, (service) => ups.push(service.name))
  let restarted = false
  browser.on('up', (service) => {
    if (service.name === 'Alpha' && !restarted) {
      restarted = true
      browser.stop()
      browser.start()
    }
  })

  assert.equal(mdns.listenerCount('response'), 1)
  const queriesAfterInitialStart = queries.length
  assert.equal(queriesAfterInitialStart, 1)

  // Same packet: Alpha's callback performs stop()+start(); Beta belongs to the
  // stale processing round and must not be handled by it.
  await send([...records('Alpha'), ...records('Beta')])

  assert.deepEqual(ups, ['Alpha'])
  assert.deepEqual(browser.services.map((s) => s.name), ['Alpha'])
  // Exactly the new round's listener remains - the old round did not remove it.
  assert.equal(mdns.listenerCount('response'), 1)
  // The reentrant start broadcast a fresh query.
  assert.equal(queries.length, queriesAfterInitialStart + 1)

  const alphaSnapshot = browser.services[0]

  // The new round discovers from subsequent responses and keeps dedup identity.
  await send([...records('Alpha'), ...records('Gamma')])
  assert.deepEqual(ups, ['Alpha', 'Gamma'])
  assert.equal(browser.services[0], alphaSnapshot)
  assert.deepEqual(browser.services.map((s) => s.name), ['Alpha', 'Gamma'])
  assert.equal(mdns.listenerCount('response'), 1)

  // Idempotent start does not stack listeners or queries.
  const queriesBeforeDoubleStart = queries.length
  browser.start()
  browser.start()
  assert.equal(mdns.listenerCount('response'), 1)
  assert.equal(queries.length, queriesBeforeDoubleStart)

  browser.stop()
  assert.equal(mdns.listenerCount('response'), 0)
})

test('abort inside a down callback honors the same packet boundary and keeps the snapshot', { timeout: 5000 }, async (t) => {
  const { client, mdns, send, signalAbortListeners } = await setup(t)

  const ac = new AbortController()
  const downs = []
  const browser = client.find({ type: 'http', signal: ac.signal })
  browser.on('down', (service) => {
    downs.push(service.name)
    if (service.name === 'Alpha') ac.abort()
  })

  await send([...records('Alpha'), ...records('Gamma')])
  assert.deepEqual(browser.services.map((s) => s.name), ['Alpha', 'Gamma'])
  const gammaSnapshot = browser.services[1]

  // One packet: Alpha's goodbye (its down event triggers abort) followed by a
  // brand-new Beta announcement in the same response.
  await send([goodbye('Alpha'), ...records('Beta')])

  // The dispatched Alpha down runs to completion; the later Beta records are
  // blocked from cache and events. Gamma was already delivered and survives
  // with the same object identity; no supplementary down is synthesized.
  assert.deepEqual(downs, ['Alpha'])
  assert.deepEqual(browser.services.map((s) => s.name), ['Gamma'])
  assert.equal(browser.services[0], gammaSnapshot)
  assert.equal(mdns.listenerCount('response'), 0)
  assert.equal(signalAbortListeners(ac.signal), 0)

  await send(records('Beta'))
  assert.deepEqual(downs, ['Alpha'])
  assert.deepEqual(browser.services.map((s) => s.name), ['Gamma'])
  assert.equal(mdns.listenerCount('response'), 0)
})

test('wildcard discovery decodes the type pointer and service records', { timeout: 5000 }, async (t) => {
  const { client, mdns, send, queries } = await setup(t)

  const ups = []
  const browser = client.find({})
  browser.on('up', (service) => ups.push(service.name))

  assert.equal(browser._wildcard, true)
  assert.equal(queries[0].name, '_services._dns-sd._udp.local')

  await send(wildcardPacket(['Alpha', 'Beta']))

  assert.deepEqual(ups, ['Alpha', 'Beta'])
  assert.deepEqual(browser.services.map((s) => s.name), ['Alpha', 'Beta'])
  assert.equal(browser.services[0].addresses[0], '127.0.0.3')
  assert.equal(browser.services[0].port, 8080)
  assert.ok(queries.some((q) => q.name === '_http._tcp.local' && q.type === 'PTR'))
  assert.equal(mdns.listenerCount('response'), 1)
  browser.stop()
  assert.equal(mdns.listenerCount('response'), 0)
})

test('wildcard abort inside an up callback also interrupts the packet round', { timeout: 5000 }, async (t) => {
  const { client, mdns, send } = await setup(t)

  const ac = new AbortController()
  const ups = []
  const browser = client.find({ signal: ac.signal }, (service) => {
    ups.push(service.name)
    if (service.name === 'Alpha') ac.abort()
  })

  assert.equal(browser._wildcard, true)
  assert.equal(mdns.listenerCount('response'), 1)

  await send(wildcardPacket(['Alpha', 'Beta']))

  assert.deepEqual(ups, ['Alpha'])
  assert.deepEqual(browser.services.map((s) => s.name), ['Alpha'])
  assert.equal(mdns.listenerCount('response'), 0)

  await send(wildcardPacket(['Gamma']))
  assert.deepEqual(ups, ['Alpha'])
  assert.deepEqual(browser.services.map((s) => s.name), ['Alpha'])
  assert.equal(mdns.listenerCount('response'), 0)
})

test('ordinary stop/start pauses and resumes while preserving cache and dedup', { timeout: 5000 }, async (t) => {
  const { client, mdns, send, queries } = await setup(t)

  const ups = []
  const browser = client.find({ type: 'http' }, (service) => ups.push(service.name))

  await send(records('Alpha'))
  assert.deepEqual(ups, ['Alpha'])
  const alphaSnapshot = browser.services[0]
  const queriesAfterDiscovery = queries.length

  // stop is a pause: listener is removed but the cache and subscription stay.
  browser.stop()
  browser.stop()
  assert.equal(mdns.listenerCount('response'), 0)
  assert.equal(queries.length, queriesAfterDiscovery)

  // Responses while paused do not mutate the cache or emit events.
  await send(records('Beta'))
  assert.deepEqual(ups, ['Alpha'])
  assert.deepEqual(browser.services.map((s) => s.name), ['Alpha'])
  assert.equal(browser.services[0], alphaSnapshot)

  // start resumes and issues one fresh query; double start is idempotent.
  browser.start()
  browser.start()
  assert.equal(mdns.listenerCount('response'), 1)
  assert.equal(queries.length, queriesAfterDiscovery + 1)

  // update() broadcasts the query again while running.
  const beforeUpdate = queries.length
  browser.update()
  assert.equal(queries.length, beforeUpdate + 1)

  // Resumed round keeps existing service identity and deduplicates.
  await send([...records('Alpha'), ...records('Gamma')])
  assert.equal(browser.services[0], alphaSnapshot)
  assert.deepEqual(browser.services.map((s) => s.name), ['Alpha', 'Gamma'])
  assert.deepEqual(ups, ['Alpha', 'Gamma'])

  browser.stop()
  assert.equal(mdns.listenerCount('response'), 0)
})

test('findOne completes after the first service, releases its signal and stays independent', { timeout: 5000 }, async (t) => {
  const { client, mdns, send, signalAbortListeners } = await setup(t)

  const ac = new AbortController()
  const delivered = []
  const one = client.findOne({ type: 'http', signal: ac.signal }, (service) => delivered.push(service))

  // A sibling subscription on the same Bonjour instance is independent and
  // shares no cache with findOne.
  const siblingUps = []
  const sibling = client.find({ type: 'http' }, (service) => siblingUps.push(service.name))

  assert.equal(mdns.listenerCount('response'), 2)
  assert.equal(signalAbortListeners(ac.signal), 1)

  await send([...records('One'), ...records('Two')])

  // findOne delivers exactly the first matching service and completes.
  assert.equal(delivered.length, 1)
  assert.equal(delivered[0].name, 'One')
  assert.equal(delivered[0].port, 8080)
  assert.deepEqual(delivered[0].addresses, ['127.0.0.2'])
  assert.deepEqual(one.services.map((s) => s.name), ['One'])
  assert.equal(one.services[0], delivered[0])

  // Its transport listener and signal listener are released.
  assert.equal(mdns.listenerCount('response'), 1)
  assert.equal(signalAbortListeners(ac.signal), 0)

  // Aborting the finished findOne signal is a no-op for everything.
  assert.doesNotThrow(() => ac.abort())
  assert.equal(signalAbortListeners(ac.signal), 0)

  // The sibling subscription kept processing the same packet fully and then
  // continues with later responses.
  assert.deepEqual(siblingUps, ['One', 'Two'])
  assert.deepEqual(sibling.services.map((s) => s.name), ['One', 'Two'])
  assert.notEqual(sibling.services[0], one.services[0])

  await send(records('Sibling'))
  assert.deepEqual(siblingUps, ['One', 'Two', 'Sibling'])
  assert.deepEqual(sibling.services.map((s) => s.name), ['One', 'Two', 'Sibling'])
  assert.equal(mdns.listenerCount('response'), 1)

  sibling.stop()
  assert.equal(mdns.listenerCount('response'), 0)
})

test('multiple subscriptions on one Bonjour are independent and destroy terminates all including paused', { timeout: 5000 }, async (t) => {
  const { client, mdns, send, queries, signalAbortListeners } = await setup(t)

  const acA = new AbortController()
  const acPaused = new AbortController()

  const a = client.find({ type: 'http', signal: acA.signal })
  const b = client.find({ type: 'http' })
  const paused = client.find({ type: 'http', signal: acPaused.signal })
  paused.stop() // paused: no transport listener, but still a tracked subscription

  assert.equal(mdns.listenerCount('response'), 2) // a and b
  assert.equal(signalAbortListeners(acA.signal), 1)
  assert.equal(signalAbortListeners(acPaused.signal), 1)

  await send(records('Alpha'))

  // Each subscription assembles its own service objects and cache.
  assert.deepEqual(a.services.map((s) => s.name), ['Alpha'])
  assert.deepEqual(b.services.map((s) => s.name), ['Alpha'])
  assert.notEqual(a.services[0], b.services[0])

  // Aborting one subscription only tears down that subscription.
  acA.abort()
  assert.equal(mdns.listenerCount('response'), 1) // b
  assert.equal(signalAbortListeners(acA.signal), 0)
  assert.equal(signalAbortListeners(acPaused.signal), 1)
  assert.deepEqual(a.services.map((s) => s.name), ['Alpha']) // snapshot retained

  await send(records('Beta'))
  assert.deepEqual(b.services.map((s) => s.name), ['Alpha', 'Beta'])
  assert.deepEqual(a.services.map((s) => s.name), ['Alpha'])

  const queriesBeforeDestroy = queries.length

  // Destroy the shared Bonjour: terminates b and the paused signal browser too.
  client.destroy()
  assert.equal(mdns.listenerCount('response'), 0)
  assert.equal(signalAbortListeners(acPaused.signal), 0)
  assert.equal(signalAbortListeners(acA.signal), 0)

  // Repeated destroy is safe.
  assert.doesNotThrow(() => client.destroy())

  // Terminated browsers cannot re-activate or query.
  b.start()
  b.update()
  paused.start()
  paused.update()
  assert.equal(mdns.listenerCount('response'), 0)
  assert.equal(queries.length, queriesBeforeDestroy)

  // New subscriptions on a destroyed Bonjour fail explicitly.
  assert.throws(() => client.find({ type: 'http' }), /destroyed/)
  assert.throws(() => client.findOne({ type: 'http' }), /destroyed/)
  assert.throws(() => client.find({}), /destroyed/)
})

test('destroy inside an up callback ends the old round without reviving new listeners', { timeout: 5000 }, async (t) => {
  const { client, mdns, send, queries } = await setup(t)

  const browserUps = []
  const browser = client.find({ type: 'http' }, (service) => {
    browserUps.push(service.name)
    if (service.name === 'Alpha') client.destroy()
  })
  const siblingUps = []
  const sibling = client.find({ type: 'http' }, (service) => siblingUps.push(service.name))

  assert.equal(mdns.listenerCount('response'), 2)
  const queriesAtCallback = queries.length

  await send([...records('Alpha'), ...records('Beta')])

  // The event in flight (Alpha) completes; the old round stops before Beta.
  assert.deepEqual(browserUps, ['Alpha'])
  assert.deepEqual(browser.services.map((s) => s.name), ['Alpha'])

  // Destroy terminated every tracked browser and detached the transport.
  assert.equal(mdns.listenerCount('response'), 0)
  assert.deepEqual(sibling.services, []) // sibling's round saw termination first

  assert.doesNotThrow(() => client.destroy())
  browser.start()
  browser.update()
  sibling.start()
  sibling.update()
  assert.equal(mdns.listenerCount('response'), 0)
  assert.equal(queries.length, queriesAtCallback)

  assert.throws(() => client.find({ type: 'http' }), /destroyed/)
})
