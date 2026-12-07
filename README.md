# bonjour

A Bonjour/Zeroconf protocol implementation in pure JavaScript. Publish
services on the local network or discover existing services using
multicast DNS.

[![CI](https://github.com/watson/bonjour/actions/workflows/ci.yml/badge.svg)](https://github.com/watson/bonjour/actions/workflows/ci.yml)
[![js-standard-style](https://img.shields.io/badge/code%20style-standard-brightgreen.svg?style=flat)](https://github.com/feross/standard)

## Installation

```
npm install bonjour
```

## Usage

```js
var bonjour = require('bonjour')()

// advertise an HTTP server on port 3000
bonjour.publish({ name: 'My Web Server', type: 'http', port: 3000 })

// browse for all http services
bonjour.find({ type: 'http' }, function (service) {
  console.log('Found an HTTP server:', service)
})
```

## API

### Initializing

```js
var bonjour = require('bonjour')([options])
```

The `options` are optional and will be used when initializing the
underlying multicast-dns server. For details see [the multicast-dns
documentation](https://github.com/mafintosh/multicast-dns#mdns--multicastdnsoptions).

### Publishing

#### `var service = bonjour.publish(options)`

Publishes a new service.

Options are:

- `name` (string)
- `host` (string, optional) - defaults to local hostname
- `port` (number)
- `type` (string)
- `subtypes` (array of strings, optional)
- `protocol` (string, optional) - `udp` or `tcp` (default)
- `txt` (object, optional) - a key/value object to broadcast as the TXT
  record

IANA maintains a [list of official service types and port
numbers](http://www.iana.org/assignments/service-names-port-numbers/service-names-port-numbers.xhtml).

#### `bonjour.unpublishAll([callback])`

Unpublish all services. The optional `callback` will be called when the
services have been unpublished.

#### `bonjour.destroy()`

Destroy the mdns instance. Closes the udp socket and terminates all
browsers created by this instance (including paused ones). Calling
`destroy()` more than once is safe; `find()` and `findOne()` throw if
called afterwards.

### Browser

#### `var browser = bonjour.find(options[, onup])`

Listen for services advertised on the network. An optional callback can
be provided as the 2nd argument and will be added as an event listener
for the `up` event.

Options (all optional):

- `type` (string)
- `subtypes` (array of strings)
- `protocol` (string) - defaults to `tcp`
- `txt` (object) - passed into [dns-txt
  module](https://github.com/watson/dns-txt) contructor. Set to `{
  binary: true }` if you want to keep the TXT records in binary
- `signal` (`AbortSignal`, optional) - cancels the subscription when the
  signal is aborted, e.g. from an `AbortController`. See
  [Cancelling a browser](#cancelling-a-browser).

#### `var browser = bonjour.findOne(options[, callback])`

Listen for and call the `callback` with the first instance of a service
matching the `options`. If no `callback` is given, it's expected that
you listen for the `up` event. The returned `browser` will automatically
stop it self after the first matching service.

Options are the same as given in the `browser.find` function, including
the optional `signal`. Once the first service is delivered, `findOne`
completes and releases its `abort` listener; aborting the signal
afterwards has no effect on the finished `findOne` or on any other
subscription.

#### `Event: up`

Emitted every time a new service is found that matches the browser.

#### `Event: down`

Emitted every time an existing service emmits a goodbye message.

#### `browser.services`

An array of services known by the browser to be online.

#### `browser.start()`

Start looking for matching services.

#### `browser.stop()`

Pause looking for matching services. The response listener is removed
from the shared mdns socket, but the browser keeps its `services` cache
and deduplication state, and `start()` can resume the subscription
later. Responses arriving while stopped are ignored. This is a
temporary pause, not a cancellation.

#### `browser.update()`

Broadcast the query again.

#### Cancelling a browser

Pass an [`AbortSignal`](https://nodejs.org/api/globals.html#class-abortsignal)
as `options.signal` to `find` or `findOne` to tie the subscription to
a lifecycle, for example when a device-selection page is closed:

```js
var controller = new AbortController()
var browser = bonjour.find({ type: 'http', signal: controller.signal }, function (service) {
  console.log('Found:', service.name)
})

// When the page closes:
controller.abort()
```

Cancellation is terminal and differs from `browser.stop()`:

- The browser removes its `response` listener from the shared mdns
  instance and removes its `abort` listener from the signal.
- The already delivered `browser.services` snapshot is kept; no
  `down` events are synthesized for the services still in the list.
- After abort, calling `browser.start()` or `browser.update()` neither
  sends queries nor emits events.
- A signal that is already aborted when `find`/`findOne` is called
  returns a terminated browser: it never queries, never registers a
  response listener and never invokes the `up` callback.
- If a response packet is being processed when abort happens (for
  example an `up` or `down` listener calls `abort()`), the event
  currently being dispatched finishes in EventEmitter listener order,
  but the remaining records of that packet are no longer added to the
  cache or turned into events. This applies to both typed and wildcard
  searches.

Multiple browsers created by the same `Bonjour` instance are
independent: aborting one signal only cancels the subscriptions bound
to that signal. The same signal can be shared to cancel several
subscriptions at once. `bonjour.destroy()` terminates every browser the
instance created, including browsers that were paused with `stop()`,
and destroying the instance more than once is safe. Calling
`bonjour.find()` or `bonjour.findOne()` after `destroy()` throws an
error.

### Service

#### `Event: up`

Emitted when the service is up.

#### `Event: error`

Emitted if an error occurrs while publishing the service.

#### `service.stop([callback])`

Unpublish the service. The optional `callback` will be called when the
service have been unpublished.

#### `service.start()`

Publish the service.

#### `service.name`

The name of the service, e.g. `Apple TV`.

#### `service.type`

The type of the service, e.g. `http`.

#### `service.subtypes`

An array of subtypes. Note that this property might be `null`.

#### `service.protocol`

The protocol used by the service, e.g. `tcp`.

#### `service.host`

The hostname or ip address where the service resides.

#### `service.port`

The port on which the service listens, e.g. `5000`.

#### `service.fqdn`

The fully qualified domain name of the service. E.g. if given the name
`Foo Bar`, the type `http` and the protocol `tcp`, the `service.fqdn`
property will be `Foo Bar._http._tcp.local`.

#### `service.txt`

The TXT record advertised by the service (a key/value object). Note that
this property might be `null`.

#### `service.published`

A boolean indicating if the service is currently published.

## License

MIT
