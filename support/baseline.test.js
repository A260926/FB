const test = require('node:test')
const assert = require('node:assert/strict')
const dgram = require('node:dgram')
const { once } = require('node:events')
const dns = require('dns-packet')
const Bonjour = require('../')

function records(name, ttl = 120) {
  const fqdn = name + '._http._tcp.local'
  return [
    { name: '_http._tcp.local', type: 'PTR', ttl, data: fqdn },
    { name: fqdn, type: 'SRV', ttl, data: { port: 8080, target: name + '.local' } },
    { name: name + '.local', type: 'A', ttl, data: '127.0.0.2' }
  ]
}
async function setup(t) {
  const socket = dgram.createSocket('udp4')
  socket.bind(0, '127.0.0.1')
  await once(socket, 'listening')
  const client = Bonjour({ socket, port: socket.address().port, ip: '127.0.0.1', multicast: false, bind: false })
  const sender = dgram.createSocket('udp4')
  t.after(() => { client.destroy(); sender.close() })
  const mdns = client._server.mdns
  async function send(rr) {
    const received = once(mdns, 'response')
    const wire = dns.encode({ type: 'response', answers: rr })
    await new Promise((resolve, reject) => sender.send(wire, socket.address().port, '127.0.0.1', e => e ? reject(e) : resolve()))
    await received
  }
  return { client, mdns, send }
}

test('public find decodes service records, deduplicates and processes goodbye', { timeout: 5000 }, async t => {
  const {client, send} = await setup(t)
  const ups = [], downs = []
  const browser = client.find({type: 'http'}, s => ups.push(s.name))
  browser.on('down', s => downs.push(s.name))
  await send([...records('Alpha'), ...records('Beta')])
  assert.deepEqual(ups, ['Alpha', 'Beta'])
  assert.deepEqual(browser.services[0].addresses, ['127.0.0.2'])
  assert.equal(browser.services[0].port, 8080)
  assert.equal(browser.services[0].protocol, 'tcp')
  await send(records('Alpha'))
  assert.equal(ups.length, 2)
  await send([{name: '_http._tcp.local', type: 'PTR', ttl: 0, data: 'Alpha._http._tcp.local'}])
  assert.deepEqual(downs, ['Alpha'])
  assert.deepEqual(browser.services.map(x => x.name), ['Beta'])
  browser.stop()
  console.log('DISCOVERY_NORMAL_OK alpha_beta_goodbye')
})

test('stop and start preserve cache while findOne calls once', { timeout: 5000 }, async t => {
  const {client, mdns, send} = await setup(t)
  const browser = client.find({type: 'http'})
  await send(records('Alpha'))
  const snapshot = browser.services[0]
  browser.stop(); browser.stop()
  assert.equal(mdns.listenerCount('response'), 0)
  await send(records('Beta'))
  assert.deepEqual(browser.services.map(x => x.name), ['Alpha'])
  browser.start(); browser.start()
  assert.equal(mdns.listenerCount('response'), 1)
  await send([...records('Alpha'), ...records('Gamma')])
  assert.equal(browser.services[0], snapshot)
  assert.deepEqual(browser.services.map(x => x.name), ['Alpha', 'Gamma'])
  browser.stop()
  let calls = 0
  const one = client.findOne({type: 'http'}, () => { calls++ })
  await send([...records('One'), ...records('Two')])
  assert.equal(calls, 1)
  assert.equal(mdns.listenerCount('response'), 0)
  one.stop()
  console.log('DISCOVERY_COMPAT_OK stop_start_findOne')
})
